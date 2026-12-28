"""Native API handler. Set NEX_PG_TEST_DSN to exercise concurrent transactions too."""
from concurrent.futures import ThreadPoolExecutor
import http.client
import json
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile
import time

SDK = Path(sys.argv[1]).resolve()
ROOT = Path(__file__).resolve().parents[1]
PG = os.environ.get("NEX_PG_TEST_DSN")
EXTRA = r'''
  if request.path == "/v1/upload" {
    let types = http::header_values(request, "Content-Type");
    return http::ApiResponse(200, request.body, "application/octet-stream", [http::Header("X-Upload-Type", types[0])]);
  }
  if request.path == "/v1/none" { return answer(204, ""); }
  if request.path == "/v1/bad" {
    return http::ApiResponse(200, request.body, "text/plain", [http::Header("X-Test", "a\r\nb")]);
  }
  if request.path == "/v1/conflict" {
    return http::ApiResponse(200, request.body, "text/plain", [http::Header("CoNtEnt-LENGTH", "123")]);
  }
  if request.path == "/v1/meta" {
    let origin = http::header_values(request, "ORIGIN");
    let host = http::header_values(request, "host");
    assert(len(origin) == 1 && len(host) == 1);
    return http::ApiResponse(201, request.body, "application/octet-stream", [http::Header("Set-Cookie", "a=1"), http::Header("Set-Cookie", "b=2"), http::Header("Location", "/v1/echo")]);
  }
  if request.path == "/v1/part" {
    let ranges = http::header_values(request, "Range");
    if len(ranges) == 1 && ranges[0] == "bytes=1-3" {
      return http::ApiResponse(206, unwrap(bytes([1, 0, 3])), "application/octet-stream", [http::Header("Content-Range", "bytes 1-3/4")]);
    }
    return http::ApiResponse(416, utf8_bytes(""), "application/octet-stream", [http::Header("Content-Range", "bytes */4")]);
  }
'''
SQL = '''
  let tx = unwrap(sql::begin(sql::Database::PostgreSQL(), 1500));
  if auth[0] == "Bearer slow" {
    discard: unwrap(sql::tx_query(tx, "SELECT pg_sleep(1.5)", [], 3000));
  }
  let query = sql::tx_query(tx, "SELECT $1::text AS principal WHERE $2::text = 'session=' || $1::text", [sql::Value::Text(auth[0]), sql::Value::Text(cookies[0])], 1500);
  assert(unwrap(sql::commit(tx, 1000)));
'''


def request(path, body=b'', fields=(), method="GET", chunked=False):
    conn = http.client.HTTPConnection('127.0.0.1', port, timeout=8)
    try:
        conn.putrequest(method, '/v1/' + path)
        for name, value in fields:
            conn.putheader(name, value)
        if chunked:
            conn.putheader("Transfer-Encoding", "chunked")
            conn.endheaders((body[i:i+17] for i in range(0, len(body), 17)), encode_chunked=True)
        else:
            conn.putheader("Content-Length", str(len(body)))
            conn.endheaders(body)
        response = conn.getresponse()
        return response.status, response.headers, response.read()
    finally:
        conn.close()


def form(data):
    return (b'--abc123\r\nContent-Disposition: form-data; name="tag"\r\n\r\nfirst\r\n'
            b'--abc123\r\nContent-Disposition: form-data; name="file"; filename="a.bin"\r\n'
            b'Content-Type: application/octet-stream\r\n\r\n' + data +
            b'\r\n--abc123\r\nContent-Disposition: form-data; name="tag"\r\n\r\nsecond\r\n'
            b'--abc123\r\nContent-Disposition: form-data; name="file"; filename="b.txt"\r\n'
            b'Content-Type: text/plain\r\n\r\nhello\r\n--abc123--\r\n')


LIMIT = len(form(b'')) + 8 * 1024 * 1024


def upload(data, method, chunked=False):
    mime = 'multipart/form-data; boundary="abc123"'
    body = form(data)
    status, headers, received = request('upload', body, [('Content-Type', mime)], method, chunked)
    assert status == 200 and headers['X-Upload-Type'] == mime and received == body, (
        method, status, len(body), len(received))


def check_multipart():
    upload(bytes(range(256)) * 32768, 'PUT')
    upload(b'\0\xff\xfe\x01', 'POST', chunked=True)
    with ThreadPoolExecutor(4) as pool:
        jobs = [pool.submit(upload, bytes([i, 255, 0]) * 20000, 'PUT' if i % 2 else 'POST')
                for i in range(12)]
        for job in jobs:
            job.result()
    valid = 'multipart/form-data; boundary=abc123'
    for mime, body in [('multipart/form-data', form(b'x')),
                       (valid + 'wrong', form(b'x')), (valid, form(b'x')[:-10])]:
        status, _, _ = request('upload', body, [('Content-Type', mime)], 'POST')
        assert status == 400, (mime, status)
    print('HTTP multipart passed, including 8 MiB, chunked and concurrent uploads')


