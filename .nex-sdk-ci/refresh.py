"""Only replace the explicitly listed guides, verifying all other member hashes."""
from pathlib import Path
import hashlib,io,json,sys,tarfile,gzip,copy
docs,archive,destination,required,revision=sys.argv[1:6]
docs,archive,destination=map(Path,(docs,archive,destination))
def digest(data):return hashlib.sha256(data).hexdigest()
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
assert sha(archive)==required
base=archive.name.removesuffix('.tar.gz')
prefix=base+'/'
mf='share/nex/sdk-bundle.json'
names=Path(__file__).with_name('paths.txt').read_text().splitlines()
assert len(names)==len(set(names))==21 and all(n.endswith('.md') or n=='llms.txt' for n in names)
updates={'share/nex/'+name:(docs/name).read_bytes() for name in names}
assert b'1.4.0' in updates['share/nex/README.md'] and b'v1.4.0/nex-sdk-1.4.0-windows' in updates['share/nex/README.ru.md']
with tarfile.open(archive,'r:gz') as src:
 old=json.loads(src.extractfile(prefix+mf).read())
assert old['toolchain']=='1.4.0' and old['language']=='0.30'
new=copy.deepcopy(old)
for name,body in updates.items():
 row=new['files'][name]
 assert row['executable']==False
 row.update(sha256=digest(body),bytes=len(body))
changed={k for k,v in old['files'].items() if new['files'][k]!=v}
assert changed==set(updates),(changed-set(updates),set(updates)-changed)
updates[mf]=(json.dumps(new,indent=2)+'\n').encode()
output=destination/archive.name
destination.mkdir(parents=True,exist_ok=True)
seen=set()
with tarfile.open(archive,'r|gz') as src,output.open('xb') as raw,gzip.GzipFile(filename='',mode='wb',mtime=0,fileobj=raw,compresslevel=6) as gz,tarfile.open(fileobj=gz,mode='w|',format=tarfile.PAX_FORMAT) as out:
 for member in src:
  if member.isdir():
   out.addfile(member);continue
  assert member.name.startswith(prefix)
  name=member.name[len(prefix):]
  assert name not in seen
  seen.add(name)
  if member.issym():
   assert old['files'][name]=={'symlink':member.linkname}
   out.addfile(member);continue
  assert member.isfile()
  data=src.extractfile(member).read()
  if name!=mf:
   row=old['files'][name]
   assert row['bytes']==len(data) and row['sha256']==digest(data) and row['executable']==bool(member.mode&0o111),name
  if name in updates:data=updates[name]
  member.size=len(data)
  out.addfile(member,io.BytesIO(data))
assert seen==set(old['files'])|{mf}
report={'path':archive.name,'sha256':sha(output),'bytes':output.stat().st_size,'files':len(old['files']),'source_commit':revision,'unchanged_binary_source_commit':'14b61fd55ebc0650ce4356124206849a9e0b0600','previous_digest':required,'documentation':sorted(changed),'unchanged_files':len(old['files'])-len(changed),'manifest_sha256':digest(updates[mf])}
print(json.dumps(report,indent=2))
