from pathlib import Path
import tempfile, struct, subprocess
P=Path
def n(*v):return struct.pack('<'+'I'*len(v),*v)
def shard(value):
 strings=b'common\0oslist\0'
 body=b'\0'*20+b'\0'+n(0)+b'\1'+n(1)+value+b'\0\x08\x08'
 return n(0x0756442a,0,0,0,1,16,2,len(strings),len(body),0,0)+n(321,0,len(body),0)+strings+body
def check(path,id,rc,answer=''):
 p=subprocess.run(['./build/appinfo-platform',str(path),str(id)],text=True,capture_output=True,timeout=10)
 assert (p.returncode,p.stdout.strip())==(rc,answer),(p.returncode,p.stdout,p.stderr)
with tempfile.TemporaryDirectory(dir='.') as root:
 p=P(root)/'appinfo_1.vdf'
 check(p,321,2)
 p.write_bytes(b'');check(p,321,2)
 p.write_bytes(shard(b'windows')[:-1]);check(p,321,2)
 p.write_bytes(shard(b'windows'));check(p,0,2);check(p,322,3)
 check(root,321,0,'AppID 321 platform=Windows')
 p.write_bytes(shard(b'windows,macos'));check(root,321,0,'AppID 321 platform=macOS')
 p.write_bytes(shard(b''));check(root,321,3)
 p.write_bytes(shard(b'windows'));(P(root)/'appinfo_2.vdf').write_bytes(p.read_bytes());check(root,321,3)
print('9 platform controls passed')
