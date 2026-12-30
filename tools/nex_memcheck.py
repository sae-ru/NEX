"""NEX memory checks. Analyze owned allocations separately from process RSS."""
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

SCHEMA = 'nex.memcheck/1'


class CheckError(Exception):
    pass


def require(condition, message):
    if not condition:
        raise CheckError(message)


def count(value):
    require(type(value) is int and 0 <= value < (1 << 64), 'invalid memory counter')
    return value


def digest(value):
    require(isinstance(value, str) and re.fullmatch('[0-9a-f]{64}', value),
            'invalid build identity')
    return value


def unique(pairs):
    obj = dict(pairs)
    require(len(obj) == len(pairs), 'duplicate report field')
    return obj


def read(path):
    require(path.is_file() and not path.is_symlink() and path.stat().st_size <= 256 << 20,
            'expected a regular bounded report')
    value = json.loads(path.read_text(encoding='utf-8'), object_pairs_hook=unique)
    require(isinstance(value, dict), 'expected a JSON object')
    return value


def managed(report, raw=False):
    prefix = 'nex.profile-runtime/' if raw else 'nex.profile/'
    require(report.get('schema') in [prefix + n for n in '123'], 'expected full native profile')
    identity = report['build']
    revision, key = digest(identity['revision']), digest(identity['build_key'])
    if not raw:
        require(report['revision'] == revision and report['build_key'] == key,
                'profile revision or build key differs from runtime')
    pools = report['memory']
    require(isinstance(pools,list) and isinstance(report['functions'],list),
            'invalid memory profile')
    require(len(pools) == 2 and {p['pool'] for p in pools} ==
            {'NEX handles', 'NEX objects (shallow)'}, 'missing managed pools')
    live = size = allocated = 0
    for p in pools:
        allocated += count(p['allocations'])
        require(p['allocations'] == count(p['frees']) + count(p['live']),
                'unbalanced managed counters')
        live += p['live']
        size += count(p['live_shallow_bytes'])
    missing = [k for k in ('dropped_allocations', 'untracked_frees',
                            'dropped_functions', 'dropped_frames') if count(report[k])]
    if report.get('completeness', {}).get('memory', True) is not True:
        missing.append('memory')
    sites = []
    seen = set()
    frames = {(f['name'], f['content_hash']):f for f in report['functions']}
    for f in report['functions']:
        n = count(f.get('live_allocations', 0))
        b = count(f.get('live_shallow_bytes', 0))
        require(n <= count(f['allocations']) and b <= count(f['allocated_shallow_bytes'])
                and (n or not b), 'inconsistent site counters')
        if not n:
            continue
        h = digest(f['content_hash'])
        ident = (f['name'], h, f.get('file'))
        require(ident not in seen, 'duplicate live allocation site')
        seen.add(ident)
        site = dict(function=f['name'], content_hash=h, line=count(f['line']),
                    source=f.get('source_file') or f.get('file'), node_id=f.get('node_id'),
                    revision=digest(f.get('source_revision', revision)),
                    live=n, live_shallow_bytes=b)
        require(site['line'] > 0 and isinstance(site['function'],str) and site['function'],
                'missing source site')
        require(site['node_id'] is None or isinstance(site['node_id'],str)
                and re.fullmatch('[0-9a-f]{32}',site['node_id']), 'invalid graph node')
        if 'example_stack' in f:
            stack=f['example_stack']
            require(isinstance(stack,list) and 1<=len(stack)<=16, 'invalid allocation stack')
            chain=[]
            for frame in stack:
                target=frames[(frame['name'],digest(frame['content_hash']))]
                chain.append(dict(function=target['name'],line=count(target['line']),
                                  revision=digest(target.get('source_revision',revision)),
                                  content_hash=target['content_hash'],node_id=target.get('node_id'),
                                  source=target.get('source_file') or target.get('file')))
            require((chain[-1]['function'],chain[-1]['content_hash'])==(f['name'],h),
                    'allocation stack does not end at reported site')
            site['example_stack']=chain
        sites.append(site)
    unassigned = live - sum(s['live'] for s in sites)
    unknown_bytes = size - sum(s['live_shallow_bytes'] for s in sites)
    require(unassigned >= 0 and unknown_bytes >= 0 and (unassigned or not unknown_bytes),
            'site totals exceed managed pools')
    sites.sort(key=lambda f: (-f['live_shallow_bytes'], f['function']))
    return dict(revision=revision, build_key=key, source_hash=digest(identity['source_hash']) if not raw else identity.get('source_hash'),
                allocations=allocated, live=live,
                live_shallow_bytes=size, sites=sites, unattributed=unassigned,
                unattributed_shallow_bytes=unknown_bytes, incomplete=missing,
                exit_code=report.get('exit_code'), scope='managed_shallow')