def echo(user, body):
    token = 'Bearer ' + user
    status, headers, received = request('echo', body, [('aUtHoRiZaTiOn', token),
                                                       ('cookie', 'session=' + token)], 'POST')
    assert status == 200 and received == body, (user, status, received[:120])
    assert headers['X-User'] == token and headers.get_all('Cache-Control') == ['private, no-store']



def keep_alive(executable, directory):
    """Admission, per-request isolation, pipelining and idle shutdown (#24)."""
    from contextlib import contextmanager
    auth_file = Path(directory) / 'metrics.json'
    token = json.loads(subprocess.check_output(
        [SDK, 'token', '--user', 'observer', '--auth', auth_file, '--json'],
        cwd=directory, timeout=20))['token']

    @contextmanager
    def server(workers, *options, backlog=64):
        proc = subprocess.Popen(
            [executable, '--port', '0', '--workers', str(workers), '--queue', str(backlog),
             '--api-prefix', '/v1', '--api-auth', 'handler', '--metrics-auth', auth_file,
             *options], cwd=directory, env=dict(os.environ, NEX_HTTP_METRICS='1'),
            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            line = proc.stdout.readline()
            found = re.search(rb'127\.0\.0\.1:(\d+)', line)
            assert found, (line, proc.poll())
            yield int(found[1])
        finally:
            proc.terminate()
            try:
                proc.communicate(timeout=4)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.communicate()
                raise
            if os.name != 'nt':
                assert proc.returncode == 0, proc.returncode

    def connect():
        conn = http.client.HTTPConnection('127.0.0.1', port, timeout=5)
        conn.connect()
        return conn

    def get(conn, path='/v1/public', headers=None, status=200):
        conn.request('GET', path, headers=headers or {})
        response = conn.getresponse()
        data = response.read()
        assert response.status == status, (path, response.status, data[:80])
        if path == '/v1/public':
            assert data == b'ready'
        return data

    def stats():
        c = connect()
        data = get(c, '/metrics', {'Authorization': 'Bearer '+token, 'Connection':'close'})
        return {name.decode(): int(value) for name, value in
                re.findall(rb'^nex_http_(\w+) (\d+)$', data, re.M)}

    def probe():
        c = connect()
        start = time.monotonic()
        get(c, headers={'Connection':'close'})
        return time.monotonic() - start

    for workers in (4, 8):
        with server(workers) as port:
            idle = []
            for _ in range(workers-1):
                c = connect()
                get(c)
                idle.append(c)
            before = probe()
            c = connect()
            get(c)
            idle.append(c)
            after = probe()
            print('idle HTTP/1.1', workers, 'control/full ms', round(before*1000,3),
                  round(after*1000,3), flush=True)
            assert after < 1 and after < before*8 + .5, (workers, before, after)
            m = stats()
            assert m['connections_idle'] >= workers and m['workers_active'] == 1, m
            assert not m['requests_ready'], m
            for c in idle:
                original = c.sock
                get(c)
                assert original is not None and c.sock is original
                c.close()

            # Both requests fit in one stream read. The first has credentials,
            # the second must get its own, unauthenticated request scope.
            with socket.create_connection(('127.0.0.1',port), timeout=4) as sock:
                sock.sendall(b'GET /v1/public HTTP/1.1\r\nHost: localhost\r\n'
                             b'Authorization: Bearer test\r\nCookie: session=Bearer test\r\n\r\n'
                             b'GET /v1/echo HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n')
                data = b''.join(iter(lambda: sock.recv(4096), b''))
                assert re.findall(rb'HTTP/1.1 (\d+)', data) == [b'200', b'401'], data[:480]
            get(connect(), '/metrics', status=401)

    # One worker reading an incomplete header, one ready slot. At least
    # one more connection must be refused before any handler can complete.
    with server(1, '--max-connections','12', backlog=1) as port:
        import select
        peers = [socket.create_connection(('127.0.0.1',port),timeout=3) for _ in range(5)]
        try:
            for peer in peers:
                peer.sendall(b'GET /v1/public HTTP/1.1\r\nHost: localhost\r\n')
            readable, _, _ = select.select(peers, [], [], 2)
            assert readable, 'ready queue grew beyond the configured bound'
            try:
                assert readable[0].recv(1) == b''
            except (ConnectionResetError, ConnectionAbortedError):
                pass
        finally:
            for peer in peers:
                peer.close()
        # Wait for the worker to retire the unfinished requests.
        deadline = time.monotonic() + 3
        while True:
            try:
                m = stats()
                break
            except (ConnectionError, http.client.RemoteDisconnected):
                if time.monotonic() >= deadline:
                    raise
                time.sleep(.02)
        assert m['queue_overflows_total'] and not m['connections_refused_total'], m

    with server(2, '--max-connections','2','--keep-alive-seconds','1') as port:
        idle = [connect(), connect()]
        for c in idle:
            get(c)
        try:
            probe()
        except (ConnectionResetError, ConnectionAbortedError, BrokenPipeError,
                http.client.RemoteDisconnected):
            pass
        else:
            raise AssertionError('exceeded open connection limit')
        for c in idle:
            c.sock.settimeout(3)
            assert not c.sock.recv(1)
            c.close()
        m = stats()
        assert m['connections_refused_total'] >= 1 and m['idle_timeouts_total'] >= 2, m

    for option, value, count in [('--keep-alive-seconds', '0', 1), ('--keep-alive-requests', '2', 2)]:
        with server(1, option, value) as port:
            c = connect()
            for n in range(count):
                get(c)
                assert (c.sock is None) == (n+1 == count)
    with server(1, '--keep-alive-seconds','60') as port:
        c = connect()
        get(c)
    c.close()
    print('HTTP keep-alive poll, limits, metrics, request isolation and stop passed', flush=True)


with tempfile.TemporaryDirectory(prefix='nex-extended-http-') as tmp:
    app = Path(tmp)
    program = (ROOT/'examples/http-api/main.nex').read_text()
    start = program.index('  let query =')
    end = program.index('  if request.path == "/v1/echo"')
    if PG:
        program = program[:start] + SQL + program[program.index('  if !is_ok(query)'):]
    else:
        program = program[:start] + '''
  if cookies[0] != "session=" + auth[0] { return answer(403, "denied"); }
  let user = auth[0];
''' + program[end:]
    (app/'main.nex').write_text(program.replace('  let auth =', EXTRA+'  let auth ='))
    built = subprocess.run([SDK, 'build', 'main.nex', '--target', 'server', '--profile', 'release',
                            '--json'], cwd=tmp, text=True, capture_output=True, timeout=600)
    assert built.returncode == 0, (built.stdout[-1300:], built.stderr[-900:])
    executable = json.loads(built.stdout)['executable']
    keep_alive(executable, tmp)
    locked = subprocess.run([executable, '--port', '0'], cwd=tmp, capture_output=True, timeout=10)
    assert locked.returncode and b'--auth' in locked.stderr, locked.stderr
    env = dict(os.environ)
    if PG:
        env.update(NEX_POSTGRES_DSN=PG, NEX_POSTGRES_POOL_SIZE="4")
    proc = subprocess.Popen([executable, '--port', '0', '--workers', '4', '--queue', '8',
                             '--api-prefix', '/v1', '--api-auth', 'handler', '--api-body-limit', str(LIMIT)],
                            cwd=tmp, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    try:
        line = proc.stdout.readline()
        found = re.search(rb'127\.0\.0\.1:(\d+)', line)
        assert found, (line, proc.poll())
        port = int(found[1])
        assert request('public')[2] == b'ready'
        assert request('public', method='HEAD')[2] == b''
        assert request('echo')[0] == 401
        auth = [('Authorization','Bearer secret'),('Cookie','wrong')]
        assert request('echo', fields=auth)[0] == 403
        assert request('echo', fields=auth+[('authorization','second')])[0] == 401
        status, headers, body = request('meta', b'a\0b', [('Origin','https://example.org')], 'POST')
        assert (status, body) == (201, b'a\0b') and headers.get_all('Set-Cookie') == ['a=1','b=2']
        assert headers['Location'] == '/v1/echo'
        assert request('none')[::2] == (204, b'')
        status, headers, body = request('part', fields=[('range','bytes=1-3')])
        assert (status, body, headers['Content-Range']) == (206, b'\x01\0\x03', 'bytes 1-3/4')
        assert request('part', fields=[('Range','bytes=1-3')], method='HEAD')[::2] == (206,b'')
        status, headers, body = request('part', fields=[('Range','bytes=5-6')])
        assert (status, headers['Content-Range'], body) == (416, 'bytes */4', b'')
        for path in ['bad','conflict']:
            assert request(path)[0] == 500, path
        echo('large', b'\0\xff'*600000)
        check_multipart()
        with socket.create_connection(('127.0.0.1',port),timeout=3) as sock:
            sock.sendall(b'POST /v1/upload HTTP/1.1\r\nHost: localhost\r\n'
                         b'Content-Type: multipart/form-data; boundary=abc123\r\n'
                         b'Content-Length: %d\r\n\r\n' % (LIMIT + 1))
            assert b'413' in sock.recv(250)
        with socket.create_connection(('127.0.0.1',port),timeout=3) as sock:
            sock.sendall(b'POST /v1/echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: 2000000\r\n\r\nx')
        if PG:
            with ThreadPoolExecutor(4) as pool:
                slow = pool.submit(echo, 'slow', b'slow')
                time.sleep(.2)
                fast = [pool.submit(echo, str(i), bytes([0,i])) for i in range(3)]
                for future in fast:
                    future.result()
                assert not slow.done()
                slow.result()
        echo('after', b'ok')
    finally:
        proc.terminate()
        _, errors = proc.communicate(timeout=12)
        assert b'Bearer secret' not in errors
    print('HTTP API passed, concurrent PostgreSQL:', bool(PG))
