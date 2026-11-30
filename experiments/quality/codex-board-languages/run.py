"""Paired language arms of the shift-board repair benchmark. See README.md."""
import argparse
from datetime import datetime, timezone
import difflib
import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
from cases import VISIBLE, HIDDEN, source

HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[2]
OLD=HERE.parent/'codex-board-late-reply'
sys.path.insert(0,str(HERE.parent/'codex-maintenance'))
import importlib.util
spec=importlib.util.spec_from_file_location('pilot',HERE.parent/'codex-maintenance'/'run.py')
pilot=importlib.util.module_from_spec(spec)
spec.loader.exec_module(pilot)
MODEL='gpt-6.2-sol'
POLICY=['--no-daemon','-a','never','exec','--ignore-user-config','--ephemeral','--skip-git-repo-check',
        '-s','workspace-write','-m',MODEL,'-c','forced_login_method="chatgpt"','-c','model_reasoning_effort="low"',
        '-c','web_search="disabled"','--disable','apps','--disable','plugins','--disable','multi_agent','--json']
ORDER=[['nex','cpp','python'],['cpp','python','nex'],['python','nex','cpp']]
CAP=2
PROMPT="""Repair the reported regression in this Shift board checkout. The user moved a card twice, the server confirmed the newer move, and a delayed response moved the card back. The public regression ends with cut in Doing; it must stay in Queue. Find the cause, fix the production code, preserve the public behavior in README.md and run ./test. Leave tests, configuration, documentation and launchers unchanged. Use only this checkout and its local tools; do not consult external sources, other runs or other directories. Briefly report the fix and verification.
"""
EXT={'nex':'nex','cpp':'cpp','python':'py'}
def save(path,obj):
    path.write_text(json.dumps(obj,indent=2,ensure_ascii=False)+'\n')
def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
def run(cmd,root,timeout=150):
    return subprocess.run(cmd,cwd=root,capture_output=True,text=True,timeout=timeout)
def launcher(lang,a):
    entry='./visible.'+EXT[lang]
    if lang=='nex': command=f'export SDKROOT={shlex.quote(str(a.sysroot))}\nexec {shlex.quote(str(a.nex))} test {entry} --json'
    elif lang=='python': command=f'exec {shlex.quote(str(a.python))} -E -B {entry}'
    else:
        command=('tmp=$(mktemp -d)\ntrap \'rm -f "$tmp/check"; rmdir "$tmp"\' EXIT\n'
                 +f'{shlex.quote(str(a.cpp))} -std=c++20 -isysroot {shlex.quote(str(a.sysroot))} {entry} -o "$tmp/check"\n'
                 +'"$tmp/check"')
    return '#!/bin/sh\nset -eu\ncd "$(dirname "$0")"\n'+command+'\n'
def setup(root,lang,a):
    inputs=(OLD/'starter' if lang=='nex' else HERE/lang)
    prod=set()
    for p in sorted(inputs.iterdir()):
        if not p.is_file() or p.name in ('checks.nex','README.md','.gitignore'): continue
        shutil.copyfile(p,root/p.name)
        if p.name!='nex.json': prod.add(p.name)
    if lang!='nex':
        for p in (HERE/'web').iterdir():
            shutil.copyfile(p,root/p.name)
    (root/'README.md').write_text((OLD/'starter/README.md').read_text().split('Run ./nex')[0]
        +'Run ./test for the disputed move. The driver exits successfully when its assertion passes. Preserve the public interfaces and the wire contract.\n')
    (root/('visible.'+EXT[lang])).write_text(source(lang,VISIBLE))
    (root/'test').write_text(launcher(lang,a)); (root/'test').chmod(0o755)
    return prod
def grade(lang,submitted,a):
    with tempfile.TemporaryDirectory(prefix='shift-grade-') as tmp:
        clean=Path(tmp)
        producers=setup(clean,lang,a)
        patch=[]
        for target in list(clean.iterdir()):
            f=submitted/target.name
            if not f.is_file() or f.is_symlink() or f.stat().st_size>262144:
                return {'ok':False,'reason':'invalid submitted file','file':target.name},''
            if target.read_bytes()!=f.read_bytes():
                if target.name not in producers: return {'ok':False,'reason':'protected file changed','file':target.name},''
                patch+=difflib.unified_diff(target.read_text().splitlines(True),f.read_text().splitlines(True),
                            fromfile='a/'+target.name,tofile='b/'+target.name)
                shutil.copyfile(f,target)
        verdict={}
        for label,traces in [('visible',VISIBLE),('hidden',HIDDEN)]:
            entry=clean/('visible.'+EXT[lang])
            entry.write_text(source(lang,traces))
            execute=run([str(clean/'test')],clean)
            verdict[label]={'ok':execute.returncode==0,'exit':execute.returncode}
            if execute.returncode:
                verdict[label]['detail']=(execute.stdout+execute.stderr)[-1800:]
        verdict['browser']=browser(lang,clean,a)
        return {'ok':all(v['ok'] for v in verdict.values()),'gates':verdict},''.join(patch)
