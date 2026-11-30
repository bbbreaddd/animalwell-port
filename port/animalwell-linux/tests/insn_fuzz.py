#!/usr/bin/env python3
"""Differential-test executable instruction forms through the C++ emitter.

Collection policy and flag exclusions adapted from Recomp-Framework/tests/insn_fuzz.py.
MIT License

Copyright (c) 2026 NightSightProductions

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
"""
import argparse
import collections
import hashlib
import json
from pathlib import Path
import random
import re
import signal
import struct
import subprocess
import sys

import capstone as cs
from capstone import x86 as X

HERE = Path(__file__).resolve().parent
BASE = 0x150000000
BUF = 0x2a0000000
SIZE = 1 << 20
MID = BUF + SIZE // 2
GPRS = ["rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi"] + [f"r{i}" for i in range(8, 16)]
FLAGS = 0x8c5
BOUNDARY_TRIALS = 8
STATE = struct.Struct("<16Q256sQ")
IDENTITY = "783ce715d09ada0faf116c5130bf768dcb3777624206d42c5ae3e6d115c84346"

SKIP = {"push", "pop", "pushfq", "popfq", "leave", "enter", "syscall", "cpuid", "rdtsc", "rdtscp", "xgetbv",
        "pause", "nop", "int3", "ud2", "hlt", "lfence", "sfence", "mfence", "prefetcht0", "prefetcht1", "prefetcht2",
        "prefetchnta", "prefetchw", "clflush", "xchg", "cmpxchg16b", "stmxcsr", "ldmxcsr", "fxsave", "fxrstor",
        "xsave", "xrstor", "xsaveopt", "rdrand", "rdseed", "lea", "endbr64", "int", "into", "cld", "std", "sti", "cli"}

STRING_OP = re.compile(r"^(rep |repe |repne |repz |repnz )?(movs|stos|lods|cmps|scas)[bwdq]$")

SYSTEM_OPS = {
    "lds", "les", "lfs", "lgs", "lss", "arpl", "lar", "lsl", "verr", "verw", "sldt", "str", "ltr", "lldt",
    "in", "out", "insb", "insw", "insd", "outsb", "outsw", "outsd", "iretd", "iretq", "sgdt", "sidt", "lgdt", "lidt",
    "smsw", "lmsw", "clts", "invlpg", "wbinvd", "invd", "rdmsr", "wrmsr", "rdpmc", "swapgs", "sysret", "sysenter", "sysexit",
}

UNDEF = {
    "imul": 0xc4, "mul": 0xc4,                                   # SF ZF PF
    "div": 0x8c5, "idiv": 0x8c5,                                 # all
    "bsf": 0x885, "bsr": 0x885,                                  # all but ZF
    "bt": 0x8c4, "bts": 0x8c4, "btr": 0x8c4, "btc": 0x8c4,       # all but CF
    "and": 0, "or": 0, "xor": 0, "test": 0,
    "popcnt": 0, "lzcnt": 0, "tzcnt": 0,
}


def reg64(name):
    if not name:
        return None
    if name in GPRS:
        return name
    for root, aliases in {
        "rax": ("eax", "ax", "al", "ah"), "rbx": ("ebx", "bx", "bl", "bh"),
        "rcx": ("ecx", "cx", "cl", "ch"), "rdx": ("edx", "dx", "dl", "dh"),
        "rsp": ("esp", "sp", "spl"), "rbp": ("ebp", "bp", "bpl"),
        "rsi": ("esi", "si", "sil"), "rdi": ("edi", "di", "dil"),
    }.items():
        if name in aliases:
            return root
    if re.fullmatch(r"r(?:[89]|1[0-5])[bwd]", name):
        return name[:-1]
    return None


