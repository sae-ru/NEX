"""Native http-operations example. Use an isolated NEX_PG_TEST_DSN and psycopg 3."""
import concurrent.futures
import contextlib
import http.client
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import time
import uuid

if sys.path and Path(sys.path[0]).resolve() == Path(__file__).resolve().parent:
    sys.path.pop(0)
import psycopg

dsn = os.environ["NEX_PG_TEST_DSN"]
name = "op_" + uuid.uuid4().hex
executable = sys.argv[1]


@contextlib.contextmanager
def server(timeout):
    env = dict(os.environ, NEX_POSTGRES_POOL_SIZE="3", NEX_POSTGRES_DSN=psycopg.conninfo.make_conninfo(
        dsn, application_name=name, options="-csearch_path=" + name))
    args = [executable, "--api-auth", "handler", "--workers", "4", "--queue", "2", "--port", "0",
            "--api-path", "/search", "--api-path", "/cancel", "--api-path", "/cancel-group",
            "--timeout-ms", str(timeout)]
    invalid = subprocess.run([*args, "--api-operations", "4"], capture_output=True, env=env, timeout=5)
    assert invalid.returncode and b"one worker" in invalid.stderr
    p = subprocess.Popen([*args, "--api-operations", "3"], env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    try:
        match = re.search(rb"127\.0\.0\.1:(\d+)", p.stdout.readline())
        assert match, p.stderr.readline()
        yield int(match[1])
    finally:
        p.terminate()
        _, err = p.communicate(timeout=12)
        assert p.returncode == 0 and b"private-key" not in err, err[-500:]


def send(owner, key, path="/search"):
    client = http.client.HTTPConnection("127.0.0.1", port, timeout=6)
    try:
        client.request("POST", path, key, {"Authorization": "Bearer demo-" + owner, "X-Owner": "account-a"})
        res = client.getresponse()
        return res.status, res.read().decode()
    finally:
        client.close()


def wait_busy(count):
    until = time.monotonic() + 5
    while time.monotonic() < until:
        row = db.execute("SELECT count(*) FROM pg_stat_activity WHERE application_name=%s "
                         "AND xact_start IS NOT NULL AND query LIKE '%%pg_sleep%%'", (name,)).fetchone()
        if row[0] >= count:
            return
        time.sleep(.01)
    raise AssertionError(("waiting for transactions", count, row))


def check():
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        key = "private-key"
        first = pool.submit(send, "a", key)
        second = pool.submit(send, "b", key)
        wait_busy(2)
        assert send("invalid", key, "/cancel")[0] == 401
        assert send("a", key)[0] == 409
        assert send("a", key, "/cancel") == (200, "1")
        assert send("a", key, "/cancel") == (200, "0")
        assert first.result() == (200, "cancelled")
        assert second.result() == (200, "finished")
        assert db.execute("SELECT owner_id FROM demo_jobs").fetchall() == [("account-b",)]
        print("owner isolation and rollback passed", flush=True)
        # The pending socket queue has two slots. Wait for a worker to take
        # the first request before submitting the other two. All three must
        # still be in their transactions when the group is cancelled.
        group = [pool.submit(send, "a", "0")]
        wait_busy(1)
        group.extend(pool.submit(send, "a", str(i)) for i in (1, 2))
        wait_busy(3)
        assert send("a", "overflow")[0] == 409
        assert send("b", "", "/cancel-group") == (200, "0")
        assert send("a", "", "/cancel-group") == (200, "3")
        assert send("a", "", "/cancel-group") == (200, "0")
        assert all(item.result() == (200, "cancelled") for item in group)
        assert send("a", key) == (200, "finished")
        print("capacity, group and key reuse passed", flush=True)
        # A failed insert raises before finish_operation. A second attempt must
        # reach the database again, rather than colliding with a leaked key.
        for _ in range(2):
            assert send("a", "reject")[0] == 500
        with socket.create_connection(("127.0.0.1", port), timeout=5) as peer:
            peer.sendall(b"POST /search HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer demo-a\r\n"
                         b"Connection: close\r\nContent-Length: 4\r\n\r\ndrop")
            wait_busy(1)
        for _ in range(100):
            result = send("a", "drop")
            if result[0] != 409:
                break
            time.sleep(.02)
        assert result == (200, "finished"), result
        for i in range(3):
            job = pool.submit(send, "a", "race")
            wait_busy(1)
            time.sleep(.76 + .05*i)
            marked = send("a", "race", "/cancel")
            assert (marked, job.result()) in [((200,"1"),(200,"cancelled")), ((200,"0"),(200,"finished"))]
        for _ in range(4):
            assert send("a", "reuse") == (200, "finished")
        n, pids = db.execute("SELECT count(*), count(DISTINCT backend) FROM demo_jobs WHERE job_id='reuse'").fetchone()
        assert n == 4 and pids < 4, (n,pids)
        print("error, disconnect, completion race and pool reuse passed", flush=True)

    # Occupy the four readers and both pending slots with incomplete headers.
    # A request beyond the queue bound is closed at admission, before routing.
    with contextlib.ExitStack() as stack:
        for _ in range(6):
            sock = stack.enter_context(socket.create_connection(("127.0.0.1", port), timeout=3))
            sock.sendall(b"GET /health HTTP/1.1\r\nHost: localhost\r\n")
            time.sleep(.05)
        start = time.monotonic()
        try:
            send("a", "unused", "/cancel")
        except (http.client.RemoteDisconnected, ConnectionResetError, BrokenPipeError):
            pass
        else:
            raise AssertionError("expected bounded queue admission refusal")
        assert time.monotonic() - start < 3
    time.sleep(.25)
    assert send("a", "unused", "/cancel") == (200, "0")
    print("bounded queue refusal and recovery passed", flush=True)


with psycopg.connect(dsn, autocommit=True) as db:
    db.execute("CREATE SCHEMA " + name)
    try:
        db.execute("SET search_path TO " + name)
        db.execute("CREATE TABLE demo_jobs(owner_id text, job_id text CHECK (job_id <> 'reject'), backend integer)")
        with server(5000) as port:
            check()
        with server(250) as port:
            for _ in range(2):
                result = send("a", "timeout")
                assert result[0] in (500, 504) and "TIMEOUT" in result[1], result
        assert not db.execute("SELECT 1 FROM demo_jobs WHERE job_id='timeout'").fetchall()
        print("timeout cleanup passed")
    finally:
        db.execute("DROP SCHEMA " + name + " CASCADE")
