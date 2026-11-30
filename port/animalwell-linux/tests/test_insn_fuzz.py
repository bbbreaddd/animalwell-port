"""Failure detection and Linux execution checks for the differential tester."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

import capstone as cs
import insn_fuzz as fuzz


class ComparisonTests(unittest.TestCase):
    def setUp(self):
        self.decoder = cs.Cs(cs.CS_ARCH_X86, cs.CS_MODE_64)
        self.decoder.detail = True
        self.ins = self.decode("01d8")  # add eax,ebx
        self.g = [0] * 16
        self.state = (*self.g, bytes(256), 0x202)
        self.record = (0, self.state, b"")

    def decode(self, encoded):
        return next(self.decoder.disasm(bytes.fromhex(encoded), fuzz.BASE))

    def test_corrupt_register_simd_flags_and_memory(self):
        for slot, value, expected in ((0, 1, "rax"), (16, b"\1" + bytes(255), "xmm0"), (17, 0x203, "flags")):
            with self.subTest(expected):
                changed = list(self.state)
                changed[slot] = value
                self.assertIn(expected, fuzz.differences(self.ins, self.g, self.record, (0, tuple(changed), b"")))
        self.assertIn("memory", fuzz.differences(self.ins, self.g, self.record, (0, self.state, struct.pack("<IB", 70, 1))))
        self.assertIn("translated fault/trap 256", fuzz.differences(self.ins, self.g, self.record, (256, self.state, b"")))
        self.assertEqual(["native fault"], fuzz.differences(self.ins, self.g, (4, self.state, b""), self.record))

    def test_shift_counts_and_defined_flags(self):
        shift = self.decode("d3e0")  # shl eax,cl
        self.assertEqual(fuzz.FLAGS, fuzz.flag_mask(shift, self.g))
        self.g[1] = 1
        self.assertEqual(fuzz.FLAGS, fuzz.flag_mask(shift, self.g))
        self.g[1] = 2
        self.assertEqual(fuzz.FLAGS & ~0x800, fuzz.flag_mask(shift, self.g))
        self.g[1] = 32
        self.assertEqual(fuzz.FLAGS, fuzz.flag_mask(shift, self.g))
        self.g[1] = 8
        self.assertEqual(fuzz.FLAGS & ~0x800, fuzz.flag_mask(self.decode("d2c0"), self.g))  # rol al,cl
        self.g[1] = 9
        self.assertEqual(fuzz.FLAGS & ~0x800, fuzz.flag_mask(self.decode("d2d0"), self.g))  # rcl al,cl
        self.assertEqual(0, fuzz.flag_mask(self.decode("f7f3"), self.g))  # div ebx

    def test_bsf_zero_has_undefined_destination(self):
        state = list(self.state)
        state[17] |= 0x40
        actual = state.copy()
        actual[0] = 0x1234
        self.assertEqual([], fuzz.differences(self.decode("0fbcc3"), self.g, (0, state, b""), (0, actual, b"")))

    def test_record_validation_and_unlimited_memory_changes(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "record.out"
            changed = b"".join(struct.pack("<IB", i, i & 255) for i in range(128))
            valid = struct.pack("<I", 0) + fuzz.STATE.pack(*self.state) + struct.pack("<I", 128) + changed
            path.write_bytes(valid)
            self.assertEqual(changed, list(fuzz.read_records(path, 1))[0][2])
            for invalid in (valid[:-1], valid[:100], valid + b"x", valid[:396] + struct.pack("<I", fuzz.SIZE + 1), struct.pack("<I", 999) + valid[4:]):
                path.write_bytes(invalid)
                with self.assertRaises(ValueError):
                    list(fuzz.read_records(path, 1))
            path.write_bytes(valid[:400] + struct.pack("<IB", fuzz.SIZE, 0) + changed[5:])
            with self.assertRaises(ValueError):
                list(fuzz.read_records(path, 1))


class ExecutionTests(unittest.TestCase):
    native = None
    emitter = None

    def test_translation_error_is_explicit_and_batch_continues(self):
        if self.emitter is None:
            self.skipTest("--emitter not supplied")
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            manifest = directory / "manifest.txt"
            manifest.write_text("0 0f0b\n1 01d8\n")
            result = subprocess.run([self.emitter, manifest, directory / "code"], capture_output=True, text=True, check=True)
            self.assertIn("0\terror\t", result.stdout)
            self.assertIn("1\tok", result.stdout)
            self.assertTrue((directory / "code/case_1.c").exists())

    def test_native_fault_recovery_and_more_than_64_memory_changes(self):
        if self.native is None:
            self.skipTest("--native not supplied")
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            # First fault with registers clobbered; then execute a bounded 128-byte copy.
            code = b"\x31\xdb\x0f\x0b".ljust(64, b"\xcc") + b"\xf3\xa4\xc3".ljust(64, b"\xcc") + b"\xc6\x07\x5a\xc3".ljust(64, b"\xcc")
            (directory / "code.bin").write_bytes(code)
            g = [0] * 16
            g[1], g[6], g[7] = 128, fuzz.MID, fuzz.MID + 512
            state = fuzz.STATE.pack(*g, bytes(256), 0x202 | fuzz.FLAGS)
            seed = 1234
            g[7] = fuzz.BUF + 64
            outside_state = fuzz.STATE.pack(*g, bytes(256), 0x202)
            (directory / "inputs.bin").write_bytes(struct.pack("<I", 3) + b"".join(
                struct.pack("<I", i) + state + struct.pack("<I", seed) for i in range(2)) +
                struct.pack("<I", 2) + outside_state + struct.pack("<I", seed))
            path = directory / "native.out"
            with path.open("wb") as output:
                subprocess.run([self.native, directory / "inputs.bin", directory / "code.bin"], stdout=output, check=True, timeout=10)
            records = list(fuzz.read_records(path, 3))
            self.assertNotEqual(0, records[0][0])
            self.assertEqual(0, records[1][0])
            expected = fuzz.memory(seed)
            expected[fuzz.SIZE // 2 + 512:fuzz.SIZE // 2 + 640] = expected[fuzz.SIZE // 2:fuzz.SIZE // 2 + 128]
            reference = fuzz.memory(seed)
            changes = b"".join(struct.pack("<IB", i, expected[i]) for i in range(fuzz.SIZE) if expected[i] != reference[i])
            self.assertGreater(len(changes) // 5, 64)
            self.assertEqual(changes, records[1][2])
            self.assertEqual(0, records[1][1][1])
            self.assertEqual(fuzz.FLAGS, records[1][1][17] & fuzz.FLAGS)
            self.assertEqual(struct.pack("<IB", 64, 0x5a), records[2][2])
            # Malformed/truncated input must fail rather than report a pass.
            (directory / "inputs.bin").write_bytes(struct.pack("<I", 1))
            result = subprocess.run([self.native, directory / "inputs.bin", directory / "code.bin"], capture_output=True, timeout=10)
            self.assertNotEqual(0, result.returncode)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", type=Path)
    parser.add_argument("--emitter", type=Path)
    args, remaining = parser.parse_known_args()
    ExecutionTests.native = args.native.resolve() if args.native else None
    ExecutionTests.emitter = args.emitter.resolve() if args.emitter else None
    unittest.main(argv=[__file__, *remaining])
