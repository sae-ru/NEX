"""Run a built examples/postgres-service executable against a disposable PostgreSQL 15+ DB."""
import os
from pathlib import Path
import selectors
import subprocess
import sys
import time
import uuid

# Avoid shadowing the stdlib numbers module with tests/numbers.py.
if sys.path and Path(sys.path[0]).resolve() == Path(__file__).resolve().parent:
    sys.path.pop(0)
import psycopg

duration = int(os.environ.get('NEX_SERVICE_IDLE_SECONDS', '3'))
name = 'nex_' + uuid.uuid4().hex[:20]
channels = [name + '_a', name + '_b']
dsn = os.environ['NEX_PG_TEST_DSN']
env = dict(os.environ, NEX_POSTGRES_DSN=dsn + ' application_name=' + name)
service = subprocess.Popen([sys.argv[1], '--nex-pg-listen', channels[0], '--nex-pg-listen', channels[1],
                            '--nex-task-timeout-ms', '1500'], env=env, bufsize=0, stdout=subprocess.PIPE, stderr=subprocess.PIPE)

def expect(prefix):
    with selectors.DefaultSelector() as sel:
        sel.register(service.stderr, selectors.EVENT_READ)
        while True:
            assert sel.select(12), prefix
            line = service.stderr.readline().decode().strip()
            if not line.startswith("FATAL:"):
                break
    assert line.startswith(prefix), line
    print(line, flush=True)

def rss():
    return int(subprocess.check_output(['ps', '-o', 'rss=', '-p', str(service.pid)]))

try:
    with psycopg.connect(dsn, autocommit=True) as client:
        def listeners():
            return client.execute('SELECT pid FROM pg_stat_activity WHERE application_name=%s AND query LIKE %s',
                                  (name, 'LISTEN %')).fetchall()
        expect('NEX_PG_READY 2')
        first, = listeners()
        samples = [rss()]
        start = time.monotonic()
        while time.monotonic() - start < duration:
            time.sleep(max(0, min(30, duration - (time.monotonic() - start))))
            assert listeners() == [first] and service.poll() is None
            samples.append(rss())
        print('idle seconds', int(time.monotonic()-start), 'RSS KiB', min(samples), max(samples), flush=True)
        assert max(samples)-min(samples) < 8192
        def send(n):
            client.execute('SELECT pg_notify(%s,%s)', (channels[n], 'hello-'+str(n)))
        send(0)
        time.sleep(2)
        send(1)
        time.sleep(1)
        assert service.poll() is None, service.stderr.read(1600)
        assert listeners() == [first]
        assert client.execute('SELECT pg_terminate_backend(%s)', first).fetchone()[0]
        expect('NEX_PG_DISCONNECTED E_SQL_CONNECT')
        expect('NEX_PG_READY 2')
        assert len(listeners()) == 1 and listeners() != [first]
        send(0)
        time.sleep(1)
        service.terminate()
        out, err = service.communicate(timeout=5)
        assert service.returncode == 0 and not err, (service.returncode, err)
        expected = [item for n in (0, 1, 0) for item in (channels[n], 'hello-'+str(n), str(client.info.backend_pid))]
        assert out.decode().splitlines() == expected, out
        for _ in range(40):
            if not listeners():
                break
            time.sleep(0.05)
        assert not listeners()
        print('notifications, reconnect, cancellation and clean shutdown passed', flush=True)
finally:
    if service.poll() is None:
        service.kill()
        service.wait()
