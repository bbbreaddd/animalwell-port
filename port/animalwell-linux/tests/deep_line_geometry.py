#!/usr/bin/env python3
"""Build the focused line oracle against the original executable and generated boot.
No proprietary machine code is stored in this test; only the audited 354-byte
leaf is executed, in an isolated process. Requires Linux x86-64 and gcc/g++.
"""
from pathlib import Path
import argparse, hashlib, platform, struct, subprocess, tempfile
p=argparse.ArgumentParser();p.add_argument('--exe',required=True,type=Path);p.add_argument('--boot',required=True,type=Path)
a=p.parse_args()
if platform.system() != 'Linux' or platform.machine() not in ('x86_64','amd64'):raise SystemExit('Original machine-code oracle requires Linux x86-64')
root=Path(__file__).resolve().parents[1]
b=a.exe.read_bytes();pe=struct.unpack_from('<I',b,0x3c)[0];count=struct.unpack_from('<H',b,pe+6)[0];optional=struct.unpack_from('<H',b,pe+20)[0]
def read_va(va,size):
 rva=va-0x140000000
 for i in range(count):
  at=pe+24+optional+40*i
  vs,sva,rs,rp=struct.unpack_from('<4I',b,at+8)
  if sva<=rva and rva+size<=sva+rs:return b[rp+rva-sva:rp+rva-sva+size]
 raise ValueError('address outside file sections')
leaf=read_va(0x140001ef0,354)
# Lock this original-code oracle to the instruction sequence independently reviewed.
expected='ea672199e32fcef3d49f9424faca797d3025a2adeb560334877f3b49ef061935'
if hashlib.sha256(leaf).hexdigest()!=expected:raise SystemExit('Unsupported original line-emitter bytes')
if read_va(0x142098fa4,4)!=struct.pack('<f',0.5):raise SystemExit('Unexpected original half-pixel constant')
with tempfile.TemporaryDirectory(prefix='aw-line-oracle-') as d:
 out=Path(d);(out/'line.bin').write_bytes(leaf)
 def run(argv):subprocess.run([str(v) for v in argv],check=True)
 common=['-O2','-ffp-contract=off','-fno-fast-math','-ffunction-sections','-fdata-sections','-I'+str(root/'include'),'-I'+str(a.boot)]
 for name in ['geometry_primitives','geometry_alloc','geometry_emit']:
  run(['gcc','-std=c11',*common,'-c',root/'patches/game_replacements'/f'{name}.c','-o',out/f'{name}.o'])
 run(['gcc','-std=gnu11',*common,'-DF_140001ef0=deep_translated_line','-c',a.boot/'boot_140001ef0.c','-o',out/'translated.o'])
 run(['g++','-std=c++20',*common,'-c',root/'patches/game_replacements/recovered_geometry_leaves.cpp','-o',out/'bridge.o'])
 run(['g++','-std=c++20',*common,'-Wall','-Wextra','-Werror',root/'tests/deep_line_geometry.cpp',*sorted(out.glob('*.o')),'-Wl,--gc-sections','-lm','-o',out/'line-test'])
 run([out/'line-test',out/'line.bin'])
