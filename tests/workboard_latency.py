"""Measure and repair a reproducible slow read in a disposable PostgreSQL Workboard."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import http.client
import json
import os
from pathlib import Path
import queue
import re
import shutil
import subprocess
import sys
import threading
import time
import uuid

from host_fixture import stop_server


ENTRY = 'server_postgres.nex'
SYMBOL = 'workboard::postgres_server::read_snapshot'
SQL_DELAY = '''  let unnecessary: list<list<sql::Column>> = sql::postgres_query_async(
    "SELECT 1::bigint FROM pg_sleep(1.0)", [], 3000)?;
'''
TEST = '''
server test fn loads_snapshot() -> unit !{task,db} {
  assert(is_ok(read_snapshot("latency-fixture")));
}
'''


def metrics_samples(text, phase):
    return int(re.search(r'nex_request_duration_seconds_count\{phase="' + re.escape(phase) + r'"\} (\d+)', text)[1])


def summarize(samples):
    samples = sorted(samples)
    return {f'p{percentile}_ms': round(samples[(percentile * len(samples) + 99) // 100 - 1], 2)
            for percentile in (50, 95, 99)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('compiler', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    repo = Path(__file__).resolve().parents[1]
    sdk = args.compiler.resolve(strict=True)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    root = output / 'project'
    shutil.copytree(repo / 'examples/workboard', root)
    env = dict(os.environ, NEX_POSTGRES_DSN=os.environ['NEX_WORKBOARD_TEST_DSN'],
               NEX_HTTP_METRICS='1', NEX_INCIDENT_TRACE='1', NEX_HTTP_SLOW_MS='500',
               NEX_POSTGRES_POOL_SIZE='1')
    manifest = root / 'nex.json'
    manifest.write_text(json.dumps(dict(json.loads(manifest.read_text()), entry=ENTRY)), encoding='utf8')

    def run(*command):
        proc = subprocess.run([str(arg) for arg in command], cwd=root, env=env, capture_output=True, text=True, timeout=600)
        assert proc.returncode == 0, (command, proc.stdout, proc.stderr)
        return json.loads(proc.stdout)

    def nex(*command):
        return run(sdk, *command, '--json')

    registry = output / 'registry'
    for name in ('workboard_pg', 'workboard_jobs'):
        shutil.copytree(repo / 'packages' / name, registry / name / '0.1.0')
        nex('dep', 'add', name + '@0.1.0', '--registry', registry)
    nex('run', 'postgres_migrate.nex')
    auth = output / 'auth.json'
    token = nex('token', '--user', 'latency-fixture', '--auth', auth)['token']

    @contextmanager
    def serve(executable, name, pool_size):
        log = output / (name + '.log')
        with log.open('w', encoding='utf8') as errors:
            server = subprocess.Popen([executable, '--auth', auth, '--database', output / 'http.sqlite',
                                       '--port', '0', '--workers', '4'],
                                      cwd=root, env=dict(env, NEX_POSTGRES_POOL_SIZE=str(pool_size)),
                                      stdout=subprocess.PIPE, stderr=errors, text=True)
            ready = queue.Queue()
            threading.Thread(target=lambda: ready.put(server.stdout.readline()), daemon=True).start()
            try:
                port = int(re.fullmatch(r'NEX server http://127\.0\.0\.1:(\d+)\n', ready.get(timeout=30))[1])

                def request(path, trace=None):
                    connection = http.client.HTTPConnection('127.0.0.1', port, timeout=15)
                    try:
                        headers = {'Authorization': 'Bearer ' + token, 'Connection': 'close'}
                        if trace:
                            headers['traceparent'] = f'00-{trace}-00f067aa0ba902b7-01'
                        start = time.monotonic()
                        connection.request('GET', path, headers=headers)
                        response = connection.getresponse()
                        body = response.read().decode()
                        return response.status, body, (time.monotonic() - start) * 1000, response.getheader('X-Trace-Id')
                    finally:
                        connection.close()
                yield request
            finally:
                stop_server(server)
                server.communicate(timeout=30)

    def compile_server(name, deploy=False):
        flags = (ENTRY, '--target', 'server', '--profile', 'release')
        build = nex('build', *flags)
        report = output / (name + '.build.json')
        report.write_text(json.dumps(build), encoding='utf8')
        release = output / (name + '.release.json')
        command = [sys.executable, repo / 'tools/nex_incident.py', 'record', '--build-report', report, '--output', release]
        executable = Path(build['executable'])
        if deploy:
            package = output / 'candidate-installed'
            nex('package', *flags, '--directory', package)
            inventory = package / 'application.json'
            command += ['--application', inventory]
            executable = package / json.loads(inventory.read_text())['entry']
        identity = run(*command)
        return identity, release, executable

    source = root / ENTRY
    normal = source.read_text(encoding='utf8')
    target = '  let saved: result<str> = store::load(user, 2000);'
    assert normal.count(target) == 1
    baseline = normal.replace('import "std/http.nex" as http;','import "std/http.nex" as http;\nimport "std/sql.nex" as sql;')
    baseline = baseline.replace(target, SQL_DELAY + target) + TEST
    source.write_text(baseline, encoding='utf8')
    old, release, executable = compile_server('baseline')
    trace = uuid.uuid4().hex
    store = output / 'traces'
    (store / 'manifests').mkdir(parents=True)
    shutil.copy(release, store / 'manifests' / (old['build_key'] + '.json'))
    env['NEX_TRACE_STORE'] = str(store)
    trace_path = store / (trace + '.json')
    metrics_phases = ('http.queue', 'http.handler', 'sql.queue', 'sql.pool', 'sql.execute')
    with serve(executable, 'baseline', 1) as request, ThreadPoolExecutor(max_workers=2) as executor:
        pending = executor.submit(request, '/api/items', trace)
        until = time.monotonic() + 3
        while time.monotonic() < until:
            status, body, _, _ = request('/metrics/trace/' + trace)
            live = json.loads(body)
            if status == 200 and live['stage'] == 'sql.execute':
                break
            time.sleep(0.01)
        else:
            raise AssertionError('did not observe SQL while request was active')
        assert live['state'] == 'active' and live['application']['revision'] == old['revision']
        trace_path.write_text(json.dumps(live), encoding='utf8')
        contention_status, contention_body, _, _ = executor.submit(request, '/api/items').result()
        assert contention_status == 503, contention_body
        status, body, slow_ms, returned_trace = pending.result()
        assert status == 200 and json.loads(body)["snapshot"]["items"] == [] and returned_trace == trace, body
        assert request('/metrics/trace/' + trace)[0] == 404
        status, before_metrics, _, _ = request('/metrics')
        assert status == 200
        assert all(metrics_samples(before_metrics, phase) == 2 for phase in metrics_phases), before_metrics
        assert 'nex_sql_pool_contentions_total 1\n' in before_metrics, before_metrics

    live_assignment = nex('prompt', '--from-trace', trace)
    assert live_assignment['trace_state'] == 'active' and live_assignment['symbol'] == SYMBOL, live_assignment
    (output / 'live-assignment.json').write_text(json.dumps(live_assignment, indent=2), encoding='utf8')
    events = [json.loads(line) for line in (output / 'baseline.log').read_text().splitlines()
              if line.startswith('{"schema":"nex.incident/1"')]
    slow, = [event for event in events if event['trace_id'] == trace and event.get('state') == 'slow']
    assert slow['stage'] == 'sql.execute' and slow['timings_us']['sql.execute'] >= 900_000, slow
    trace_path.write_text(json.dumps(slow), encoding='utf8')

    # Repair only the function identified by the archived trace.
    assignment = nex('prompt', '--from-trace', trace)
    assert assignment['revision'] == old['revision'] and assignment['symbol'] == SYMBOL, assignment
    assert assignment['test_argv'] and assignment['test_argv'][-2].endswith('::loads_snapshot'), assignment
    assert assignment['binary_sha256'] == old['binary_sha256']
    source.write_text(normal + TEST, encoding='utf8')
    run(sdk, *assignment['test_argv'][1:])
    accepted, _, installed = compile_server('candidate', deploy=True)
    assert accepted['revision'] != old['revision'] and accepted['binary_sha256'] != old['binary_sha256']
    assert nex('prompt', '--from-trace', trace)['revision'] == old['revision']
    with serve(installed, 'candidate', 8) as request, ThreadPoolExecutor(max_workers=6) as executor:
        fast = request('/api/items')
        assert fast[0] == 200 and json.loads(fast[1])["snapshot"]["items"] == [] and fast[2] < slow_ms / 2, fast
        paths = ['/api/items', '/api/jobs', '/health'] * 16
        results = list(executor.map(request, paths))
        assert all(status == 200 for status, _, _, _ in results), results
        status, candidate_metrics, _, _ = request('/metrics')
        assert status == 200 and all(metrics_samples(candidate_metrics, phase) == 33 for phase in metrics_phases)
    (output / 'baseline.prom').write_text(before_metrics)
    (output / 'candidate.prom').write_text(candidate_metrics)
    (output / 'assignment.json').write_text(json.dumps(assignment, indent=2), encoding='utf8')
    receipt = dict(ok=True, trace_id=trace, symbol=SYMBOL, live_stage=live['stage'],
                   slow_stage=slow['stage'], baseline=old, candidate=accepted,
                   original_ms=round(slow_ms, 2), repaired_ms=round(fast[2], 2),
                   timings_us=slow['timings_us'], pool_contentions=1, focused_test=assignment['test_argv'],
                   mixed_requests=len(paths), mixed_latency=summarize([item[2] for item in results]))
    (output / 'verification.json').write_text(json.dumps(receipt, indent=2) + '\n', encoding='utf8')
    print(json.dumps(receipt))


if __name__ == '__main__':
    main()
