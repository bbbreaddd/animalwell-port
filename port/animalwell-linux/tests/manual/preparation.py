"""Exercise preparation failures, interruption recovery and cache integrity privately."""
import argparse
import ctypes
import fcntl
import hashlib
from pathlib import Path
import select
import subprocess
import tempfile

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('prepare',type=Path)
p.add_argument('exe',type=Path)
a=p.parse_args();binary=a.prepare.resolve();exe=a.exe.resolve()
original=hashlib.sha256(exe.read_bytes()).hexdigest()
with tempfile.TemporaryDirectory(prefix='aw-preparation-') as directory:
    root=Path(directory);cache=root/'cache';cache.mkdir()
    save=root/'saves';save.mkdir();sentinel=save/'slot0.sav';sentinel.write_bytes(b'save-preservation-sentinel')
    def run(source=exe,ok=True):
        r=subprocess.run([str(binary),str(source),str(cache)],capture_output=True,text=True)
        if (r.returncode==0)!=ok:raise RuntimeError(r.stdout+r.stderr)
        return r
    assert 'Cannot open' in run(root/'missing.exe',False).stderr
    wrong=root/'wrong.exe';wrong.write_bytes(b'MZ unsupported version')
    assert 'Unsupported' in run(wrong,False).stderr
    with (cache/'prepare.lock').open('w') as lock:
        fcntl.flock(lock,fcntl.LOCK_EX)
        assert 'Another preparation' in run(ok=False).stderr
    # Block on a filesystem event instead of polling for the staging directory.
    libc=ctypes.CDLL(None,use_errno=True);notify=libc.inotify_init1(0)
    if notify<0:raise OSError(ctypes.get_errno(),'inotify_init1')
    import os
    try:
        if libc.inotify_add_watch(notify,os.fsencode(cache),0x100)<0:raise OSError(ctypes.get_errno(),'inotify_add_watch')
        process=subprocess.Popen([str(binary),str(exe),str(cache)],stdout=subprocess.PIPE,stderr=subprocess.PIPE)
        try:
            if not select.select([notify],[],[],15)[0]:raise RuntimeError('No staging creation event')
            os.read(notify,4096)
            process.kill();process.communicate(timeout=10)
        finally:
            if process.poll() is None:process.kill();process.wait()
    finally:os.close(notify)
    assert not list(cache.glob('*-v5-gles310')),'Interrupted preparation activated cache'
    recovered=run();assert 'Recovered interrupted' in recovered.stderr
    assert 'cache=reused' in run().stdout
    final=next(cache.glob('*-v5-gles310'));shader=final/'543.glsl';shader.write_bytes(shader.read_bytes()+b'corruption')
    assert 'integrity failure' in run(ok=False).stderr
    assert sentinel.read_bytes()==b'save-preservation-sentinel'
assert hashlib.sha256(exe.read_bytes()).hexdigest()==original
print('PASS: missing/unsupported EXE, concurrent preparation, interrupted recovery, cache reuse/corruption, source/save preservation')
