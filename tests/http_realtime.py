"""Exercise parked native HTTP, browser bindings and durable jobs."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager, ExitStack
import base64
import hashlib
import http.client
import json
import os
from pathlib import Path
import re
import shutil
import signal
import socket
import sqlite3
import struct
import subprocess
import time
import unittest
from urllib.parse import urlencode

import support as harness
from host_fixture import stop_server
from http_file_transfers import available_port

STREAM = "/events/live"
POLL = "application/x-nex-poll+json"
SSE = "text/event-stream"
EXAMPLE = harness.REPO / "examples/web-bindings"


class EventApp(harness.ToolchainCase):
    def setUp(self):
        super().setUp()
        self.site = self.root / "example"
        shutil.copytree(EXAMPLE, self.site, ignore=shutil.ignore_patterns(".nex", "dist", "event-server"))
        self.data = self.root / "objects"
        self.data.mkdir()
        self.auth = self.root / "auth.json"
        self.database = self.root / "events.sqlite"
        self.tokens = {name: self.cli("token", "--user", name, "--auth", self.auth)["token"]
                       for name in ("alice", "bob")}
        self.executable = self.cli("build", "server.nex", "--target", "server", "--profile",
                                   "release", cwd=self.site, timeout=240)["executable"]
        self.dist = self.root / "dist"
        if os.environ.get("NEX_TEST_PLAYWRIGHT"):
            self.cli("build", "--target", "web", "--profile", "release", "-o", self.dist,
                     cwd=self.site, timeout=240)

    @contextmanager
    def app(self, port, origin):
        with (self.root / "native.log").open("w+") as log:
            args = [self.executable, "--port", str(port), "--workers", "2", "--auth", str(self.auth),
                    "--database", str(self.database), "--files-root", str(self.data),
                    "--http-files-prefix", "/events", "--http-files-origin", origin,
                    "--http-realtime", "on", "--http-jobs", "on"]
            if self.dist.is_dir():
                args.extend(("--static", str(self.dist)))
            child = subprocess.Popen(args, stdout=log, stderr=log)
            try:
                self.wait(lambda: self.try_health(port), "server startup", seconds=10)
                yield child
            finally:
                if child.poll() is None:
                    stop_server(child)
                    child.wait(timeout=7)
                if child.returncode not in (0, -signal.SIGKILL):
                    log.seek(0)
                    self.fail(log.read())

    @contextmanager
    def front(self, backend, port):
        apache = os.environ.get("NEX_TEST_APACHE")
        if not apache:
            yield
            return
        folder = self.root / "apache"
        folder.mkdir()
        modules = Path(os.environ.get("NEX_TEST_APACHE_MODULES", "/usr/libexec/apache2"))
        names = ("mpm_event", "unixd", "authz_core", "proxy", "proxy_http")
        lines = [f'LoadModule {name}_module "{modules}/mod_{name}.so"' for name in names
                 if (modules / f"mod_{name}.so").is_file()]
        lines += [
            f'ServerRoot "{folder}"', f'Listen 127.0.0.1:{port}',
            f'DefaultRuntimeDir "{folder}"',
            f'ServerName 127.0.0.1:{port}', f'PidFile "{folder}/httpd.pid"',
            f'ErrorLog "{folder}/errors.log"', f'DocumentRoot "{folder}"',
            "ProxyRequests Off", "ProxyTimeout 30",
            "<Location />\nRequire all granted\n</Location>",
            f"ProxyPass {STREAM} http://127.0.0.1:{backend}{STREAM} upgrade=websocket",
            f"ProxyPass / http://127.0.0.1:{backend}/",
        ]
        config = folder / "httpd.conf"
        config.write_text("\n".join(lines) + "\n", encoding="utf-8")
        with (folder / "console.log").open("w+") as log:
            child = subprocess.Popen([apache, "-f", str(config), "-DFOREGROUND"], stdout=log, stderr=log)
            try:
                self.wait(lambda: self.try_health(port), "Apache startup", seconds=10)
                yield
            finally:
                if child.poll() is None:
                    child.terminate()
                    child.wait(timeout=10)

    def wait(self, predicate, label, *, seconds=8):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            result = predicate()
            if result:
                return result
            time.sleep(0.025)
        self.fail(f"Timed out waiting for {label}")

    def headers(self, user, **extra):
        return {"Authorization": "Bearer " + self.tokens[user], **extra}

    def try_health(self, port):
        try:
            return self.fetch(port, "GET", "/health", deadline=0.3)[0] == 200
        except OSError:
            return False

    @contextmanager
    def request(self, port, method, path, *, headers=None, body=None, deadline=8):
        conn = http.client.HTTPConnection("127.0.0.1", port, timeout=deadline)
        try:
            conn.request(method, path, headers=headers or {}, body=body)
            yield conn.getresponse()
        finally:
            conn.close()

    def fetch(self, *args, **kwargs):
        with self.request(*args, **kwargs) as response:
            body = response.read()
            return response.status, response.headers, body

    def form(self, port, path, fields, headers=None):
        return self.fetch(port, "POST", path, headers={
            "Content-Type": "application/x-www-form-urlencoded", **(headers or self.headers("alice"))
        }, body=urlencode(fields))

    def event(self, stream):
        lines = {}
        while True:
            wire = stream.readline()
            self.assertTrue(wire, "Event stream closed before next event")
            line = wire.decode("utf-8").rstrip("\r\n")
            if not line and lines:
                return lines
            if ": " in line and not line.startswith(":"):
                key, value = line.split(": ", 1)
                lines[key] = value

    @contextmanager
    def websocket(self, port, user, *, slow=False):
        conn = socket.socket()
        try:
            if slow:
                conn.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1024)
            conn.settimeout(8)
            conn.connect(("127.0.0.1", port))
            key = base64.b64encode(os.urandom(16)).decode()
            conn.sendall((f"GET {STREAM} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\n"
                          "Connection: Upgrade\r\nUpgrade: websocket\r\n"
                          f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n"
                          f"Authorization: Bearer {self.tokens[user]}\r\n\r\n").encode())
            with conn.makefile("rb") as stream:
                self.assertIn(b" 101 ", stream.readline())
                headers = {}
                while line := stream.readline().strip():
                    name, value = line.decode().split(": ", 1)
                    headers[name.lower()] = value
                accept = hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode())
                self.assertEqual(headers["sec-websocket-accept"], base64.b64encode(accept.digest()).decode())
                yield conn, stream
        finally:
            conn.close()

    def send_ws(self, conn, opcode, data):
        mask = os.urandom(4)
        length = bytes([0x80 | len(data)]) if len(data)<126 else b"\xfe"+struct.pack("!H", len(data))
        conn.sendall(bytes([0x80 | opcode]) + length + mask +
                     bytes(value ^ mask[i % 4] for i, value in enumerate(data)))

    def read_ws(self, stream):
        frame = stream.read(2)
        self.assertEqual(len(frame), 2, "WebSocket closed before expected frame")
        opcode, size = frame
        if size == 126:
            size = int.from_bytes(stream.read(2), "big")
        elif size == 127:
            size = int.from_bytes(stream.read(8), "big")
        return opcode & 15, stream.read(size)

    def parking(self, port):
        with ExitStack() as stack:
            for _ in range(24):
                sock = stack.enter_context(socket.create_connection(("127.0.0.1", port), timeout=4))
                sock.sendall((f"GET {STREAM} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\n"
                              f"Authorization: Bearer {self.tokens['bob']}\r\nAccept: {POLL}\r\n\r\n").encode())
            time.sleep(0.25)
            start = time.monotonic()
            for _ in range(4):
                self.assertTrue(self.try_health(port))
            self.assertLess(time.monotonic() - start, 1.2, "parked peers blocked the HTTP workers")
        time.sleep(0.1)

    def status(self, job):
        try:
            with sqlite3.connect(self.database, timeout=1) as db:
                return db.execute("SELECT state,attempts FROM nex_http_jobs WHERE id=?", (job,)).fetchone()
        except sqlite3.OperationalError:
            return None

    def slow_reader(self, port):
        with self.request(port, "GET", STREAM, headers=self.headers("bob", Accept=SSE)) as events:
            self.assertEqual(events.readline().strip(), b": ready")
            with self.websocket(port, "alice", slow=True) as (conn, source):
                self.assertEqual(self.read_ws(source), (1, b"joined:alice"))
                conn.settimeout(0.3)
                for _ in range(128):
                    try:
                        self.send_ws(conn, 2, bytes(24*1024))
                    except OSError:
                        break
                self.assertTrue(self.try_health(port))
                self.assertEqual(json.loads(self.event(events)["data"])["data"], "left:alice")

    def test_native_and_optional_proxy_browser(self):
        backend = available_port()
        port = available_port() if os.environ.get("NEX_TEST_APACHE") else backend
        origin = f"http://127.0.0.1:{port}"
        with self.app(backend, origin) as first, self.front(backend, port):
            self.parking(backend)
            self.slow_reader(backend)
            self.assertEqual(self.fetch(port, "GET", STREAM, headers={"Accept": SSE})[0], 401)
            with self.request(port, "GET", STREAM, headers=self.headers("bob", Accept=SSE)) as stream:
                self.assertEqual(stream.status, 200)
                self.assertEqual(stream.readline().strip(), b": ready")
                self.assertEqual(stream.readline(), b"\n")
                with self.websocket(port, "alice") as (conn, source):
                    self.assertEqual(self.read_ws(source), (1, b"joined:alice"))
                    for opcode, payload in [(1, "проверка".encode()), (2, b"\x00\xfe\xff")]:
                        self.send_ws(conn, opcode, payload)
                        self.assertEqual(self.read_ws(source), (opcode, payload))
                    self.send_ws(conn, 8, b"\x03\xe8")
                    self.assertEqual(self.read_ws(source), (8, b"\x03\xe8"))
                closed = self.event(stream)
                self.assertEqual(json.loads(closed["data"])["data"], "left:alice")
                with ThreadPoolExecutor(max_workers=1) as executor:
                    poll = executor.submit(self.fetch, port, "GET", STREAM, headers=self.headers("alice", Accept=POLL))
                    time.sleep(0.25)
                    self.assertEqual(self.form(port, "/events/publish", {"text": "first update"})[0], 202)
                    self.assertEqual(json.loads(poll.result(timeout=5)[2])["data"], "alice: first update")
                cursor = self.event(stream)["id"]
                self.assertEqual(self.form(port, "/events/publish", {"text": "replay"})[0], 202)
            with self.request(port, "GET", STREAM,
                              headers=self.headers("bob", Accept=SSE, **{"Last-Event-ID": cursor})) as stream:
                self.assertEqual(json.loads(self.event(stream)["data"])["data"], "alice: replay")
            if playwright := os.environ.get("NEX_TEST_PLAYWRIGHT"):
                self.browser(playwright, origin)
            status, _, body = self.form(port, "/events/jobs", {"key": "restart", "text": "after restart"})
            self.assertEqual(status, 202, body)
            job = json.loads(body)["id"]
            self.wait(lambda: self.status(job) == ("queued", 1), "first failed job attempt")
            first.kill()
            first.wait(timeout=5)
        with self.app(backend, origin) as second:
            self.wait(lambda: self.status(job) == ("done", 2), "durable job after process restart")
            stale = self.fetch(backend, "GET", STREAM,
                               headers=self.headers("bob", Accept=POLL, **{"Last-Event-ID": cursor}))
            self.assertEqual(stale[0], 409)
            result = self.form(backend, "/events/jobs", {"key": "restart", "text": "duplicate"})
            self.assertEqual(json.loads(result[2])["id"], job)
            other = self.fetch(backend, "GET", "/events/jobs", headers=self.headers("bob"))
            self.assertEqual(other[0], 200)
            self.assertNotIn(job, {record["id"] for record in json.loads(other[2])})
            with self.request(backend, "GET", STREAM, headers=self.headers("bob", Accept=SSE)) as stream:
                self.assertEqual(stream.readline().strip(), b": ready")
                second.terminate()
                self.assertEqual(stream.read(), b"\n")
                second.wait(timeout=5)
                self.assertEqual(second.returncode, 0)

    def browser(self, module, origin):
        credentials = json.dumps(self.tokens)
        script = Path(__file__).with_name("http_realtime_browser.cjs")
        subprocess.run(["node", str(script), module, origin, credentials],
                       env=os.environ.copy(), check=True, timeout=60)


if __name__ == "__main__":
    unittest.main()
