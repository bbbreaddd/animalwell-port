#!/usr/bin/env python3
"""Run the radial oracle against the SHA-locked original executable.

Only audited geometry and scalar trigonometry leaves are mapped/executed. The
game is not launched. Original bytes exist only in a temporary directory and
are never embedded in this test or its output. Requires Linux x86-64, gcc/g++.
"""
from pathlib import Path
import argparse
import hashlib
import platform
import struct
import subprocess
import tempfile

p = argparse.ArgumentParser()
p.add_argument('--exe', required=True, type=Path)
p.add_argument('--boot', type=Path, help='Also check the complete translated note caller and actual bridge')
p.add_argument('--sanitize', action='store_true')
a = p.parse_args()
if platform.system() != 'Linux' or platform.machine() not in ('x86_64', 'amd64'):
    raise SystemExit('Original machine-code oracle requires Linux x86-64')
root = Path(__file__).resolve().parents[1]
exe = a.exe.read_bytes()
if hashlib.sha256(exe).hexdigest() != '783ce715d09ada0faf116c5130bf768dcb3777624206d42c5ae3e6d115c84346':
    raise SystemExit('Unsupported executable: radial oracle is SHA-locked')
pe = struct.unpack_from('<I', exe, 0x3c)[0]
sections = struct.unpack_from('<H', exe, pe + 6)[0]
optional = struct.unpack_from('<H', exe, pe + 20)[0]

def read_va(va, size):
    rva = va - 0x140000000
    for i in range(sections):
        at = pe + 24 + optional + 40 * i
        _, start, length, offset = struct.unpack_from('<4I', exe, at + 8)
        if start <= rva and rva + size <= start + length:
            return exe[offset + rva - start:offset + rva - start + size]
    raise ValueError('Requested original range is outside file-backed sections')

# Audited radial, scalar-CRT and primitive helper closure. Protections are
# POSIX PROT_READ/WRITE/EXEC bits.
regions = [
    (0x140018000, 8192, 5, [(0x140018fa0, 567), (0x1400191e0, 31)]),
    (0x140001000, 4096, 5, [(0x1400018c0, 210), (0x140001cb0, 34), (0x140001e70, 124)]),
    (0x140121000, 8192, 5, [(0x140121f30, 1279)]),
    (0x140127000, 8192, 5, [(0x140127e00, 1782)]),
    (0x14209b000, 4096, 1, [(0x14209b000, 4096)]),
    (0x142098000, 4096, 1, [(0x142098000, 4096)]),
    (0x14209c000, 4096, 1, [(0x14209c000, 4096)]),
    (0x1420a2000, 4096, 1, [(0x1420a2000, 4096)]),
    (0x1420a5000, 4096, 1, [(0x1420a5000, 4096)]),
    (0x1420a6000, 4096, 1, [(0x1420a6000, 4096)]),
    (0x1420a9000, 4096, 1, [(0x1420a9000, 4096)]),
    (0x142da4000, 4096, 1, []),  # zero feature selector: scalar CRT path
    (0x142be1000, 4096, 3, []),  # geometry context binding
    (0x142d28000, 4096, 3, []),  # scene/tick binding for translated note caller
]
with tempfile.TemporaryDirectory(prefix='aw-radial-') as directory:
    out = Path(directory)
    with (out / 'oracle.bin').open('wb') as target:
        target.write(struct.pack('<I', len(regions)))
        for address, size, protection, ranges in regions:
            body = bytearray(size)
            for source, length in ranges:
                body[source - address:source - address + length] = read_va(source, length)
            target.write(struct.pack('<QII', address, size, protection))
            target.write(body)
    def run(argv):
        subprocess.run([str(v) for v in argv], check=True, timeout=60)
    common = ['-O2', '-ffp-contract=off', '-fno-fast-math', '-frounding-math',
              '-ffunction-sections', '-fdata-sections',
              '-I' + str(root / 'include')]
    if a.sanitize:
        common += ['-fsanitize=undefined', '-fno-sanitize-recover=all']
    objects = []
    for name in ['geometry_primitives', 'geometry_alloc', 'geometry_emit', 'geometry_pack']:
        output = out / (name + '.o')
        run(['gcc', '-std=c11', *common, '-c', root / 'patches/game_replacements' / (name + '.c'), '-o', output])
        objects.append(output)
    if a.boot:
        common += ['-DAW_TEST_NOTE_CALLER', '-I' + str(a.boot)]
        leaves = ['14003b1e0', '140017dc0', '140017de0', '140017e40', '140017e50',
                  '140017eb0', '1400191e0', '140018fa0', '1400018c0', '140001cb0',
                  '140001e70', '14006ae40', '14001a6a0', '140002210']
        for name in leaves:
            defines = []
            if name == '140018fa0':
                defines = ['-DF_140018fa0=__real_F_140018fa0']
            elif name == '14006ae40':
                defines = ['-DF_14006ae40=deep_sprite_original']
            output = out / (name + '.o')
            run(['gcc', '-std=gnu11', *common, *defines, '-c', a.boot / ('boot_' + name + '.c'), '-o', output])
            objects.append(output)
        output = out / 'bridge.o'
        run(['g++', '-std=c++20', *common, '-c', root / 'patches/game_replacements/recovered_geometry_leaves.cpp', '-o', output])
        objects.append(output)
    run(['g++', '-std=c++20', *common, '-Wall', '-Wextra', '-Werror',
         root / 'tests/deep_radial_geometry.cpp', root / 'patches/game_replacements/radial_geometry.cpp',
         *objects, '-Wl,--gc-sections', '-lm', '-o', out / 'radial-test'])
    run([out / 'radial-test', out / 'oracle.bin'])
