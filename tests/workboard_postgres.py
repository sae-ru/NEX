"""Exercise the published Workboard package against an isolated PostgreSQL database."""
import argparse
import http.client
import json
import os
from pathlib import Path
import queue
import re
import shutil
import subprocess
import threading
import time
import uuid

from host_fixture import stop_server


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('compiler', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--previous-server', type=Path, help='Prior compatible Workboard PostgreSQL server binary')
    options = parser.parse_args()
    resources = Path(__file__).resolve().parents[1]
    compiler = options.compiler.resolve(strict=True)
    root = options.output.resolve()
    shutil.copytree(resources / 'examples/workboard', root)
    registry = root / 'registry'
    packages = ('workboard_pg', 'workboard_jobs')
    for package in packages:
        shutil.copytree(resources / 'packages' / package, registry / package / '0.1.0')
    env = dict(os.environ, NEX_POSTGRES_DSN=os.environ['NEX_WORKBOARD_TEST_DSN'])

    def call(*args):
        result = subprocess.run([compiler, *args, '--json'], cwd=root, env=env, capture_output=True, text=True, timeout=300)
        assert result.returncode == 0, (args, result.stdout, result.stderr)
        return json.loads(result.stdout)

    name = uuid.uuid4().hex
    auth = root / 'auth.json'
    users = ('alice-' + name, 'bob-' + name)
    tokens = {user: call('token', '--user', user, '--auth', auth)['token'] for user in users}
    for package in packages:
        call('dep', 'add', package + '@0.1.0', '--registry', registry)
    (root / 'claim_and_stop.nex').write_text('''module claim_and_stop;
import "workboard_jobs/queue.nex" as jobs;
server fn main() -> unit !{task,db,throw} {
  let claim: jobs::Claim = unwrap(jobs::claim(100, 2000));
  match claim {
    jobs::Claim::Empty() => { assert(false); },
    jobs::Claim::Job(lease) => { assert(lease.attempt == 1); }
  }
}
''', encoding='utf-8')
    call('run', 'postgres_migrate.nex')
    call('run', 'postgres_migrate.nex')
    call('lock', 'server_postgres.nex')
    build = call('build', 'server_postgres.nex', '--target', 'server', '--profile', 'release')
    candidate = Path(build['executable'])
    previous = options.previous_server.resolve(strict=True) if options.previous_server else None
    servers = (previous, candidate, previous, candidate) if previous else (candidate, candidate)
    job = None
    for restart, executable in enumerate(servers):
        with (root / f'server-{restart}.log').open('w', encoding='utf-8') as errors:
            process = subprocess.Popen([executable, '--auth', auth, '--database', root / 'http.sqlite',
                                        '--port', '0'], cwd=root, env=env, stdout=subprocess.PIPE, stderr=errors, text=True)
            lines = queue.Queue()
            threading.Thread(target=lambda: lines.put(process.stdout.readline()), daemon=True).start()
            try:
                listen = re.fullmatch(r'NEX server http://127\.0\.0\.1:([0-9]+)\n', lines.get(timeout=20))
                assert listen, 'HTTP server did not start'

                def request(method, user, body, status, path='/api/items'):
                    client = http.client.HTTPConnection('127.0.0.1', int(listen[1]), timeout=15)
                    try:
                        client.request(method, path, body, {'Authorization': 'Bearer ' + tokens[user],
                                       'Content-Type': 'application/json'})
                        response = client.getresponse()
                        value = json.loads(response.read())
                        assert response.status == status, (response.status, value)
                        return value
                    finally:
                        client.close()

                if restart == 0:
                    request('POST', users[0], json.dumps({'text': 'persisted item'}), 201)
                if executable == candidate and job is None:
                    job = request('POST', users[0], None, 202, '/api/jobs')['id']
                    call('run', 'claim_and_stop.nex')
                    time.sleep(0.15)
                    call('run', 'postgres_worker.nex')
                if executable == candidate:
                    jobs = request('GET', users[0], None, 200, '/api/jobs')
                    assert len(jobs) == 1 and jobs[0]['id'] == job
                    assert jobs[0]['attempt'] == '2' and jobs[0]['state'] == 'done', jobs
                    assert json.loads(jobs[0]['output']) == {'total': '1', 'done': '0', 'characters': '14'}
                    assert request('GET', users[1], None, 200, '/api/jobs') == []
                alice = request('GET', users[0], None, 200)
                bob = request('GET', users[1], None, 200)
                assert 'persisted item' in json.dumps(alice) and 'persisted item' not in json.dumps(bob)
            finally:
                stop_server(process)
                process.communicate(timeout=20)
    print(json.dumps({'ok': True, 'packages': packages, 'recovered_worker_lease': True, 'build_key': build['build_key'],
                      'migration_replayed': True, 'restart_persistence': True, 'separate_principals': True,
                      'upgrade_and_rollback': previous is not None}))


if __name__ == '__main__':
    main()