def executable_ranges(raw):
    pe = struct.unpack_from("<I", raw, 0x3c)[0]
    sections = pe + 24 + struct.unpack_from("<H", raw, pe + 20)[0]
    base = struct.unpack_from("<Q", raw, pe + 48)[0]
    table = {}
    for i in range(struct.unpack_from("<H", raw, pe + 6)[0]):
        off = sections + i * 40
        size, rva, length, file_offset = struct.unpack_from("<IIII", raw, off + 8)
        table[raw[off:off + 8].rstrip(b"\0")] = (rva, raw[file_offset:file_offset + min(size, length)])
    # Match the upstream .pdata-based corpus, including chained ranges and without its 16 KiB cap.
    pdata = table[b".pdata"][1]
    for off in range(0, len(pdata) - 11, 12):
        start, end, _ = struct.unpack_from("<III", pdata, off)
        if not start:
            continue
        for rva, data in table.values():
            if rva <= start < end <= rva + len(data):
                yield base + start, data[start - rva:end - rva]
                break
        else:
            raise ValueError(f"Unmapped function range {start:x}-{end:x}")


def collect(raw):
    decoder = cs.Cs(cs.CS_ARCH_X86, cs.CS_MODE_64)
    decoder.detail = True
    forms, excluded, seen = {}, collections.Counter(), set()
    decoded = 0
    for address, data in executable_ranges(raw):
        consumed = 0
        for ins in decoder.disasm(data, address):
            consumed += ins.size
            if ins.address in seen:
                continue
            seen.add(ins.address)
            decoded += 1
            mnemonic = ins.mnemonic
            reason = None
            string = bool(STRING_OP.fullmatch(mnemonic)) and not any(
                op.type == X.X86_OP_REG and ins.reg_name(op.reg).startswith("xmm") for op in ins.operands)
            if any(ins.group(g) for g in (cs.CS_GRP_JUMP, cs.CS_GRP_CALL, cs.CS_GRP_RET, cs.CS_GRP_INT)):
                reason = "control flow"
            elif mnemonic in SYSTEM_OPS or ins.group(cs.CS_GRP_PRIVILEGE):
                reason = "privileged instruction"
            elif mnemonic in SKIP or (not string and mnemonic.startswith(("v", "f", "rep", "loop"))):
                reason = "upstream instruction exclusion"
            touched = {ins.reg_name(r) for group in ins.regs_access() for r in group}
            if not reason and not string and touched & {"rsp", "esp", "sp", "rip", "fs", "gs", "cs", "ds", "es", "ss"}:
                reason = "stack, PC or segment state"
            key = [mnemonic]
            for op in ins.operands:
                if string:
                    break
                if op.type == X.X86_OP_MEM:
                    if (op.mem.segment or not reg64(ins.reg_name(op.mem.base)) or
                        op.mem.base == op.mem.index or op.mem.base == X.X86_REG_RSP or
                        abs(op.mem.disp) > 0x40000 or ins.addr_size != 8):
                        reason = reason or "unsupported memory addressing"
                    key.append(f"m{op.size}{'i' if op.mem.index else ''}")
                elif op.type == X.X86_OP_REG:
                    name = ins.reg_name(op.reg)
                    if not (reg64(name) or name.startswith("xmm")):
                        reason = reason or "unsupported register state"
                    key.append(f"{'x' if name.startswith('xmm') else 'r'}{op.size}" + ("h" if name in ("ah", "bh", "ch", "dh") else ""))
                else:
                    key.append(f"i{op.size}")
            if reason:
                excluded[(reason, mnemonic)] += 1
                continue
            if string:
                key.append("str")
            samples = forms.setdefault(tuple(key), [])
            if len(samples) < 2 and all(bytes(x.bytes) != bytes(ins.bytes) for x in samples):
                samples.append(ins)
        if consumed < len(data):
            excluded[("undecodable range tail bytes", "")] += len(data) - consumed
    inventory = {"decoded_instructions": decoded, "eligible_forms": len(forms),
                 "exclusions": [{"reason": r, "mnemonic": m, "count": n} for (r, m), n in sorted(excluded.items())],
                 "range_policy": "All mapped .pdata ranges; code outside .pdata is not inventoried"}
    return forms, inventory