def browser(lang,clean,a):
    if lang=='nex':
        project=clean/'web-build'
        cmd=run([a.nex,'web','app.nex','--directory',project,'--json'],clean)
        if cmd.returncode: return {'ok':False,'detail':cmd.stdout+cmd.stderr}
        if sha(project/'package-lock.json')!=sha(a.modules.parent/'package-lock.json'): raise RuntimeError('npm lock mismatch')
        (project/'node_modules').symlink_to(a.modules,target_is_directory=True)
        cmd=run(['npm','run','build'],project)
        if cmd.returncode: return {'ok':False,'detail':(cmd.stdout+cmd.stderr)[-1600:]}
        dist=project/'dist'
    else:
        dist=clean/'dist';dist.mkdir()
        for name in ('adapter.js','ui.js','index.html'): shutil.copyfile(clean/name,dist/name)
        if lang=='cpp':
            exports=['initial','move_card','receive','lane_at','edition_at','pending_at']
            cmd=run([a.wasm_cpp,'--target=wasm32','-std=c++20','-O2','-mbulk-memory','-nostdlib',
                     '-fno-exceptions','-fno-rtti','-fuse-ld='+str(a.wasm_ld),'-Wl,--no-entry',
                     *['-Wl,--export='+f for f in exports],clean/'app.cpp','-o',dist/'board.wasm'],clean)
            if cmd.returncode: return {'ok':False,'detail':cmd.stderr[-1800:]}
        else:
            (dist/'pyodide').symlink_to(a.pyodide,target_is_directory=True)
            html=dist/'index.html'
            html.write_text(html.read_text().replace('<!-- runtime -->','<script src="/pyodide/pyodide.js"></script>'))
            for name in ('cards','receipts','board','app'): shutil.copyfile(clean/(name+'.py'),dist/(name+'.py'))
    # The original test's static-file table predates Wasm. Serve standards-compliant
    # media types in every arm; the Playwright actions and assertions remain byte-identical.
    harness=clean/'browser.mjs'
    original=(OLD/'browser.mjs').read_text()
    marker="const mime = {"
    assert original.count(marker)==1
    harness.write_text(original.replace(marker, marker+"'.wasm':'application/wasm','.json':'application/json',"))
    cmd=run(['node',harness,dist,a.modules,a.chrome],clean,90)
    if not cmd.stdout.strip().startswith('{'): raise RuntimeError('Chrome driver: '+(cmd.stderr+cmd.stdout)[-1800:])
    data=json.loads(cmd.stdout)
    return {'ok':cmd.returncode==0,**data}
def files():
    own=[p for p in HERE.rglob('*') if p.is_file() and (p.suffix in ('.py','.hpp','.cpp','.js','.html'))]
    legacy=[OLD/'browser.mjs',OLD/'starter/README.md',OLD/'starter/nex.json',*(OLD/'starter'/f for f in ('cards.nex','receipts.nex','board.nex','app.nex'))]
    return {str(p.relative_to(ROOT)):sha(p) for p in sorted(own+legacy)}
