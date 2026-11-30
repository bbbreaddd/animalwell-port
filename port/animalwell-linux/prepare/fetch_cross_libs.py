"""Extract Ubuntu Noble ARM64 ABI-compatible development libraries privately."""
import argparse
import lzma
from pathlib import Path
import subprocess
import urllib.request
import hashlib

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('output', type=Path)
a = parser.parse_args()
a.output.mkdir(parents=True, exist_ok=True)
base = 'https://ports.ubuntu.com/ubuntu-ports/'
wanted = {'libsdl2-dev', 'libsdl2-2.0-0', 'libegl-dev', 'libgl-dev', 'libgles-dev', 'libgles2', 'libvkd3d-dev', 'libvkd3d-headers', 'libvkd3d-shader1', 'libspirv-cross-c-shared-dev', 'libspirv-cross-c-shared0', 'spirv-tools'}
for component in ('main', 'universe'):
    data = lzma.decompress(urllib.request.urlopen(base + 'dists/noble/' + component + '/binary-arm64/Packages.xz').read()).decode()
    for stanza in data.split('\n\n'):
        fields = dict(line.split(': ', 1) for line in stanza.splitlines() if ': ' in line and not line.startswith(' '))
        if fields.get('Package') not in wanted:
            continue
        blob = urllib.request.urlopen(base + fields['Filename']).read()
        if hashlib.sha256(blob).hexdigest() != fields['SHA256']:
            raise RuntimeError('Package checksum mismatch')
        deb = a.output / Path(fields['Filename']).name
        deb.write_bytes(blob)
        subprocess.run(['dpkg-deb', '-x', str(deb), str(a.output)], check=True)
        print(fields['Package'], fields['Version'], flush=True)
        wanted.remove(fields['Package'])
if wanted:
    raise RuntimeError(f'Missing packages: {wanted}')
