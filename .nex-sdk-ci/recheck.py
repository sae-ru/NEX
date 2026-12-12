"""Apply a documentation-only delta to a verified build. Check the delivered archive."""
import hashlib,json,os,sys,shutil,subprocess,tarfile
from pathlib import Path
from urllib.request import urlopen
src=Path("nex-main").resolve()
recipe=Path(__file__).resolve().parent
windows=sys.platform=='win32'
host='windows-x86_64' if windows else 'linux-x86_64'
target='windows-x86_64' if windows else 'linux-amd64'
triple='x86_64-w64-windows-gnu' if windows else 'x86_64-pc-linux-gnu'
expected='e587ae6dc9841e5a0705ca35ad745638f7babb0a3917ca362f6e16dc4d433c78' if windows else 'e702e3d2e1ad02f6970a4a3c0130dd37fe57496ee1764591c3cfdf619c054aac'
revision=subprocess.check_output(['git','-C',src,'rev-parse','HEAD'],text=True).strip()
assert revision=='e6f6519cd13af00ef240e40f7c3b56d2bba4bfa1'
name=f'nex-sdk-1.4.0-{host}.tar.gz'
[prior]=Path('original').rglob(name)
root=Path('artifacts').resolve()
work=Path(os.environ['RUNNER_TEMP'])/'d140'
root.mkdir();work.mkdir()
def call(*args,**kw):
 subprocess.run([sys.executable,'-B',*args],check=True,**kw)
receipt=root/f'{host}-archive.json'
with receipt.open('wb') as f:
 call(recipe/'refresh.py',src,prior,root,expected,revision,stdout=f)
archive=root/name
built=json.loads(receipt.read_bytes())
print(host,built['sha256'],built['unchanged_files'],'unchanged entries',flush=True)
registry=work/'registry'
for package in ('workboard_pg','workboard_jobs'):
 shutil.copytree(src/'packages'/package,registry/package/'0.1.0')
call(recipe/'fresh-sdk.py','--archive',archive,'--scratch',work/'fresh','--tools',src/'tools','--output',root/f'{host}-fresh.json',
 '--sha256',built['sha256'],'--commit',revision,'--host',triple,'--registry',registry,
 '--plugin',src/'plugins/releases/nex-developer-tools-0.1.15-codex.zip')
record=recipe/'compat-baseline.json'
base=json.loads(record.read_bytes())
row=base['targets'][target]['archive']
old=work/row['name']
subprocess.run(['curl.exe' if windows else 'curl','-fsSL','--retry','3',
 'https://github.com/sae-ru/NEX/releases/download/'+base['tag']+'/'+old.name,'-o',str(old)],check=True)
with old.open('rb') as f:assert hashlib.file_digest(f,'sha256').hexdigest()==row['sha256']
candidate=work/'fresh'/'Fresh install, % SDK'/name.removesuffix('.tar.gz')
assert (candidate/'share/nex/sdk-bundle.json').is_file()
env=dict(os.environ,NEX_NODE=shutil.which('node'),NEX_TSC=str((src/'web/node_modules/typescript/bin/tsc').resolve()))
call(src/'tools/sdk_compatibility.py','--release-record',record,'--baseline-archive',old,'--candidate-archive',archive,'--candidate-bundle',candidate,'--output',work/'compatibility',env=env)
shutil.copy2(work/'compatibility/report.json',root/'compatibility.json')
