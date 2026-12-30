"""Mandatory installed CPU gate and cross-platform device evidence for SDK 2.6+."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

SOURCE = '''module memcheck_fixture;
fn label(i: i64) -> str { return "item " + str(i); }
fn main() -> unit !{io} {
  var i: i64 = 0;
  while i < 12 { print(label(i)); i = i + 1; }
}
'''


def require(ok, message):
    if not ok:
        raise ValueError('memcheck: '+message)


def sha(file):
    return hashlib.sha256(Path(file).read_bytes()).hexdigest()


def exercise(cli, compiler, root):
    work = root.resolve()/'memcheck'
    work.mkdir()
    (work/'nex.json').write_text(json.dumps(dict(schema='nex.project/1',language='0.30',
                                                entry='main.nex')),encoding='utf-8')
    (work/'main.nex').write_text(SOURCE,encoding='utf-8')
    def call(*args, success=True):
        return cli(*args, cwd=work, expected_success=success, timeout=600)
    spec = call('describe','--field','memcheck')
    require(spec['value']['schema']=='nex.memcheck/1','descriptor missing')
    report_path=work/'profile.json'
    call('profile','main.nex','--events','0','-o',str(report_path))
    report=json.loads(report_path.read_bytes())
    rev=report['revision']
    f=next(x for x in report['functions'] if x['name']=='memcheck_fixture::label')
    require(f['allocations']>0 and f['live_allocations']==f['live_shallow_bytes']==0,
            'missing site counters or allocations not retired')
    # This source is intentionally changed before replaying the old graph.
    (work/'main.nex').write_text(SOURCE.replace('item ','changed '),encoding='utf-8')
    require(call('check','main.nex')['revision']!=rev,'new revision not recorded')
    replay=call('memcheck','main.nex','--revision',rev,'--stress','--iterations','2')
    require(replay['revision']==rev and replay['source_hash']==report['build']['source_hash']
            and replay['compiler_build']==spec['compiler_build'],'revision replay changed program')
    # Negative parser fixture. Native allocation hooks have a separate CTest.
    report_path=work/'retained.json'
    def replay_report():
        report_path.write_text(json.dumps(report),encoding='utf-8')
        return call('memcheck','--report',str(report_path),success=False)
    pool=next(p for p in report['memory'] if p['frees'])
    pool['frees']-=1
    pool['live']=f['live_allocations']=1
    pool['live_shallow_bytes']=f['live_shallow_bytes']=1
    leak=replay_report()
    site,=leak['sites']
    require(leak['status']=='leak' and site['function']==f['name'] and site['line']==f['line']
            and site['node_id']==f['node_id'] and site['content_hash']==f['content_hash']
            and site['revision']==rev,'lost allocation attribution')
    report['revision']='0'*64
    require(replay_report()['status']=='incomplete','revision mismatch accepted')
    output=work/('app.exe' if os.name=='nt' else 'app')
    receipt=call('build','main.nex','--revision',rev,'-o',str(output))
    (work/'build.json').write_text(json.dumps(receipt),encoding='utf-8')
    binary=call('memcheck','--binary',str(output),'--receipt','build.json')
    require(binary['binary_sha256']==sha(output) and binary['build_key']==receipt['build_key'],
            'binary differs from receipt')
    receipt['binary_sha256']='0'*64
    (work/'invalid.json').write_text(json.dumps(receipt),encoding='utf-8')
    require(call('memcheck','--binary',str(output),'--receipt','invalid.json',success=False)
            ['status']=='incomplete','wrong receipt accepted')
    evidence=dict(schema='nex.sdk-memcheck/1',ok=True,compiler_sha256=sha(compiler),
                  compiler_build=spec['compiler_build'],toolchain=spec['toolchain'],
                  revision=rev,source=replay,binary=binary,negative_site=site,
                  rejected_revision=True,rejected_receipt=True)
    validate(evidence, spec['toolchain'])
    return evidence


def validate(evidence, version):
    require(evidence.get('schema')=='nex.sdk-memcheck/1' and evidence.get('ok') is True
            and evidence.get('toolchain')==version,'missing installed evidence')
    src,binary,site=evidence['source'],evidence['binary'],evidence['negative_site']
    require(src['compiler_build']==binary['compiler_build']==evidence['compiler_build'],
            'compiler identities differ')
    for value in (src['source_hash'],evidence['compiler_sha256'], evidence['compiler_build'],evidence['revision'],
                  src['build_key'],binary['build_key'],binary['binary_sha256'],site['content_hash']):
        require(re.fullmatch('[0-9a-f]{64}',value),'bad digest')
    for row,mode in ((src,'source'),(binary,'binary')):
        require(row['schema']=='nex.memcheck/1' and row['ok'] is True
                and row.get('mode')==mode and row.get('toolchain')==version
                and row['status']=='passed' and row['revision']==evidence['revision']
                and row['live']==0 and row['exit_code']==0 and not row['sites']
                and not row.get('incomplete') and not row.get('native',{}).get('blocks'),
                'memory run incomplete or leaked')
    require(src['runs']==2 and src['allocations']>0 and src['live_shallow_bytes']==0
            and binary['exit_counters']=={'handles':0,'objects':0}
            and site['function']=='memcheck_fixture::label' and site['line']==2
            and site['revision']==evidence['revision'] and site['live']==1
            and re.fullmatch('[0-9a-f]{32}',site['node_id'])
            and evidence.get('rejected_revision') is True and evidence.get('rejected_receipt') is True,
            'missing stress or identity checks')


def validate_devices(reports, version, fingerprint):
    backends=set()
    for row in reports:
        require(row.get('schema')=='nex.memcheck/1' and row.get('mode')=='device'
                and row.get('ok') is True and row.get('status')=='passed'
                and row.get('toolchain')==version and row.get('probe_sha256')==fingerprint
                and re.fullmatch('[0-9a-f]{64}',row.get('compiler_build','')),
                'device evidence does not match the SDK probes')
        group=set()
        for d in row['devices']:
            require(d.get('ok') is True and type(d['cycles']) is int and 5<=d['cycles']<=1000
                    and d['cycles']==d['completed_releases'],
                    'incomplete accelerator cycles')
            require(d['backend'] in ('cuda','metal','rknn','zhouyi','opencl-gpu'),'unknown device engine')
            require(d['backend'] not in group,'duplicate accelerator')
            group.add(d['backend'])
            if d['backend']=='zhouyi':
                require(d.get('cpu_fallback') is False,'CPU fallback')
        backends.update(group)
        if 'opencl-gpu' in group:
            backends.update(('opencl-gpu',x) for x in group if x in ('rknn','zhouyi'))
    needed={'metal','cuda','rknn','zhouyi',('opencl-gpu','rknn'),('opencl-gpu','zhouyi')}
    require(needed<=backends,'expected Metal, CUDA, and OpenCL on both RKNN and Zhouyi stands')


def standalone(compiler, root):
    def cli(*args, cwd, expected_success, timeout):
        p=subprocess.run([str(compiler),*args,'--json'],cwd=cwd,capture_output=True,timeout=timeout)
        if (p.returncode==0)!=expected_success:
            raise ValueError('unexpected '+args[0]+' status: '+str(p.stdout[-700:])+str(p.stderr[-400:]))
        return json.loads(p.stdout)
    return exercise(cli, compiler, root)


if __name__=='__main__':
    with tempfile.TemporaryDirectory(prefix='nex-gate-') as name:
        result=standalone(Path(sys.argv[1]).resolve(),Path(name))
        print(json.dumps(result))