def file_sha(path):
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1048576), b''):
            h.update(block)
    return h.hexdigest()


def run(argv, timeout, env=None):
    # No shell, no program output or arguments in the returned diagnostic.
    with tempfile.TemporaryFile() as log:
        proc = subprocess.run(argv, stdin=subprocess.DEVNULL, stdout=log,
                              stderr=log, timeout=timeout, env=env)
        log.seek(max(0, log.tell() - 1048576))
        return proc.returncode, log.read().decode('utf-8', 'replace')


def native_leaks(text):
    match = re.findall(r'(\d+) leaks? for (\d+) total leaked bytes', text)
    require(match, 'macOS leaks could not inspect process')
    return dict(engine='leaks', blocks=int(match[-1][0]), bytes=int(match[-1][1]))


def resident(pid):
    if os.name == 'nt':
        from ctypes import wintypes as w
        class Counters(ctypes.Structure):
            _fields_ = [('cb', w.DWORD), ('faults', w.DWORD), ('peak', ctypes.c_size_t),
                        ('rss', ctypes.c_size_t), ('rest', ctypes.c_size_t * 6)]
        k = ctypes.WinDLL('kernel32', use_last_error=True)
        k.OpenProcess.restype = w.HANDLE
        handle = k.OpenProcess(0x0410, False, pid)
        require(handle, 'cannot open process for memory information')
        try:
            c = Counters()
            c.cb = ctypes.sizeof(c)
            birth, end, kernel, user = [w.FILETIME() for _ in range(4)]
            require(k.GetProcessTimes(w.HANDLE(handle), *map(ctypes.byref, (birth,end,kernel,user)))
                    and k.K32GetProcessMemoryInfo(w.HANDLE(handle), ctypes.byref(c), c.cb)
                    and not (end.dwHighDateTime or end.dwLowDateTime), 'process unavailable')
            return (birth.dwHighDateTime, birth.dwLowDateTime), c.rss
        finally:
            k.CloseHandle(w.HANDLE(handle))
    if sys.platform.startswith('linux'):
        # comm may contain spaces and parentheses. Fields 22 and 24 follow it.
        fields = Path('/proc', str(pid), 'stat').read_bytes().rsplit(b') ', 1)[1].split()
        require(fields[0] != b'Z', 'process exited')
        return fields[19], int(fields[21]) * os.sysconf('SC_PAGE_SIZE')
    rc, text = run(['/bin/ps', '-p', str(pid), '-o', 'lstart=', '-o', 'rss='], 5)
    require(not rc and text.strip(), 'process unavailable')
    birth, rss = text.strip().rsplit(None, 1)
    return birth, int(rss) * 1024


def observe(opt, repeats):
    birth, _ = resident(opt.pid)
    samples = []
    for index in range(repeats):
        if index:
            time.sleep(opt.interval_ms / 1000)
        ident, rss = resident(opt.pid)
        require(ident == birth, 'PID was reused during measurement')
        sample = {'rss_bytes':rss}
        if sys.platform == 'darwin' and index in (0, repeats-1):
            _, text = run(['/usr/bin/leaks','--noContent',str(opt.pid)], opt.timeout)
            sample['native'] = native_leaks(text)
            require(resident(opt.pid)[0] == birth, 'process changed while examining heap')
        samples.append(sample)
    lost = any(s.get('native', {}).get('blocks') for s in samples)
    delta = samples[-1]['rss_bytes'] - samples[0]['rss_bytes']
    return dict(mode='pid', pid=opt.pid, samples=samples, rss_delta_bytes=delta,
                status='leak' if lost else 'observed', scope='live_process',
                growth_suspected=len(samples) >= 3 and all(a['rss_bytes'] < b['rss_bytes']
                  for a,b in zip(samples,samples[1:])))


