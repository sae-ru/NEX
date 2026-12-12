"""Compare the published SDK with the exact Windows release archive."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
from urllib.request import urlopen

source, artifact, output = map(Path, sys.argv[1:])
record = Path(__file__).with_name('compat-baseline.json')
baseline = json.loads(record.read_bytes())
row = baseline['targets']['windows-x86_64']['archive']
archive = artifact/'nex-sdk-1.4.0-windows-x86_64.tar.gz'
fresh = json.loads((artifact/'windows-x86_64-fresh.json').read_bytes())
with archive.open('rb') as handle:
    assert hashlib.file_digest(handle, 'sha256').hexdigest() == fresh['archive_sha256'] and fresh['ok']
assert fresh['source_commit'] == subprocess.check_output(['git','-C',source,'rev-parse','HEAD'],text=True).strip()
work = output.parent/'compat-input'
work.mkdir(parents=True, exist_ok=True)
old = work/row['name']
url = f"https://github.com/sae-ru/NEX/releases/download/{baseline['tag']}/{old.name}"
with urlopen(url, timeout=60) as response, old.open('wb') as handle:
    shutil.copyfileobj(response,handle)
manifest = work/'proposal/share/nex/sdk-bundle.json'
manifest.parent.mkdir(parents=True)
with tarfile.open(archive,'r:gz') as tar:
    manifest.write_bytes(tar.extractfile(archive.name.removesuffix('.tar.gz')+'/share/nex/sdk-bundle.json').read())
env=dict(os.environ,NEX_NODE=shutil.which('node'),NEX_TSC=str((source/'web/node_modules/typescript/bin/tsc').resolve()))
subprocess.run([sys.executable,'-B',source/'tools/sdk_compatibility.py','--release-record',record,'--baseline-archive',old,
                '--candidate-archive',archive,'--candidate-bundle',work/'proposal','--output',output],env=env,check=True)