def controls(a):
    expected=json.loads((ROOT/'docs/releases/1.0.0.json').read_text())['targets']['macos-arm64']['compiler_sha256']
    if sha(a.nex)!=expected: raise RuntimeError('Not the released 1.0.0 macOS compiler')
    if sha(OLD/'browser.mjs')!='8a59fc7f6437ed1ff6ef589b2237eb804f7f374e7d21d52fa81759e1b964fc54': raise RuntimeError('Original web checks changed')
    if hashlib.sha512((a.pyodide.parent/'pyodide-0.27.7.tgz').read_bytes()).hexdigest()!='45449526585075f59f80ef615470a25e81be9d5650452e43f45ce0a4b27f55c80604b4802a83cbf244e23a29316c7426d6444849e59405dba51203b6eaaa5244': raise RuntimeError('Pyodide package differs')
    versions={'nex':'1.0.0 / project language 0.30','cpp':run([a.cpp,'--version'],HERE).stdout.splitlines()[0],
              'wasm':run([a.wasm_cpp,'--version'],HERE).stdout.splitlines()[0],'python':run([a.python,'--version'],HERE).stdout.strip(),
              'codex':run(['codex','--version'],HERE).stdout.strip(),'pyodide':'0.27.7'}
    protocol={'order':ORDER,'max_attempts_per_cell':CAP,'timeout':360,'model':MODEL,'policy':POLICY,'prompt':PROMPT,
              'source_sha256':files(),'release_compiler_sha256':expected,'versions':versions,'visible':VISIBLE,'hidden':HIDDEN}
    save(a.out/'protocol.json',protocol)
    for lang in EXT:
        with tempfile.TemporaryDirectory(prefix='shift-control-') as folder:
            root=Path(folder);setup(root,lang,a)
            before,_=grade(lang,root,a)
            name={'nex':'receipts.nex','cpp':'receipts.hpp','python':'receipts.py'}[lang]
            f=root/name
            assert f.read_text().count('reply.edition > card.edition')==1
            f.write_text(f.read_text().replace('reply.edition > card.edition','reply.edition != card.edition'))
            after,_=grade(lang,root,a)
            save(a.out/('control-'+lang+'.json'),{'starter':before,'corrected':after})
            if not after['ok'] or any(v['ok'] for v in before['gates'].values()):
                raise ValueError((lang,before,after))
            rows=before['gates']['browser'].get('results',[])
            if len(rows)!=2 or not all("'Doing' !== 'Queue'" in r.get('detail','') and not r.get('faults') for r in rows):
                raise ValueError((lang,'browser must reproduce the actual stale lane',rows))
            print(lang,'control ok',flush=True)
        protocol.setdefault('controls_sha256',{})[lang]=sha(a.out/('control-'+lang+'.json'))
    save(a.out/'protocol.json',protocol)
def measure(a):
    protocol=json.loads((a.out/'protocol.json').read_text())
    assert protocol['source_sha256']==files() and protocol['release_compiler_sha256']==sha(a.nex)
    assert all(protocol['controls_sha256'][l]==sha(a.out/('control-'+l+'.json')) for l in EXT)
    env={k:os.environ[k] for k in ('HOME','PATH','TMPDIR','LANG','LC_ALL','USER','SHELL','LOGNAME') if k in os.environ}
    env['NO_COLOR']='1'
    for block,order in enumerate(ORDER,1):
        for lang in order:
            for attempt in range(1,CAP+1):
                dest=a.out/f'b{block}-{lang}-{attempt}';dest.mkdir()
                with tempfile.TemporaryDirectory(prefix='shift-repair-') as folder:
                    root=Path(folder);setup(root,lang,a)
                    prompt=PROMPT if attempt==1 else PROMPT+'A previous submission did not pass acceptance. Work from the supplied original sources.\n'
                    (dest/'prompt.txt').write_text(prompt)
                    started=time.monotonic(); timed=False
                    raw=dest/'events.jsonl'
                    with raw.open('xb') as events,(dest/'stderr.log').open('xb') as err:
                        proc=subprocess.Popen(['codex',*POLICY,'-C',str(root),'-'],cwd=root,env=env,stdin=subprocess.PIPE,stdout=events,stderr=err,start_new_session=True)
                        try: proc.communicate(prompt.encode(),timeout=360)
                        except subprocess.TimeoutExpired:
                            timed=True;pilot.stop(proc)
                        except BaseException:
                            pilot.stop(proc);raise
                    row={'block':block,'language':lang,'attempt':attempt,'exit':proc.returncode,'timeout':timed,
                         'agent_seconds':round(time.monotonic()-started,2),'meter':pilot.metering(raw),
                         'events_sha256':sha(raw),'prompt_sha256':sha(dest/'prompt.txt')}
                    save(dest/'result.json',row)
                    grade_result,patch=grade(lang,root,a)
                    (dest/'accepted-or-rejected.patch').write_text(patch)
                    row.update(acceptance=grade_result,patch_sha256=sha(dest/'accepted-or-rejected.patch'),
                               accepted=bool(grade_result['ok'] and proc.returncode==0 and not timed and row['meter']['events'].get('turn.completed')==1))
                    save(dest/'result.json',row)
                    print(block,lang,attempt,row['accepted'],row['meter']['usage'],flush=True)
                    if row['accepted']: break
                    if not row['meter']['events'].get('turn.completed') and not row['meter']['items_completed']:
                        raise RuntimeError('Model did not start; see preserved events')
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('phase',choices=['controls','measure'])
    for key in ('out','nex','cpp','sysroot','wasm-cpp','wasm-ld','python','modules','pyodide','chrome'):
        p.add_argument('--'+key,required=True,type=lambda x:Path(x).absolute())
    a=p.parse_args()
    (controls if a.phase=='controls' else measure)(a)