def executable(opt, tmp, env):
    path = opt.binary.resolve(strict=True)
    require(path.is_file(), 'expected an executable file')
    sha = file_sha(path)
    receipt = read(opt.receipt) if opt.receipt else None
    if receipt is not None:
        require(receipt.get('ok') is True and receipt.get('binary_sha256') == sha,
                'build receipt does not match executable SHA-256')
        digest(receipt['revision'])
        digest(receipt['build_key'])
    raw = tmp / 'runtime.json'
    argv = [str(path)] + opt.args
    env.update(NEX_TRACY='0', NEX_MEMCHECK='1', NEX_PROFILE_EVENTS='0',
               NEX_PROFILE_OUTPUT=str(raw))
    if sys.platform == 'darwin':
        argv = ['/usr/bin/leaks', '--noContent', '--atExit', '--'] + argv
    rc, text = run(argv, opt.timeout, env)
    require(file_sha(path) == sha, 'executable changed during run')
    result = dict(scope='native', live=None, sites=[])
    if raw.exists():
        result = managed(read(raw), raw=True)
    if receipt is not None:
        for field in ('revision','build_key'):
            require(result.get(field, receipt[field]) == receipt[field],
                    'runtime identity differs from receipt')
            result[field] = receipt[field]
    matches = re.findall(r'^NEX_MEMCHECK/1 (\d+) (\d+)\r?$',text,re.M)
    if matches:
        require(len(matches)==1,'ambiguous exit counters')
        handles, objects = map(int, matches[-1])
        result['exit_counters'] = dict(handles=handles, objects=objects)
        if raw.exists():
            require(result['live'] == handles + objects, 'exit counters disagree with profiler')
        else:
            result.update(live=handles + objects, scope='managed_exit')
    if sys.platform == 'darwin':
        result['native'] = native_leaks(text)
    require('native' in result or result['live'] is not None,
            'missing exit counters: use a 2.6 build or compile with --profile profile')
    result.update(binary_sha256=sha, exit_code=rc)
    return result, text


def profile(compiler, opt, tmp, env):
    if opt.report:
        report = read(opt.report)
    else:
        path = tmp / 'profile.json'
        if opt.workload:
            argv = [compiler, 'project', '--kind', 'profile', '--component', opt.component,
                    '--workload', str(opt.workload), '--profile-output', str(path)]
            if opt.configuration:
                argv += ['--configuration', opt.configuration]
        else:
            argv = [compiler,'profile','-o',str(path)]
            for name in ('revision','entry'):
                if getattr(opt, name):
                    argv += ['--'+name, getattr(opt, name)]
        if opt.source:
            require(not opt.source.startswith('-'), 'source must be a path')
            argv.append(opt.source)
        if opt.foreign:
            argv += ['--foreign',opt.foreign]
        argv += ['--json','--events','0','--timeout',str(opt.timeout)]
        if opt.args:
            argv += ['--'] + opt.args
        rc, output = run(argv, max(300, opt.timeout+120), env)
        if not path.exists():
            code = re.findall(r'"code":\s*"(E_[A-Z0-9_]+)"',output)
            raise CheckError('no full native profile: '+(code[-1] if code else 'check nex profile diagnostics'))
        report = read(path)
        require(not rc or not report.get('ok'), 'profile command failed')
    result = managed(report)
    require(type(result['exit_code']) is int and report.get('ok') == (result['exit_code']==0),
            'inconsistent profile exit status')
    return result, report.get('stderr','')