def memory(seed):
    result = bytearray(SIZE)
    value = seed | 1
    for i in range(SIZE // 2 - 2048, SIZE // 2 + 2048):
        value ^= (value << 13) & 0xffffffff
        value ^= value >> 17
        value ^= (value << 5) & 0xffffffff
        result[i] = value & 255
    return result


def flag_mask(ins, g):
    m = ins.mnemonic.removeprefix("lock ")
    if m in UNDEF:
        return FLAGS & ~UNDEF[m]
    if m in ("shl", "shr", "sar", "sal", "rol", "ror", "rcl", "rcr", "shld", "shrd"):
        width = ins.operands[0].size * 8
        op = ins.operands[-1]
        count = (op.imm if op.type == X.X86_OP_IMM else g[1] & 255) & (63 if width == 64 else 31)
        if count == 0:
            return FLAGS
        mask = FLAGS & ~(0x800 if count != 1 else 0)
        if m in ("shl", "shr", "sal") and count >= width:
            mask &= ~1
        if m in ("shld", "shrd") and count > width:
            return 0
        return mask
    return FLAGS


def make_inputs(ins, count, rnd):
    edges = [0, 1, 0xffffffffffffffff, 0x8000000000000000, 0x7fffffff, 0x80000000]
    float_edges = [0, 0x80000000, 1, 0x80000001, 0x7f800000, 0xff800000, 0x7fc12345, 0x7f812345]
    for trial in range(count + BOUNDARY_TRIALS):
        g = [rnd.choice([rnd.getrandbits(64), rnd.getrandbits(32), rnd.randrange(71), rnd.choice(edges)]) for _ in GPRS]
        if trial >= count:
            g = [edges[(trial - count) % len(edges)]] * 16
        if ins.mnemonic in ("div", "idiv"):
            g[0], g[2] = rnd.randrange(128), 0
            op = ins.operands[0]
            if op.type == X.X86_OP_REG:
                g[GPRS.index(reg64(ins.reg_name(op.reg)))]=rnd.randrange(1, 128)
        for op in ins.operands:
            if op.type != X.X86_OP_MEM:
                continue
            m = op.mem
            if m.index:
                g[GPRS.index(reg64(ins.reg_name(m.index)))] = rnd.randrange(17)
            # Align the effective address, including for movaps and locked operations.
            if m.base:
                index = g[GPRS.index(reg64(ins.reg_name(m.index)))] if m.index else 0
                g[GPRS.index(reg64(ins.reg_name(m.base)))] = MID + 64 * rnd.randrange(-4, 5) - m.disp - index * m.scale
        if STRING_OP.fullmatch(ins.mnemonic) and not any(op.type == X.X86_OP_REG and ins.reg_name(op.reg).startswith("xmm") for op in ins.operands):
            width = {"b": 1, "w": 2, "d": 4, "q": 8}[ins.mnemonic[-1]]
            g[6] = MID
            g[7] = MID + rnd.choice([width, 128, -128])
            g[1] = rnd.randrange(65 // width)
        if trial >= count and ins.mnemonic in ("shl", "shr", "sar", "sal", "rol", "ror", "rcl", "rcr", "shld", "shrd"):
            address_regs = {r for op in ins.operands if op.type == X.X86_OP_MEM for r in (op.mem.base, op.mem.index)}
            if X.X86_REG_RCX not in address_regs:
                width = ins.operands[0].size * 8
                g[1] = [0, 1, width - 1, width, width + 1, 31, 32, 63][trial - count]
        g[4] = 0
        xmm = bytearray()
        for _ in range(16):
            if trial >= count:
                if ins.mnemonic.endswith(("sd", "pd")) and "str" not in ins.mnemonic:
                    double_edges = [0, 1 << 63, 1, (1 << 63) | 1, 0x7ff0000000000000,
                                    0xfff0000000000000, 0x7ff8123456789abc, 0x7ff0123456789abc]
                    xmm += struct.pack("<2Q", double_edges[(trial - count) % 8], double_edges[(trial - count + 1) % 8])
                else:
                    xmm += struct.pack("<4I", *[float_edges[(trial - count + lane) % 8] for lane in range(4)])
            else:
                kind = rnd.random()
                if kind < 0.4:
                    xmm += struct.pack("<4f", *[rnd.uniform(-1000, 1000) for _ in range(4)])
                elif kind < 0.6:
                    xmm += struct.pack("<2d", rnd.uniform(-1000, 1000), rnd.uniform(-1000, 1000))
                else:
                    xmm += rnd.randbytes(16)
        flags = 0x202 | (rnd.getrandbits(12) & FLAGS)
        yield g, bytes(xmm), flags, rnd.getrandbits(32)


def read_records(path, count):
    with path.open("rb") as stream:
        for _ in range(count):
            header = stream.read(400)
            if len(header) != 400:
                raise ValueError(f"Truncated record in {path}")
            status = struct.unpack_from("<I", header)[0]
            if status not in (0, signal.SIGSEGV, signal.SIGBUS, signal.SIGILL, signal.SIGFPE, signal.SIGTRAP, 256):
                raise ValueError("Invalid execution status")
            changes = struct.unpack_from("<I", header, 396)[0]
            if changes > SIZE:
                raise ValueError("Invalid memory change count")
            changed = stream.read(changes * 5)
            if len(changed) != changes * 5:
                raise ValueError("Truncated memory changes")
            previous = -1
            for pos in range(0, len(changed), 5):
                offset = struct.unpack_from("<I", changed, pos)[0]
                if not previous < offset < SIZE:
                    raise ValueError("Invalid memory change offset")
                previous = offset
            yield status, STATE.unpack(header[4:396]), changed
        if stream.read(1):
            raise ValueError(f"Trailing output in {path}")


def differences(ins, g, expected, actual):
    status_a, a, mem_a = expected
    status_b, b, mem_b = actual
    if status_a:
        return ["native fault"]
    if status_b:
        return [f"translated fault/trap {status_b}"]
    ignored = {4}
    if ins.mnemonic in ("bsf", "bsr") and a[17] & 0x40:
        ignored.add(GPRS.index(reg64(ins.reg_name(ins.operands[0].reg))))
    diffs = [GPRS[i] for i in range(16) if i not in ignored and a[i] != b[i]]
    diffs += [f"xmm{i}" for i in range(16) if a[16][i * 16:i * 16 + 16] != b[16][i * 16:i * 16 + 16]]
    if (a[17] ^ b[17]) & flag_mask(ins, g):
        diffs.append("flags")
    if mem_a != mem_b:
        diffs.append("memory")
    return diffs


def run(command, log, timeout=300, **kwargs):
    with (log.parent / "commands.jsonl").open("a") as commands:
        commands.write(json.dumps([str(x) for x in command]) + "\n")
    with log.open("wb") as errors:
        result = subprocess.run([str(x) for x in command], stderr=errors, timeout=timeout, **kwargs)
    if result.returncode:
        raise RuntimeError(f"Command failed ({result.returncode}): {' '.join(map(str, command))}; see {log}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("exe", type=Path)
    parser.add_argument("--emitter", type=Path, required=True)
    parser.add_argument("--framework", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--trials", type=int, default=24)
    parser.add_argument("--seed", type=int, default=1234)
    parser.add_argument("--only", help="Comma-separated mnemonic filter")
    parser.add_argument("--max-forms", type=int)
    args = parser.parse_args()
    if args.trials < 1 or (args.max_forms is not None and args.max_forms < 1):
        parser.error("Trial and form limits must be positive")
    raw = args.exe.read_bytes()
    if hashlib.sha256(raw).hexdigest() != IDENTITY:
        parser.error("Unsupported executable SHA-256")
    out = args.output.resolve()
    if out.exists() and any(out.iterdir()):
        parser.error("Output directory must be empty; preserve earlier run artifacts")
    out.mkdir(parents=True, exist_ok=True)
    forms, inventory = collect(raw)
    only = set(args.only.split(",")) if args.only else None
    selected = [(key, samples) for key, samples in forms.items() if not only or key[0] in only]
    if args.max_forms:
        selected = selected[:args.max_forms]
    cases = [(key, ins) for key, samples in selected for ins in samples]
    inventory.update(executable_sha256=IDENTITY,
                     tester_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                     emitter_sha256=hashlib.sha256(args.emitter.read_bytes()).hexdigest(),
                     runtime_sha256=hashlib.sha256((args.framework / "runtime/cpu.h").read_bytes()).hexdigest(),
                     invocation=sys.argv, seed=args.seed, random_trials=args.trials,
                     boundary_trials=BOUNDARY_TRIALS, selected_forms=len(selected), sampled_encodings=len(cases),
                     cases=[{"id": i, "address": hex(ins.address), "bytes": bytes(ins.bytes).hex(),
                             "form": list(key), "instruction": f"{ins.mnemonic} {ins.op_str}"} for i, (key, ins) in enumerate(cases)])
    (out / "inventory.json").write_text(json.dumps(inventory, indent=2) + "\n")
    if not cases:
        raise RuntimeError("No eligible cases selected")
    print(f"{len(forms)} eligible forms; selected {len(cases)} encodings", flush=True)
    source = out / "generated"
    source.mkdir()
    manifest = out / "manifest.txt"
    manifest.write_text("".join(f"{i} {bytes(ins.bytes).hex()}\n" for i, (_, ins) in enumerate(cases)))
    with (out / "translation.tsv").open("wb") as results:
        run([args.emitter.resolve(), manifest, source], out / "emitter.log", stdout=results)
    successful, translation_errors = set(), {}
    for line in (out / "translation.tsv").read_text().splitlines():
        index, status, *message = line.split("\t")
        index = int(index)
        if status == "ok":
            successful.add(index)
        else:
            translation_errors[index] = "\t".join(message)
    if successful | set(translation_errors) != set(range(len(cases))):
        raise RuntimeError("Incomplete emitter output")
    print(f"{len(successful)} translated; {len(translation_errors)} translation errors", flush=True)
    code = bytearray()
    for _, ins in cases:
        snippet = bytes(ins.bytes) + b"\xc3"
        code += snippet + b"\xcc" * (64 - len(snippet))
    (out / "code.bin").write_bytes(code)
    trials = []
    rnd = random.Random(args.seed)
    with (out / "inputs.bin").open("wb") as inputs:
        inputs.write(struct.pack("<I", len(cases) * (args.trials + BOUNDARY_TRIALS)))
        for i, (_, ins) in enumerate(cases):
            for g, xmm, flags, seed in make_inputs(ins, args.trials, rnd):
                inputs.write(struct.pack("<I", i) + STATE.pack(*g, xmm, flags) + struct.pack("<I", seed))
                trials.append((i, g))
    include = ["-I", args.framework.resolve() / "runtime", "-I", HERE.parent / "include"]
    common = ["clang", "-std=gnu11", "-ffp-contract=off", *include]
    native = out / "native"
    run([*common, "-O1", "-DX86", HERE / "fuzz_harness.c", HERE / "fuzz_x86.S", "-lm", "-o", native], out / "native-build.log")
    with (out / "native.out").open("wb") as output:
        run([native, out / "inputs.bin", out / "code.bin"], out / "native-run.log", stdout=output)
    native_faults = collections.defaultdict(collections.Counter)
    native_valid = collections.Counter()
    for (index, _), record in zip(trials, read_records(out / "native.out", len(trials)), strict=True):
        if record[0]:
            native_faults[index][record[0]] += 1
        else:
            native_valid[index] += 1
    zero_valid = [i for i in range(len(cases)) if not native_valid[i]]
    summary = {"translation_errors": translation_errors,
               "native_faults": {i: dict(signals) for i, signals in native_faults.items()},
               "encodings_without_valid_reference": zero_valid, "variants": {}}
    failed = bool(translation_errors or zero_valid)
    for architecture in ("host", "aarch64"):
        target = [] if architecture == "host" else ["--target=aarch64-linux-gnu", "--gcc-toolchain=/usr", "-march=armv8-a", "-static"]
        for optimization in ("O1", "O2"):
            name = f"{architecture}-{optimization}"
            build = out / name
            build.mkdir()
            compile_errors, objects, available = {}, [], set()
            ordered = sorted(successful)
            for start in range(0, len(ordered), 48):
                indices = ordered[start:start + 48]
                chunk = build / f"chunk_{start}.c"
                chunk.write_text("".join(f'#include "{source / f"case_{i}.c"}"\n' for i in indices))
                obj = chunk.with_suffix(".o")
                command = [*common, *target, f"-{optimization}", "-c"]
                try:
                    run([*command, chunk, "-o", obj], chunk.with_suffix(".log"), stdout=subprocess.DEVNULL)
                    objects.append(obj)
                    available.update(indices)
                except RuntimeError:
                    for i in indices:
                        obj = build / f"case_{i}.o"
                        try:
                            run([*command, source / f"case_{i}.c", "-o", obj], obj.with_suffix(".log"), stdout=subprocess.DEVNULL)
                            objects.append(obj)
                            available.add(i)
                        except RuntimeError as error:
                            compile_errors[i] = str(error)
            table = build / "table.c"
            table.write_text('#include "cpu.h"\n' + "".join(f"void F_{BASE + i * 64:x}(CPU*);\n" for i in sorted(available)) +
                             "const gfn fuzz_fns[] = {\n" + ",\n".join(f"F_{BASE + i * 64:x}" if i in available else "0" for i in range(len(cases))) +
                             f"\n}};\nconst unsigned fuzz_n = {len(cases)};\n")
            binary = build / "runner"
            run([*common, *target, f"-{optimization}", HERE / "fuzz_harness.c", table, *objects, "-lm", "-o", binary], build / "link.log")
            command = [binary, out / "inputs.bin", out / "code.bin"]
            if architecture == "aarch64":
                command.insert(0, "qemu-aarch64")
            with (build / "results.out").open("wb") as output:
                run(command, build / "run.log", timeout=1800, stdout=output)
            counts = collections.Counter()
            failures = []
            replayed = set()
            native_records = read_records(out / "native.out", len(trials))
            translated_records = read_records(build / "results.out", len(trials))
            for trial, ((i, g), reference, actual) in enumerate(zip(trials, native_records, translated_records, strict=True)):
                if reference[0]:
                    counts["native_faults"] += 1
                    continue
                if i not in available:
                    counts["unavailable_translation"] += 1
                    continue
                diffs = differences(cases[i][1], g, reference, actual)
                if diffs:
                    counts["mismatches"] += 1
                    if i not in replayed:
                        with (out / "inputs.bin").open("rb") as inputs:
                            inputs.seek(4 + trial * 400)
                            (build / f"replay_{i}.bin").write_bytes(struct.pack("<I", 1) + inputs.read(400))
                        replayed.add(i)
                    failures.append({"trial": trial, "case": i, "differences": diffs,
                                     "expected_state": [*reference[1][:16], reference[1][16].hex(), reference[1][17]],
                                     "actual_state": [*actual[1][:16], actual[1][16].hex(), actual[1][17]]})
                else:
                    counts["passed"] += 1
            # Exhaust the readers to validate trailing data after the last record.
            if next(native_records, None) is not None or next(translated_records, None) is not None:
                raise RuntimeError("Unexpected record")
            counts["failing_encodings"] = len({f["case"] for f in failures})
            summary["variants"][name] = {"counts": dict(counts), "compile_errors": compile_errors,
                                          "failures": failures}
            print(name, dict(counts), flush=True)
            failed |= bool(compile_errors or failures or not counts["passed"])
            (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    return int(failed)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        print(error, file=sys.stderr)
        sys.exit(2)
