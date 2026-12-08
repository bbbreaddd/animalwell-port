"""Run synthetic translations through the packaged ARM64 compiler and CPU fixtures."""
import argparse
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ('emitter', 'command_driver', 'framework', 'kit'):
        parser.add_argument(argument, type=Path)
    parser.add_argument('--runner', default='qemu-aarch64')
    parser.add_argument('--linker', default='clang')
    parser.add_argument('--sysroot', type=Path, default=Path('/usr/aarch64-linux-gnu'))
    args = parser.parse_args()
    tools = args.kit.resolve() / 'toolchain'
    compiler = tools / 'bin/clang-17'
    loader = tools / 'lib/ld-musl-aarch64.so.1'
    if not compiler.is_file() or not loader.is_file():
        parser.error('Kit must contain toolchain/bin/clang-17 and toolchain/lib/ld-musl-aarch64.so.1')
    native = platform.machine().lower() in ('aarch64', 'arm64')
    if not native and not shutil.which(args.runner):
        parser.error('ARM64 execution requires the specified QEMU runner')
    runner = [] if native else [args.runner]
    encoded = subprocess.check_output([args.command_driver.resolve(), tools])
    command = [part.decode() for part in encoded.split(b'\0') if part]
    compile_prefix = runner + [str(loader), '--library-path', str(tools / 'lib')] + command
    with tempfile.TemporaryDirectory(prefix='aw-instructions-') as temporary:
        work = Path(temporary)
        probe = work / 'probe.c'
        probe.write_text('int probe(void) { return 0; }\n')
        invalid = subprocess.run(compile_prefix + ['-mllvm', '-aw-invalid-backend-option',
            '-o', str(work / 'invalid.o'), str(probe)], capture_output=True, text=True)
        if invalid.returncode == 0 or 'aw-invalid-backend-option' not in invalid.stderr:
            raise RuntimeError('Packaged compiler must reject unknown LLVM backend options')
        generated = work / 'instructions.c'
        subprocess.run([args.emitter.resolve(), generated], check=True)
        includes = ['-I', str(ROOT / 'include'), '-I', str(args.framework.resolve() / 'runtime')]
        prelude = work / 'prelude.h'
        prelude.write_text('#include "cpu.h"\n#include "x86_estimates.h"\n#include "x86_semantics.h"\n')
        pch = work / 'prelude.pch'
        precompile = list(compile_prefix)
        precompile[precompile.index('-emit-obj')] = '-emit-pch'
        subprocess.run(precompile + includes + ['-x', 'c-header', '-o', str(pch), str(prelude)], check=True)
        objects = []
        for source in (generated, ROOT / 'tests/instruction_semantics.c'):
            obj = work / (source.stem + '.o')
            subprocess.run(compile_prefix + includes + ['-include-pch', str(pch),
                '-o', str(obj), str(source)], check=True)
            objects.append(str(obj))
        binary = work / 'instruction-test'
        link = [args.linker]
        if not native:
            link += ['--target=aarch64-linux-gnu', '--gcc-toolchain=/usr']
        subprocess.run(link + objects + ['-lm', '-o', str(binary)], check=True)
        execute = [] if native else [args.runner, '-L', str(args.sysroot)]
        subprocess.run(execute + [str(binary)], check=True)


if __name__ == '__main__':
    main()