def tensor_snapshot(text, opt):
    rows = re.findall(r'^NEX_TENSOR_MEMORY/1 ((?:\d+ ){6}\d+)\r?$',text,re.M)
    require(rows, 'no tensor telemetry: rebuild the NEX tensor provider with SDK 2.6')
    names = ('live_bytes','device_live_bytes','device_peak_bytes','cached_bytes',
             'gpu_calls','npu_calls','release_errors')
    values = [dict(zip(names,map(int,row.split()))) for row in rows]
    if opt.gpu:
        require(any(x['gpu_calls'] or x['device_peak_bytes'] for x in values),
                'no GPU work recorded')
    if opt.npu:
        require(any(x['npu_calls'] for x in values), 'no NPU work recorded')
    return values


def check(compiler, opt):
    repeats = (opt.iterations or 5) if opt.stress else 1
    if opt.pid:
        return observe(opt, repeats)
    if (opt.gpu or opt.npu) and not (opt.source or opt.binary or opt.report or opt.workload):
        path = Path(__file__).with_name('nex_device_memory.py')
        results = []
        for kind,enabled in [('gpu',opt.gpu),('npu',opt.npu)]:
            if not enabled:
                continue
            with tempfile.TemporaryDirectory(prefix='nex-device-') as folder:
                report = Path(folder)/'device.json'
                args = [sys.executable,'-I','-B',str(path),kind,str(repeats),str(report),
                        str(opt.device_model.resolve()) if opt.device_model else '']
                rc, _ = run(args, opt.timeout)
                require(report.is_file(), kind+' provider failed, exit '+str(rc))
                device = read(report)
                require(rc==0 and device.get('ok') is True, device.get('error','device failure'))
                results.append(device)
        return dict(mode='device', scope='driver_resource_cycles', status='passed', devices=results)
    mode = 'binary' if opt.binary else 'report' if opt.report else 'workload' if opt.workload else 'source'
    result = dict(mode=mode, status='passed', runs=0)
    for _ in range(repeats):
        env = dict(os.environ, NEX_MEMCHECK='1')
        with tempfile.TemporaryDirectory(prefix='nex-memory-') as folder:
            if opt.binary:
                row, text = executable(opt, Path(folder), env)
            else:
                row, text = profile(compiler, opt, Path(folder), env)
        if opt.revision and opt.revision != 'HEAD':
            require(row['revision'] == opt.revision, 'profile does not match requested revision')
        if opt.gpu or opt.npu:
            row['tensor'] = tensor_snapshot(text, opt)
        if result['runs']:
            for field in ('revision','build_key','binary_sha256'):
                require(row.get(field) == result.get(field), 'workload identity changed during stress')
        result.update(row)
        result['runs'] += 1
        if row['live'] or row.get('native',{}).get('blocks') or any(
            t['live_bytes'] or t['device_live_bytes'] or t['release_errors'] for t in row.get('tensor',[])):
            result['status']='leak'
        elif row.get('incomplete') or row['exit_code']:
            result['status']='incomplete'
        if result['status'] != 'passed':
            break
    return result


class Parser(argparse.ArgumentParser):
    def error(self, message):
        raise CheckError(message)


