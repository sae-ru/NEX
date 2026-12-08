"""Exercise a real HTTP/structured task/PostgreSQL incident through the archived graph."""
import argparse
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

from host_fixture import stop_server

SOURCE = '''module incident_service;
import "std/http.nex" as http;
import "std/sql.nex" as sql;
fn budget() -> i64 { return DEADLINE; }
server fn read_card() -> result<i64> !{task,db} {
  let cursor: sql::Cursor = sql::open_cursor(sql::Database::PostgreSQL(),
    "SELECT 42::bigint AS answer FROM pg_sleep(0.5)", [], 3000)?;
  let rows: list<list<sql::Column>> = sql::cursor_next(cursor, 1, budget())?;
  let closed: bool = sql::close_cursor(cursor, 3000)?;
  return sql::integer(rows[0], "answer");
}
server fn handle(req: http::Request) -> http::Response !{task,db,throw} {
  let value: result<i64> = with_tasks(1, server fn(scope: task_scope) -> result<i64> !{task,db,throw} {
    let read: task<result<i64>> = task_spawn(scope, read_card);
    return task_wait(read);
  });
  if !is_ok(value) { return http::json_response(503, encode_json(error_code(value))); }
  return http::json_response(200, encode_json(unwrap(value)));
}
test fn configured_budget() -> unit { assert(budget() > 0); }
'''
TRACE = '4bf92f3577b34da6a3ce929d0e0e4736'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('compiler', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--resources', type=Path, default=Path(__file__).resolve().parents[1])
    options = parser.parse_args()
    root, compiler = options.output.resolve(), options.compiler.resolve(strict=True)
    root.mkdir(parents=True, exist_ok=False)
    (root / 'nex.json').write_text('{"schema":"nex.project/1","language":"0.30","entry":"main.nex"}', encoding='utf8')
    env = dict(os.environ, NEX_POSTGRES_DSN=os.environ['NEX_PG_TEST_DSN'], NEX_INCIDENT_TRACE='1', NEX_HTTP_METRICS='1')

    def call(*args, expected=0):
        proc = subprocess.run(list(map(str, args)), cwd=root, env=env, text=True, capture_output=True, timeout=300)
        assert proc.returncode == expected, (args, proc.returncode, proc.stdout, proc.stderr)
        return json.loads(proc.stdout)

    auth = root / 'auth.json'
    token = call(compiler, 'token', '--user', 'fixture', '--auth', auth, '--json')['token']

    def exercise(budget, status):
        (root / 'main.nex').write_text(SOURCE.replace('DEADLINE', str(budget)), encoding='utf8')
        call(compiler, 'check', '--json')
        built = call(compiler, 'build', '--target', 'server', '--profile', 'release', '--json')
        build_file, manifest = (root / f'{name}-{budget}.json' for name in ('build', 'release'))
        build_file.write_text(json.dumps(built), encoding='utf8')
        call(sys.executable, options.resources / 'tools/nex_incident.py', 'record', '--build-report', build_file,
             '--output', manifest)
        log = root / f'server-{budget}.log'
        with log.open('w', encoding='utf8') as stream:
            app = subprocess.Popen([built['executable'], '--auth', str(auth), '--database', str(root / 'host.sqlite'),
                                    '--port', '0'], cwd=root, env=env, text=True, stdout=subprocess.PIPE, stderr=stream)
            lines = queue.Queue()
            threading.Thread(target=lambda: lines.put(app.stdout.readline()), daemon=True).start()
            try:
                listen = re.fullmatch(r'NEX server http://127\.0\.0\.1:([0-9]+)\n', lines.get(timeout=20))
                assert listen, log.read_text()
                client = http.client.HTTPConnection('127.0.0.1', int(listen[1]), timeout=8)
                try:
                    client.request('GET', '/api/card', headers={'Authorization': f'Bearer {token}',
                                   'traceparent': f'00-{TRACE}-00f067aa0ba902b7-01'})
                    response = client.getresponse()
                    assert response.status == status and response.getheader('X-Trace-Id') == TRACE, response.read()
                    value = json.loads(response.read())
                    client.request('GET', '/metrics', headers={'Authorization': f'Bearer {token}'})
                    response = client.getresponse()
                    assert response.status == 200 and f'status_class="{status // 100}xx"' in response.read().decode()
                finally:
                    client.close()
            finally:
                stop_server(app)
                app.communicate(timeout=20)
        if status == 200:
            assert value == '42', value
        incidents = [json.loads(line) for line in log.read_text().splitlines()
                     if line.startswith('{"schema":"nex.incident/1"')]
        return built, manifest, incidents

    old, old_manifest, incidents = exercise(100, 503)
    assert len(incidents) == 1 and incidents[0]['stage'] == 'sql.cursor.read', incidents
    assert incidents[0]['trace_id'] == TRACE and incidents[0]['task_id'] > 0 and incidents[0]['duration_ms'] > 0, incidents
    incident = root / 'incident.json'
    incident.write_text(json.dumps(incidents[0]), encoding='utf8')
    new, new_manifest, after = exercise(2000, 200)
    assert old['revision'] != new['revision'] and not after
    assignment = call(compiler, 'prompt', '--from-trace', incident, '--manifest', old_manifest, '--json')
    assert assignment['revision'] == old['revision'] and assignment['symbol'] == 'incident_service::read_card', assignment
    assert not assignment['test_argv'] and 'main.nex:' in assignment['prompt']
    assert 'nex.function-brief/1' not in assignment['prompt']
    records = root / 'records'
    (records / 'manifests').mkdir(parents=True)
    shutil.copyfile(incident, records / (TRACE + '.json'))
    shutil.copyfile(old_manifest, records / 'manifests' / (old['build_key'] + '.json'))
    env['NEX_TRACE_STORE'] = str(records)
    by_id = call(compiler, 'prompt', '--from-trace', TRACE, '--json')
    assert by_id == assignment
    rejected = call(compiler, 'prompt', '--from-trace', incident, '--manifest', new_manifest, '--json', expected=1)
    assert rejected['code'] == 'E_INCIDENT' and 'does not match' in rejected['message']
    (root / 'prompt.json').write_text(json.dumps(assignment, indent=2), encoding='utf8')
    print(json.dumps({'ok': True, 'trace_id': TRACE, 'baseline_revision': old['revision'],
                      'candidate_revision': new['revision'], 'symbol': assignment['symbol'], 'sql_timeout_fixed': True}))


if __name__ == '__main__':
    main()
