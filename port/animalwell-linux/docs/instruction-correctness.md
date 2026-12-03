# Instruction correctness and runtime coverage

`aw-translate` emits bitwise XOR for XORPS, XORPD and PXOR. ANDNPS,
ANDNPD and PANDN retain `~destination & source`. RCPSS, RCPPS and RSQRTSS
use the Intel reference estimate tables in `include/x86_estimates.h`.
The recovered math helpers wrap the same implementation. These estimates
intentionally reproduce the reference SSE results rather than precise division.
They do not claim to reproduce every x86 vendor's approximation circuit.

The helper uses bit operations and memcpy so C and C++ share the same handling
of signed zero, subnormals, infinities and NaNs without aliasing violations.
Scalar instructions preserve the destination's upper lanes. Both desktop
translated execution and the handheld compiler disable FP contraction.
`aw-translate` embeds the helper headers and writes them alongside directory output;
boot slicing copies them into the private build. Stdout output requires both
headers on the C include path.

The additional `include/x86_semantics.h` helpers preserve x86 NaN signs and
payloads for arithmetic and square root, and implement AESIMC, AESDEC and
AESDECLAST without requiring ARM crypto extensions. Shift and rotate emission
preserves defined flags at zero counts, clears the upper half of 32-bit register
destinations, and handles carry for narrow SAR counts beyond the operand width.
The emitter also supports the corpus's bit scans, RCR, locked XADD, packed
conversions, forward string operations and PCMPISTRI mode `0x0d` (implicit words,
equal ordered, positive polarity, least-significant index). Other PCMPISTRI
modes still fail explicitly. String emission uses the runtime's forward-direction
contract; AF and MXCSR exception-status bits remain outside its tracked state.
Instruction semantics follow the [Intel instruction-set reference](https://cdrdv2-public.intel.com/868137/325462-089-sdm-vol-1-2abcd-3abcd-4.pdf)
and [AES instruction definitions](https://www.intel.com/content/dam/doc/white-paper/advanced-encryption-standard-new-instructions-set-paper.pdf).

## Tests

Configure with Clang and `AW_FRAMEWORK` pointing to the pinned framework checkout
(`d519b5a748e94e620880a4de8efe5979ef7c7018`). Build `instruction-test-O1` and
`instruction-test-O2`, then run `ctest -R '^instruction-' --output-on-failure`.
The tests send synthetic bytes through the production emitter and execute its C
against the pinned CPU header. Intel x86 hosts compare estimates with real SSE instructions; other hosts use
independent special-value fixtures. Bitwise cases compare against SSE on every
x86 host and independent integer expectations elsewhere.

The x86 cases cover every exponent and lookup-table boundary, signed inputs,
register/memory operands, self operands and upper-lane preservation.

To exercise the actual ARM64 compiler shipped to players, set
`AW_HANDHELD_TEST_KIT` to an extracted kit, build `handheld-test-command` and
`emit-instruction-tests`, and run `ctest -R instruction-packaged-handheld`.
This uses the same cc1 argument builder as `aw-compile`, including `-O1` and
`-ffp-contract=off`. On x86 it requires qemu-aarch64, Clang's ARM64 linker
support, and an ARM64 runtime sysroot. The test script accepts overrides for
the runner, linker and runtime sysroot. No game assets are used by these tests.

## Runtime inventory

Regenerate full translation and run `prepare/generate_boot_slice.py` before
`tests/audit_runtime.py GENERATED --binary AW_BOOT`. Schema 2 inventories direct
calls, conservative native file dependencies, jump-table destinations, callback
candidates, declared thread/sort/exit registrations, and fatal boundaries.
`patches/runtime_dependencies.json` declares native dispatch sources and guest
callback registrations that cannot be recovered reliably from direct calls.
Native file edges deliberately overapproximate helper and function-pointer calls.

Every unsupported boundary needs an individual entry in
`patches/runtime_exemptions.json`, with a reason and evidence. Jump destinations
and missing function/import callers are pinned so changed dependencies require
review. New boundaries, stale exemptions, unhandled published callback slots,
missing native symbols, and undeclared native dependencies fail the audit.
Run `ctest -R runtime-audit-regressions` for synthetic failure cases.

An accepted exemption is a documented limitation, not proof of unreachability.
The inventory retains unresolved data-dependent indirect calls and does not
certify that all gameplay paths are implemented. In particular:

- CPUID leaf 1 ECX bit 25 remains clear, selecting the existing software AES
  paths by default. The indexed AES decryption branches now translate and no
  longer need fatal-boundary exemptions; unrelated AES encryption/key-generation
  instructions remain unsupported.
- Windows modal error dialogs remain unsupported, including the initialization
  failure path through `140010c70` and MessageBoxA.
- Original Windows/Steam backend dependencies remain indexed but unsupported.
- Original INT3 paths and out-of-table jump defaults intentionally remain fatal.

`140120b4c` is the original MSVC assertion handler. `140116ea0` searches UTF-16
strings and is referenced by the original Windows discovery function `1400170b0`.
Neither is counted as implemented merely because the normal direct closure
avoids it.

## Function metadata

The supported executable's function `140073200` ends at `1400733b3` inclusive.
Its dispatch at `140073255` reads four 32-bit entries beginning at `1400733b4`;
the destinations are `140073257`, `140073319`, `140073295` and `1400732d8`.
The table has analyzed references at `140073247` and `14007324e`, inside the
dispatch calculation, and no analyzed call reference. It is excluded from the
function metadata and translation ranges. Decode failures now fail translation
without an address-specific exception.