def parse(argv):
    p = Parser(add_help=False, allow_abbrev=False)
    p.add_argument('source', nargs='?')
    for key in ('gpu','npu','stress','json','quiet'):
        p.add_argument('--'+key,action='store_true')
    for key in ('revision','entry','foreign','component','configuration'):
        p.add_argument('--'+key)
    for key in ('binary','receipt','report','output','device-model','workload'):
        p.add_argument('--'+key,type=Path)
    p.add_argument('--iterations',type=int)
    p.add_argument('--pid',type=int)
    p.add_argument('--interval-ms',type=int)
    p.add_argument('--timeout',type=int,default=60)
    end = argv.index('--') if '--' in argv else len(argv)
    o = p.parse_args(argv[:end])
    o.args = argv[end+1:]
    require(1 <= o.timeout <= 3600, 'timeout must be 1..3600 seconds')
    require(o.iterations is None or o.stress and 2 <= o.iterations <= 1000,
            'iterations require --stress and a count of 2..1000')
    require(o.interval_ms is None or o.pid and o.stress and 1 <= o.interval_ms <= 60000,
            'interval requires --pid with --stress and 1..60000 ms')
    o.interval_ms = o.interval_ms or 1000
    require(o.pid is None or 1 <= o.pid <= 2147483647, 'invalid PID')
    require(sum(bool(x) for x in (o.source,o.pid,o.binary,o.report)) <= 1,
            'choose one of FILE, --binary, --pid or --report')
    require(not o.receipt or o.binary, '--receipt requires --binary')
    require(not o.report or not o.stress, 'a saved report cannot be stress tested')
    require(not o.args or o.binary or o.workload, 'program arguments require --binary or --workload')
    require(not o.pid or not (o.gpu or o.npu), 'PID observation does not inspect accelerator heaps')
    require(not o.device_model or o.npu and not (o.binary or o.report or o.source or o.workload),
            '--device-model is for a direct --npu check')
    require(bool(o.workload)==bool(o.component) and (not o.configuration or o.workload),
            'specify --component and --workload together')
    if o.binary or o.pid or o.report or ((o.gpu or o.npu) and not (o.source or o.workload)):
        require(not (o.revision or o.entry or o.foreign or o.workload),'source options require a source check')
    if o.workload:
        require(not (o.revision or o.entry),'workload uses project component identity')
    if o.output:
        require(not o.output.exists() and not o.output.is_symlink(), 'output must be new')
    return o


def describe(result):
    print('memcheck', result['status'], result.get('scope',''), result.get('error',''))
    if 'revision' in result:
        print('revision',result['revision'])
    if 'live' in result:
        print('remaining',result['live'],'managed allocations')
    for f in result.get('sites',[]):
        print(f['function'], str(f['source'])+':'+str(f['line']), f['live'],'live,',
              f['live_shallow_bytes'],'shallow bytes', f.get('node_id') or '')
    if result.get('unattributed'):
        print('unattributed',result['unattributed'])
    for site in result.get('sites',[]):
        if 'example_stack' in site:
            print('  '+' -> '.join(frame['function'] for frame in site['example_stack']))
    if 'native' in result:
        print('native',result['native'])
    if 'samples' in result:
        print('RSS change', result['rss_delta_bytes'], 'bytes. RSS alone cannot establish a leak.')
    for device in result.get('devices',[]):
        print(device['backend'],device['cycles'],'cycles')
    for item in result.get('tensor',[]):
        print('tensor',item)


def probe_hash(folder):
    h = hashlib.sha256()
    for name in ('nex_memcheck.py','nex_device_memory.py','memcheck_cix.cpp','memcheck_rknn.cpp'):
        h.update(hashlib.sha256((folder/name).read_bytes()).digest())
    return h.hexdigest()


def main(compiler, version, build, argv):
    opt = None
    try:
        opt = parse(argv)
        result = check(compiler, opt)
        result.update(schema=SCHEMA, ok=result['status'] in ('passed','observed'),
                      toolchain=version,compiler_build=digest(build))
        if result['mode']=='device':
            result['probe_sha256']=probe_hash(Path(__file__).resolve().parent)
        if opt.output:
            with opt.output.open('x',encoding='utf-8') as out:
                json.dump(result,out,ensure_ascii=False,indent=2)
                out.write('\n')
    except (CheckError, OSError, KeyError, IndexError, ValueError, TypeError, AttributeError,
            RecursionError, OverflowError, subprocess.TimeoutExpired) as exc:
        message = 'memory check timed out' if isinstance(exc,subprocess.TimeoutExpired) else str(exc)
        result = dict(schema=SCHEMA,ok=False,status='incomplete',error=message,code='E_MEMCHECK')
    if (opt.json if opt else '--json' in argv):
        print(json.dumps(result,ensure_ascii=True))
    elif not opt or not opt.quiet or not result['ok']:
        describe(result)
    return 0 if result['ok'] else 1 if result['status']=='leak' else 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]))
