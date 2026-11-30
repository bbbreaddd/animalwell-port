"""Compare private native output with the unmodified editor's asset export."""
import argparse
from pathlib import Path
import hashlib
import json

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('cache',type=Path)
p.add_argument('reference',type=Path)
a=p.parse_args()
hashes=[]
for i in range(676):
    x=(a.cache/f'{i}.bin').read_bytes()
    if x != (a.reference/f'{i}.bin').read_bytes():
        raise RuntimeError(f'Asset mismatch: {i}')
    hashes.append(hashlib.sha256(x).hexdigest())
maps=[]
for i in (300,157,193,52,222):
    x=(a.cache/f'{i}.bin').read_bytes();y=(a.reference/f'{i}.map').read_bytes()
    payload=16+int.from_bytes(x[4:6],'little')*7048
    if x[:payload]!=y[:payload] or (i!=222 and x!=y):
        raise RuntimeError(f'Map mismatch: {i}')
    maps.append({'id':i,'rooms':int.from_bytes(x[4:6],'little'),'exact':x==y,'payload_equal':True})
print(json.dumps({'assets_equal':676,'hashes':hashes,'maps':maps},indent=2))
