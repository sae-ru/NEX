"""Run the release websocket-push example against a disposable PostgreSQL database."""
import base64
import http.client
import os
from pathlib import Path
import re
import select
import socket
import subprocess
import sys
import time
import uuid

if sys.path and Path(sys.path[0]).resolve() == Path(__file__).resolve().parent:
    sys.path.pop(0)
import psycopg

dsn = os.environ["NEX_PG_TEST_DSN"]
schema = "push_" + uuid.uuid4().hex
origin = "https://example.org"


def connect(role, path="/ws/updates/", status=101, slow=False):
    sock = socket.socket()
    if slow:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
    sock.settimeout(10)
    sock.connect(("127.0.0.1", port))
    key = base64.b64encode(os.urandom(16)).decode()
    sock.sendall((f"GET {path} HTTP/1.1\r\nHost: localhost\r\n"
                  "Upgrade: websocket\r\nConnection: Upgrade\r\n"
                  f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n"
                  f"Origin: {origin}\r\nAuthorization: Bearer {role}\r\n\r\n").encode())
    data = b""
    while b"\r\n\r\n" not in data:
        chunk = sock.recv(1)
        assert chunk and len(data) < 8192, data
        data += chunk
    assert int(data.split()[1]) == status, data
    assert b"x-nex-topic" not in data.lower()
    return sock


def post(data, expected=202, role="publisher"):
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
    try:
        conn.request("POST", "/publish", data, {"Authorization": "Bearer " + role,
                                                "X-NEX-Publish": "announcements"})
        response = conn.getresponse()
        assert response.status == expected, (response.status, response.read()[:100])
        assert not response.getheader("X-NEX-Publish")
        if expected == 202:
            assert not response.read()
    finally:
        conn.close()


def receive(sock, text):
    payload = text.encode()
    expected = bytes((129, len(payload))) + payload
    actual = sock.recv(len(expected), socket.MSG_WAITALL)
    assert actual == expected, actual


def silence(*peers):
    assert not select.select(peers, [], [], .35)[0], "unexpected frame or disconnect"


def check(db):
    with connect("reader", "/ws/updates", 404), connect("unknown", status=403):
        pass
    with connect("reader") as reader, connect("observer") as other:
        with db.transaction():
            db.execute("SELECT pg_notify('demo_updates', 'hello')")
            silence(reader, other)
        receive(reader, "hello")
        with db.transaction(force_rollback=True):
            db.execute("SELECT pg_notify('demo_updates', 'rollback')")
        post(b"denied", 403, "observer")
        silence(reader, other)
        post(b"manual")
        receive(reader, "manual")
        post(b"x" * 32769, 413)
        silence(reader, other)
    print("exact path, isolated topics, commit, rollback and independent POST passed", flush=True)

    # No reads while filling this peer's socket. The 96 KiB pending queue
    # must disconnect the slow consumer without stopping the HTTP workers.
    with connect("reader", slow=True) as stalled:
        for _ in range(160):
            post(b"x" * 32768)
        time.sleep(.5)
        stalled.settimeout(8)
        total = 0
        try:
            while chunk := stalled.recv(65536):
                total += len(chunk)
        except ConnectionResetError:
            pass
        assert total < 160 * 32768, total
    # Exceed the 128 live-peer cap over time. A leaked admission would
    # eventually turn one of these upgrades into a 503.
    for _ in range(135):
        with connect("reader") as peer:
            peer.sendall(b"\x88\x80test")
            assert peer.recv(2, socket.MSG_WAITALL)[:1] == b"\x88"
    with connect("reader") as reader:
        post(b"still live")
        receive(reader, "still live")
        proc.terminate()
        assert proc.wait(timeout=10) == 0
        assert reader.recv(2, socket.MSG_WAITALL)[:1] == b"\x88"
    print("slow peer, 135 reconnects, recovery and shutdown passed", flush=True)


with psycopg.connect(dsn, autocommit=True) as db:
    db.execute("CREATE SCHEMA " + schema)
    try:
        db.execute("CREATE TABLE " + schema + ".demo_ws_sessions "
                   "(bearer text PRIMARY KEY, principal text NOT NULL, access_role text NOT NULL)")
        for role in ("reader", "observer", "publisher"):
            db.execute("INSERT INTO " + schema + ".demo_ws_sessions VALUES (%s,%s,%s)",
                       ("Bearer " + role, role, role))
        opts = psycopg.conninfo.make_conninfo(dsn, options="-csearch_path=" + schema, application_name=schema)
        env = dict(os.environ, NEX_POSTGRES_DSN=opts)
        proc = subprocess.Popen([sys.argv[1], "--port", "0", "--workers", "4",
                                 "--api-auth", "handler", "--api-path", "/publish",
                                 "--api-websocket", "/ws/updates/", "--api-origin", origin,
                                 "--api-pg-listen", "demo_updates"], stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, env=env, bufsize=0)
        try:
            line = proc.stdout.readline()
            match = re.search(rb"127\.0\.0\.1:(\d+)", line)
            assert match, (line, proc.stderr.readline())
            port = int(match[1])
            assert select.select([proc.stderr], [], [], 12)[0]
            ready = proc.stderr.readline()
            assert ready.startswith(b"NEX_PG_READY 1"), ready
            check(db)
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=12)
        assert not db.execute("SELECT 1 FROM pg_stat_activity WHERE application_name=%s", (schema,)).fetchall()
    finally:
        db.execute("DROP SCHEMA " + schema + " CASCADE")
