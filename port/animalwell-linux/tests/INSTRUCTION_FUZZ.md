# Instruction differential tests

`insn_fuzz.py` adapts the collection policy and native trampoline from
[Recomp-Framework](https://github.com/NightSightProductions/Recomp-Framework/tree/main/tests)
to the C++ translator. The framework supplies `runtime/cpu.h`; translation does
not call `recomp64.py`. Run on Linux x86-64 with Python Capstone 5, Clang, the
ARM64 GCC sysroot/static libc, and `qemu-aarch64` available.

Configure the normal host build with `AW_FRAMEWORK` pointing at the private
framework checkout and `Python3_EXECUTABLE` selecting a Python with Capstone
installed (for example, `-DPython3_EXECUTABLE=/usr/bin/python3`), then build:

```sh
cmake --build build --target emit-fuzz-tests fuzz-native instruction-test-O1 instruction-test-O2 -j2
ctest --test-dir build -R '^instruction-' --output-on-failure
python3 tests/insn_fuzz.py '/path/to/Animal Well.exe' \
  --emitter build/emit-fuzz-tests --framework /path/to/Recomp-Framework \
  --output build/private/fuzz --seed 1234 --trials 24
```

Each run needs a new empty output directory. For a smaller smoke run, add
`--only add,sub,xorps,andnps,shl,cmove --max-forms 12 --trials 4`.
The output directory must remain private: it contains executable-derived bytes,
generated C, and binaries.

The corpus covers all mapped `.pdata` function ranges, including chained ranges,
without the upstream 16 KiB per-function cap. It does not discover code outside
these ranges or establish that every decoded range is reachable game code.
Forms use mnemonic, operand kinds and widths, high-byte register identity, and
indexed-memory presence; up to two distinct encodings represent each form.
Control flow, stack/PC/segment-dependent operations, privileged operations,
AVX, x87/MMX, and the upstream exclusion list are inventoried but not executed.
An eligible form that the C++ translator rejects is a failure, not an exclusion.

Each encoding gets deterministic random inputs plus eight boundary trials.
Memory addresses are bounded and aligned; string counts are bounded and include
overlapping source/destination ranges. Flags CF/PF/ZF/SF/OF and MXCSR are
initialized identically. The test-only emitter mode imports/exports flags through
`fuzz_flags`; production emission retains its existing initialization. Execution
is sequential. RSP belongs to the harness and is excluded from register equality;
all other GPRs and all 16 XMM registers are compared. Architecturally undefined
flags and zero-source BSF/BSR destinations are masked. Floating-point comparisons
are bit-exact, including NaNs and signed zeros. MXCSR status bits and x87/AVX
state are not compared.

A 4 KiB window around the generated memory addresses is randomized; the rest
of the scratch mapping starts at zero. Every byte of the 1 MiB mapping is reset
and checked. Output stores all
changed bytes in increasing address order without a count cap. Native faults
are recorded by encoding and signal, and are never counted as passes. An
encoding without any valid native reference fails the run. A translated fault
for a valid native input is a mismatch. Translation/compilation failures,
malformed records, mismatches, and absence of passing trials produce nonzero
exit status. Remaining independent cases still run.

`inventory.json` contains forms, original addresses, bytes, exclusions, input
seed, artifact identities, and invocation. `translation.tsv` lists emitter
failures. `summary.json` contains counts and mismatches for host/ARM64 at both
`-O1` and `-O2`. Compiler and runtime commands/logs sit beside their artifacts.
The binary input stores a 32-bit trial count followed by 400-byte trials:
32-bit encoding index, 392-byte state, and 32-bit memory seed. A state contains
16 little-endian 64-bit GPRs, 256 XMM bytes, and 64-bit input flags.

Each failing encoding also gets a single-trial replay input in its variant
directory. Reproduce native and translated results using the same input:

```sh
build/private/fuzz/native build/private/fuzz/host-O1/replay_123.bin \
  build/private/fuzz/code.bin > build/private/fuzz/reference-replay.out
build/private/fuzz/host-O1/runner build/private/fuzz/host-O1/replay_123.bin \
  build/private/fuzz/code.bin > build/private/fuzz/translated-replay.out
```

For ARM64, prefix its runner command with `qemu-aarch64`. Encoding IDs refer to
`inventory.json`. Trial numbers in `summary.json` also index the original
`inputs.bin`, so every failing trial can be extracted without regenerating RNG
state.

## Recorded whole-executable run

On 2026-11-30, seed 1234 with 24 random and eight boundary trials inventoried
598 eligible forms and selected 1,092 encodings. Of these, 1,049 translated and
43 failed translation. All 34,944 native reference trials completed without a
fault. There were no compilation failures.

| Translated execution | Passing trials | Mismatching trials | Failing encodings | Unavailable trials |
| --- | ---: | ---: | ---: | ---: |
| x86-64, `-O1` | 33,546 | 22 | 9 | 1,376 |
| x86-64, `-O2` | 33,546 | 22 | 9 | 1,376 |
| ARM64/QEMU, `-O1` | 33,399 | 169 | 25 | 1,376 |
| ARM64/QEMU, `-O2` | 33,399 | 169 | 25 | 1,376 |

The run exited with status 1. The host mismatches involve 32-bit variable-count
SHL/SHR/SAR/ROL and flags from an 8-bit SAR. The 32-bit cases expose upper halves
that the native instruction clears even when the masked count is zero; the
translation leaves them unchanged. The narrow SAR cases expose carry handling
when the count exceeds the operand width.

ARM64 adds bit differences in floating-point subtraction, division, and square
root, including NaN signs. These are strict comparison failures; this run does
not establish whether each one affects reachable gameplay.

Translation failures include explicit AES traps, BSF/BSR, PCMPISTRI, RCR, several
SIMD conversions, string instructions, and other unsupported forms. AVX and the
other inventoried exclusions are additional coverage gaps, outside these 43
failures. None of these counts is a whole-game correctness rate.

The host used Ubuntu Clang 18.1.3, Python 3.12.3, Capstone 5.0.7, and QEMU 8.2.2.
Private artifacts are in `build-correctness/private/fuzz-final/`; use a new output
directory when reproducing. The instruction CTest selection passed all five
registered checks, including the new six-case tester regression suite. An
unsupported-only BSR run also returned status 1 after completing every variant.
