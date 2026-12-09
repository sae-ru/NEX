"""Exercise the native file handler directly and, optionally, through Apache."""
import base64
import contextlib
from concurrent.futures import ThreadPoolExecutor
import hashlib
import http.client
import json
import signal
import sqlite3
import os
from pathlib import Path
import re
import secrets
import socket
import subprocess
import threading
import time
from urllib.parse import quote, urlencode
from http.cookies import SimpleCookie
import unittest

import support as harness
from host_fixture import stop_server


TOKEN_LIMIT = 2 * 1024 * 1024
DEFAULT_LIMIT = 350_485_760
BOUNDARY = "nex-fixture-27"


def available_port():
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        return listener.getsockname()[1]


def multipart(files, fields=()):
    chunks = []
    for name, value in fields:
        chunks.append((f"--{BOUNDARY}\r\nContent-Disposition: form-data; name=\"{name}\""
                       f"\r\n\r\n{value}\r\n").encode())
    for name, payload in files:
        chunks.extend([
            f"--{BOUNDARY}\r\nContent-Disposition: form-data; name=\"files\"; filename=\"{name}\"\r\n"
            "Content-Type: application/octet-stream\r\n\r\n".encode(),
            payload, b"\r\n",
        ])
    chunks.append(f"--{BOUNDARY}--\r\n".encode())
    return b"".join(chunks)


class Transfers(harness.ToolchainCase):
    @contextlib.contextmanager
    def apache(self, backend_port, port, limit=TOKEN_LIMIT):
        apache = os.environ.get("NEX_TEST_APACHE")
        if not apache:
            yield
            return
        folder = self.root / "apache"
        folder.mkdir(exist_ok=True)
        modules = Path(os.environ.get("NEX_TEST_APACHE_MODULES", "/usr/libexec/apache2"))
        names = ("mpm_event", "unixd", "authz_core", "proxy", "proxy_http")
        lines = [f"LoadModule {name}_module \"{modules}/mod_{name}.so\"" for name in names
                 if (modules / f"mod_{name}.so").is_file()]
        lines += [
            f'ServerRoot "{folder}"', f'Listen 127.0.0.1:{port}',
            f'DefaultRuntimeDir "{folder}"',
            f'ServerName 127.0.0.1:{port}', f'PidFile "{folder}/httpd.pid"',
            f'ErrorLog "{folder}/errors.log"', f'DocumentRoot "{folder}"',
            "ProxyRequests Off", "ProxyTimeout 30",
            f"<Location /files>\nLimitRequestBody {limit}\nRequire all granted\n</Location>",
            f"ProxyPass /files http://127.0.0.1:{backend_port}/files nocanon",
        ]
        config = folder / "httpd.conf"
        config.write_text("\n".join(lines) + "\n")
        with (folder / "console.log").open("w+") as console:
            proc = subprocess.Popen([apache, "-f", str(config), "-DFOREGROUND"],
                                    stdout=console, stderr=console)
            try:
                for _ in range(200):
                    if proc.poll() is not None:
                        break
                    try:
                        with socket.create_connection(("127.0.0.1", port), timeout=0.15):
                            break
                    except OSError:
                        time.sleep(0.025)
                else:
                    self.fail("Apache did not bind the fixture port")
                if proc.poll() is not None:
                    console.seek(0)
                    error_log = folder / "errors.log"
                    self.fail(console.read() + (error_log.read_text() if error_log.exists() else ""))
                yield
            finally:
                if proc.poll() is None:
                    proc.terminate()
                    proc.wait(timeout=10)

    @contextlib.contextmanager
    def request(self, port, method, path, *, headers=None, body=None, chunked=False):
        conn = http.client.HTTPConnection("127.0.0.1", port, timeout=15)
        try:
            conn.request(method, path, body=body, headers=headers or {}, encode_chunked=chunked)
            result = conn.getresponse()
            yield result
        finally:
            conn.close()

    @contextlib.contextmanager
    def native(self, executable, root, auth, origin, *, may_crash=False, default_limit=False, sql=None):
        server_log = self.root / "nex.log"
        env_tool = os.environ.get("NEX_TEST_FFMPEG")
        tool = ["--http-files-ffmpeg", env_tool] if env_tool else []
        limit = [] if default_limit else ["--http-files-limit", str(TOKEN_LIMIT)]
        env = None if sql is None else {**os.environ, "NEX_SQLITE_DATABASE": str(sql)}
        with server_log.open("w+") as log:
            app = subprocess.Popen(
                [executable, "--auth", str(auth), "--database", str(self.root / "app.sqlite"),
                 "--files-root", str(root), "--http-files-prefix", "/files",
                 *limit, "--http-files-origin", origin,
                 "--http-files-guest-upload", "/files/upload", "--http-files-manage", "/files/manage",
                 "--http-files-link-digest", str(self.root / "link.sha256"),
                 "--http-files-guest-collection", "/files/shared",
                 "--port", "0", *tool], stdout=log, stderr=log, env=env,
            )
            try:
                for _ in range(200):
                    startup = server_log.read_text(errors="replace")
                    match = re.search(r"NEX server http://127\.0\.0\.1:(\d+)", startup)
                    if match or app.poll() is not None:
                        break
                    time.sleep(0.025)
                self.assertIsNotNone(match, startup)
                yield app, int(match.group(1))
            finally:
                if app.poll() is None:
                    stop_server(app)
                    app.wait(timeout=15)
                self.assertIn(app.returncode, (0, -signal.SIGKILL) if may_crash else (0,),
                              server_log.read_text(errors="replace"))

    def test_async_file_handler_keeps_sql_and_streaming(self):
        entry = harness.REPO / "examples/http-files/nex.json"
        (self.root / "nex.json").write_bytes(entry.read_bytes())
        self.source("""
module asynchronous_file_fixture;
import "std/http_files.nex" as http;
import "std/sql.nex" as sql;
server fn handle(request: http::Request) -> http::Response !{task,db} {
  if request.path == "/files/slow" {
    let pending:result<list<list<sql::Column>>>=sql::sqlite_query_async(
      "WITH RECURSIVE n(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM n WHERE i<100000000) SELECT sum(i) FROM n",
      [],4000);
    return http::respond(200,str(is_ok(pending)),"text/plain");
  }
  let rows:result<list<list<sql::Column>>>=sql::sqlite_query_async(
    "SELECT label FROM downloads WHERE id = ?",[sql::Value::Integer(7)],1000);
  if !is_ok(rows) || len(unwrap(rows))!=1 { return http::respond(500,"SQL","text/plain"); }
  let catalog:result<list<http::PublicObject>>=http::public_objects("");
  if !is_ok(catalog) { return http::respond(500,error_code(catalog),"text/plain"); }
  return http::download_legacy("sample.bin","application/octet-stream");
}
""")
        executable = self.cli("build", "--target", "server", "--profile", "release", timeout=240)["executable"]
        sql = self.root / "downloads.sqlite"
        with sqlite3.connect(str(sql)) as db:
            db.execute("CREATE TABLE downloads (id INTEGER PRIMARY KEY, label TEXT)")
            db.execute("INSERT INTO downloads VALUES (7, 'sample.bin')")
        root = self.root / "objects"
        root.mkdir()
        (root / "sample.bin").write_bytes(b"0123456789")
        auth = self.root / "auth.json"
        self.cli("token", "--user", "alice", "--auth", auth)
        (self.root / "link.sha256").write_text(hashlib.sha256(b"file fixture").hexdigest())
        front_port = available_port() if os.environ.get("NEX_TEST_APACHE") else 0
        origin = f"http://127.0.0.1:{front_port}" if front_port else "http://127.0.0.1"
        with self.native(executable, root, auth, origin, sql=sql) as (_, backend):
            # Exercise physical SQL cancellation directly at the request socket.
            with socket.create_connection(("127.0.0.1", backend), timeout=2) as caller:
                caller.sendall(b"GET /files/slow HTTP/1.1\r\nHost: localhost\r\n\r\n")
                time.sleep(0.075)
                caller.shutdown(socket.SHUT_RDWR)
            log = self.root / "nex.log"
            deadline = time.monotonic() + 2
            while "E_CANCELLED" not in log.read_text() and time.monotonic() < deadline:
                time.sleep(0.025)
            self.assertIn("E_CANCELLED", log.read_text())
            with self.apache(backend, front_port):
                port = front_port or backend
                with self.request(port, "GET", "/files/sample") as response:
                    self.assertEqual((response.status, response.read()), (200, b"0123456789"))
                with self.request(port, "HEAD", "/files/sample") as response:
                    self.assertEqual((response.status, response.getheader("Content-Length"), response.read()), (200, "10", b""))
                with self.request(port, "GET", "/files/sample", headers={"Range": "bytes=2-4"}) as response:
                    self.assertEqual((response.status, response.read()), (206, b"234"))

    def test_native_file_transfer_workflow(self):
        entry = harness.REPO / "examples/http-files/main.nex"
        (self.root / "nex.json").write_bytes(entry.with_name("nex.json").read_bytes())
        self.source(entry.read_text())
        executable = self.cli("build", "--target", "server", "--profile", "release",
                              timeout=240)["executable"]
        root = self.root / "objects"
        root.mkdir()
        auth = self.root / "auth.json"
        token = self.cli("token", "--user", "alice", "--auth", auth)["token"]
        self.link_secret = secrets.token_hex(32)
        (self.root / "link.sha256").write_text(hashlib.sha256(self.link_secret.encode()).hexdigest())
        apache_enabled = bool(os.environ.get("NEX_TEST_APACHE"))
        front_port = available_port() if apache_enabled else 0
        origin = f"http://127.0.0.1:{front_port}" if front_port else "http://127.0.0.1"
        legacy_name = "старое видео + архив.bin"
        legacy = root / legacy_name
        legacy_size = (435 if apache_enabled else 8) * 1024 * 1024
        with legacy.open("wb") as fixture:
            fixture.write(b"old\x00")
            fixture.seek(legacy_size - 4)
            fixture.write(b"tail")
        previous_id = "a" * 32 + "-0"
        previous = self.object_path(root, previous_id)
        previous.parent.mkdir(parents=True, mode=0o700)
        previous.parent.parent.chmod(0o700)
        previous.write_bytes(b"pre-catalog file")
        previous.with_suffix(".name").write_text("previous.bin")
        (previous.parent / ".ready").touch()
        encoded = "/files/dl/" + quote(legacy_name, safe="")
        with self.native(executable, root, auth, origin, may_crash=True) as (app, backend):
            with self.apache(backend, front_port):
                port = front_port or backend
                upload = self.exercise(port, backend, root, origin, token,
                                       encoded, legacy, legacy_size, app.pid)
                self.verify_migrated_object(port, previous_id)
                self.exercise_forms(port, origin, token)
                erased = self.exercise_guest_files(port, origin, upload[0]["id"])
                self.exercise_visibility(port, token, upload[0]["id"])
                self.exercise_collection(port, origin, upload[0]["id"])
                direct = self.exercise_public_media(port, origin, upload[0]["id"])
                videos = {}
                if os.environ.get("NEX_TEST_FFMPEG"):
                    self.exercise_media(port, token)
                    videos = self.exercise_public_video(port, token, root)
                if os.environ.get("NEX_TEST_PLAYWRIGHT") and os.environ.get("NEX_TEST_FFMPEG"):
                    self.exercise_browser_media(port, token)
                with self.request(port, "POST", "/files",
                                  headers={"Authorization": "Bearer " + token,
                                           "Content-Type": f"multipart/form-data; boundary={BOUNDARY}"},
                                  body=multipart([("pending-cleanup.bin", b"cleanup")])) as response:
                    self.assertEqual(response.status, 201)
                    second_deleted = json.load(response)[0]["id"]
                orphan = self.crash_partial(port, root, token, app)
        # Also recreate the disk state left by a crash immediately after
        # committing a catalog deletion and before unlinking the data.
        deleted, kept = (row["id"] for row in upload)
        deleted_ids = (deleted, second_deleted)
        self.assertTrue(all(self.object_path(root, object_id).is_file() for object_id in deleted_ids))
        with sqlite3.connect(self.root / "app.sqlite") as db:
            db.execute("PRAGMA foreign_keys=ON")
            self.assertEqual(db.execute("DELETE FROM nex_http_objects WHERE id IN (?,?)", deleted_ids).rowcount, 2)
        with self.native(executable, root, auth, origin) as (app, backend):
            with self.apache(backend, front_port):
                port = front_port or backend
                self.assertFalse(orphan.exists())
                self.assertTrue(all(not self.object_path(root, object_id).exists() for object_id in deleted_ids))
                self.assertTrue(self.object_path(root, kept).is_file())
                with self.request(port, "GET", "/files/id/" + deleted) as response:
                    self.assertEqual(response.status, 404)
                with self.request(port, "GET", "/files/id/" + kept) as response:
                    self.assertEqual(response.status, 200)
                    self.assertTrue(response.read().startswith(b"xyz"))
                with self.request(port, "GET", encoded, headers={"Range": "bytes=-4"}) as response:
                    self.assertEqual((response.status, response.read()), (206, b"tail"))
                self.verify_migrated_object(port, previous_id)
                with self.request(port, "GET", "/files/public") as response:
                    live = {entry["id"] for entry in json.load(response)}
                    self.assertFalse(live.intersection(erased))
                for url, media_type, data in direct:
                    self.assert_media(port, url, media_type, data)
                for source, derivatives in videos.items():
                    for url, variant, expected, media_type in derivatives:
                        self.assert_media(port, url, media_type, expected)
                        self.assertEqual(variant.read_bytes(), expected)
                    with self.request(port, "DELETE", "/files/id/" + source,
                                      headers={"Authorization": "Bearer " + token}) as response:
                        self.assertEqual(response.status, 204, response.read())
                    for url, variant, _, _ in derivatives:
                        self.assertFalse(variant.exists())
                        with self.request(port, "GET", url) as response:
                            self.assertEqual(response.status, 404)
        print("SQLite crash recovery: staged orphan removed, committed deletion reconciled, "
              "remaining object and legacy URL verified after restart")
        if apache_enabled and os.environ.get("NEX_TEST_FULL_UPLOAD_LIMIT"):
            with self.native(executable, root, auth, origin, default_limit=True) as (_, backend):
                with self.apache(backend, front_port, DEFAULT_LIMIT):
                    self.exercise_default_limit(front_port, token)

    def exercise_default_limit(self, port, token):
        def payload():
            block = bytes(64 * 1024)
            blocks, remainder = divmod(DEFAULT_LIMIT, len(block))
            for _ in range(blocks):
                yield block
            if remainder:
                yield block[:remainder]

        headers = {"Authorization": "Bearer " + token, "Content-Type": "application/octet-stream"}
        with self.request(port, "POST", "/files", headers={**headers, "Content-Length": str(DEFAULT_LIMIT)},
                          body=payload()) as response:
            self.assertEqual(response.status, 201, response.peek(200))
            accepted = json.load(response)[0]
            self.assertEqual(int(accepted["size"]), DEFAULT_LIMIT)
        with self.request(port, "POST", "/files", headers={**headers, "Content-Length": str(DEFAULT_LIMIT + 1),
                                                       "Expect": "100-continue"}) as response:
            self.assertEqual(response.status, 413)
        print(f"Apache and native defaults: {DEFAULT_LIMIT} bytes accepted, one byte over rejected")

    @staticmethod
    def object_path(root, object_id):
        batch, index = object_id.rsplit("-", 1)
        return root / ".nex-http-uploads" / batch / (index + ".data")

    @staticmethod
    def batches(root):
        return sorted(p for p in (root / ".nex-http-uploads").iterdir() if p.is_dir())

    def verify_migrated_object(self, port, object_id):
        with self.request(port, "GET", "/files/id/" + object_id) as response:
            self.assertEqual((response.status, response.read()), (200, b"pre-catalog file"))
        with sqlite3.connect(self.root / "app.sqlite") as db:
            record = db.execute("SELECT name,sha256 FROM nex_http_objects WHERE id=?",
                                (object_id,)).fetchone()
        self.assertEqual(record, ("previous.bin", hashlib.sha256(b"pre-catalog file").hexdigest()))

    def crash_partial(self, port, root, token, app):
        baseline = set(self.batches(root))
        with socket.create_connection(("127.0.0.1", port), timeout=3) as client:
            header = (f"POST /files HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nAuthorization: Bearer {token}\r\n"
                      "Content-Type: application/octet-stream\r\nContent-Length: 1048576\r\n"
                      "Connection: close\r\n\r\n")
            client.sendall(header.encode() + b"x" * (128 * 1024))
            for _ in range(35):
                staged = set(self.batches(root)) - baseline
                if staged and any((path / "0.data").is_file() and
                                  (path / "0.data").stat().st_size for path in staged):
                    orphan, = staged
                    app.kill()
                    app.wait(timeout=10)
                    self.assertEqual(app.returncode, -signal.SIGKILL)
                    return orphan
                time.sleep(0.05)
        self.fail("no partial body reached staging before crash")

    def exercise(self, port, backend, root, origin, token, encoded, legacy, legacy_size, app_pid):
        auth = {"Authorization": "Bearer " + token}
        form = {**auth, "Origin": origin, "Content-Type": f"multipart/form-data; boundary={BOUNDARY}"}
        parts = [("отчёт.bin", b"\x00\xffxhello"), ("second.bin", b"xyz" + b"a" * (128 * 1024))]
        with self.request(port, "GET", "/files/library") as response:
            self.assertEqual(response.status, 200)
            self.assertIn(b"Sign in to upload", response.read())
        with self.request(port, "POST", "/files", headers=form, body=multipart(parts)) as response:
            self.assertEqual(response.status, 201, response.peek(300))
            uploaded = json.load(response)
        self.assertEqual([row["name"] for row in uploaded], [name for name, _ in parts])
        self.assertEqual([row["first_bytes"] for row in uploaded], ["AP94", "eHl6"])
        for row, (_, payload) in zip(uploaded, parts):
            with self.request(port, "GET", "/files/id/" + row["id"]) as response:
                self.assertEqual((response.status, response.read()), (200, payload))
                self.assertIn("filename*=UTF-8''", response.headers["Content-Disposition"])
        raw = {"Content-Type": "application/octet-stream", **auth}
        fill = b"\x00" * TOKEN_LIMIT
        with self.request(port, "POST", "/files", headers=raw, body=fill) as response:
            self.assertEqual(response.status, 201, response.peek(300))
            self.assertEqual(json.load(response)[0]["size"], str(TOKEN_LIMIT))
        exact_parts = [("exact.bin", b"")]
        padding = b"x" * (TOKEN_LIMIT - len(multipart(exact_parts)))
        exact = multipart([("exact.bin", padding)])
        for payload, status in [(exact, 201), (multipart([("exact.bin", padding + b"x")]), 413)]:
            with self.request(port, "POST", "/files", headers=form, body=payload) as response:
                self.assertEqual(response.status, status)
                response.read()
        baseline = self.batches(root)
        with self.request(port, "POST", "/files", headers=raw, body=fill + b"x") as response:
            self.assertEqual(response.status, 413)
            response.read()
        with self.request(backend, "POST", "/files", headers=raw,
                          body=iter([fill, b"x"]), chunked=True) as response:
            self.assertEqual(response.status, 413)
            response.read()
        with self.request(port, "POST", "/files", headers=form,
                          body=multipart([("part.bin", b"x")] * 33)) as response:
            self.assertEqual(response.status, 413)
            response.read()
        with self.request(port, "POST", "/files/rejected", headers=form,
                          body=multipart(parts)) as response:
            self.assertEqual(response.status, 404)
            response.read()
        self.assertEqual(self.batches(root), baseline)
        with socket.create_connection(("127.0.0.1", port), timeout=3) as client:
            header = (f"POST /files HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nAuthorization: Bearer {token}\r\n"
                      "Content-Type: application/octet-stream\r\nContent-Length: 1048576\r\n"
                      "Connection: close\r\n\r\n")
            client.sendall(header.encode() + b"x" * (128 * 1024))
            for _ in range(25):
                if self.batches(root) != baseline:
                    break
                time.sleep(0.05)
            else:
                self.fail("partial request never reached the native staging directory")
        # Check after Apache and the native server have processed the closed connection.
        for _ in range(30):
            time.sleep(0.1)
            if self.batches(root) == baseline:
                break
        self.assertEqual(self.batches(root), baseline)
        with self.request(port, "HEAD", encoded) as response:
            self.assertEqual((response.status, int(response.headers["Content-Length"]),
                              response.read()), (200, legacy_size, b""))
            self.assertIn(quote(legacy.name, safe="._-"), response.headers["Content-Disposition"])
        samples = [self.rss_kib(app_pid)]
        stop = threading.Event()
        def sample():
            while not stop.wait(0.025):
                samples.append(self.rss_kib(app_pid))
        sampler = threading.Thread(target=sample)
        sampler.start()
        try:
            with self.request(port, "GET", encoded) as response:
                self.assertEqual(response.status, 200)
                self.assertEqual(int(response.headers["Content-Length"]), legacy_size)
                self.assertEqual(self.digest_stream(response), self.digest(legacy))
        finally:
            stop.set()
            sampler.join()
        delta = max(samples) - samples[0]
        self.assertLess(delta, 64 * 1024, samples)
        for header, start, end, expected in [
            ("bytes=0-3", 0, 3, b"old\x00"),
            ("bytes=-4", legacy_size - 4, legacy_size - 1, b"tail"),
            (f"bytes={legacy_size - 4}-", legacy_size - 4, legacy_size - 1, b"tail"),
        ]:
            with self.request(port, "GET", encoded, headers={"Range": header}) as response:
                self.assertEqual((response.status, int(response.headers["Content-Length"]),
                                  response.read()), (206, 4, expected))
                self.assertEqual(response.headers["Content-Range"], f"bytes {start}-{end}/{legacy_size}")
        with self.request(port, "GET", encoded, headers={"Range": f"bytes={legacy_size}-"}) as response:
            self.assertEqual(response.status, 416)
            self.assertEqual(response.headers["Content-Range"], f"bytes */{legacy_size}")
        # An open download retains its descriptor when a successful deletion
        # makes new requests fail. Use the raw upload to fill more than a socket buffer.
        ready = [batch for batch in baseline if (batch / "0.data").stat().st_size == TOKEN_LIMIT]
        path = "/files/id/" + ready[0].name + "-0"
        with self.request(port, "GET", path) as ongoing:
            self.assertEqual(ongoing.read(1), b"\x00")
            with self.request(port, "DELETE", path, headers=auth) as deleted:
                self.assertEqual((deleted.status, deleted.read()), (204, b""))
            self.assertEqual(ongoing.read(), fill[1:])
        with self.request(port, "GET", path) as response:
            self.assertEqual(response.status, 404)
        (root / "alias.bin").symlink_to(legacy)
        with self.request(port, "GET", "/files/dl/alias.bin") as response:
            self.assertEqual(response.status, 404)
        with self.request(port, "GET", "/files/catalog", headers=auth) as response:
            self.assertEqual(response.status, 200)
            catalog = {row["id"]: row for row in json.load(response)}
        for row, (name, payload) in zip(uploaded, parts):
            self.assertEqual(catalog[row["id"]], {
                "id": row["id"], "name": name, "size": str(len(payload)),
                "sha256": hashlib.sha256(payload).hexdigest(), "content_type": "application/octet-stream",
            })
        print(f"HTTP file transfers via {'Apache' if port != backend else 'local server'}: "
              f"{TOKEN_LIMIT} byte upload limit, {legacy_size} byte legacy GET/HEAD/Range, "
              f"NEX RSS baseline {samples[0]} KiB and sampled peak {max(samples)} KiB")
        return uploaded

    @staticmethod
    def rss_kib(pid):
        return int(subprocess.check_output(["ps", "-o", "rss=", "-p", str(pid)], text=True))

    def exercise_forms(self, port, origin, token):
        with self.request(port, "GET", "/files/login") as response:
            self.assertEqual(response.status, 401)
            self.assertTrue(response.headers["WWW-Authenticate"].startswith("Basic "))
        basic = "Basic " + base64.b64encode(f"alice:{token}".encode()).decode()
        with self.request(port, "GET", "/files/login", headers={"Authorization": basic}) as response:
            self.assertEqual((response.status, response.headers["Location"]), (303, "/files/library"))
            jar = SimpleCookie()
            for value in response.headers.get_all("Set-Cookie"):
                jar.load(value)
        self.assertTrue(jar["nex_file_session"]["httponly"])
        self.assertEqual(jar["nex_file_session"]["samesite"], "Lax")
        cookie = "; ".join(f"{name}={item.value}" for name, item in jar.items())
        with self.request(port, "GET", "/files/session", headers={"Cookie": cookie}) as response:
            self.assertEqual((response.status, response.read()), (200, b"ready"))
        with self.request(port, "GET", "/files/library", headers={"Cookie": cookie}) as response:
            html = response.read().decode()
            self.assertIn("multiple", html)
            csrf = re.search(r'name="_csrf" value="([0-9a-f]{32})"', html).group(1)
        browser = {"Cookie": cookie, "Origin": origin,
                   "Content-Type": f"multipart/form-data; boundary={BOUNDARY}"}
        parts = [("form-a.bin", b"alpha"), ("form-b.bin", b"beta")]
        with self.request(port, "POST", "/files", headers=browser, body=multipart(parts)) as response:
            self.assertEqual(response.status, 403)
            response.read()
        with self.request(port, "POST", "/files", headers=browser,
                          body=multipart(parts, [("_csrf", csrf)])) as response:
            self.assertEqual((response.status, response.headers["Location"]), (303, "/files/library"))
            response.read()
        with self.request(port, "GET", "/files/catalog", headers={"Cookie": cookie}) as response:
            files = {row["name"]: row["id"] for row in json.load(response)}
        self.assertTrue({"form-a.bin", "form-b.bin"} <= files.keys())
        unwanted = files["form-a.bin"]
        form = {**browser, "Content-Type": "application/x-www-form-urlencoded"}
        with self.request(port, "POST", "/files/remove", headers=form,
                          body=urlencode({"id": unwanted, "_csrf": "wrong"})) as response:
            self.assertEqual(response.status, 403)
            response.read()
        with self.request(port, "POST", "/files/remove", headers=form,
                          body=urlencode({"id": unwanted, "_csrf": csrf})) as response:
            self.assertEqual((response.status, response.headers["Location"]), (303, "/files/library"))
            response.read()
        with self.request(port, "GET", "/files/id/" + unwanted) as response:
            self.assertEqual(response.status, 404)
        print("Browser forms: Basic login, two cookies, CSRF, two-file multipart and POST deletion")

    def exercise_media(self, port, token):
        ffmpeg = Path(os.environ["NEX_TEST_FFMPEG"])
        ffprobe = Path(os.environ.get("NEX_TEST_FFPROBE", ffmpeg.with_name("ffprobe")))
        auth = {"Authorization": "Bearer " + token}
        formats = [("sample.mkv", "matroska"), ("sample.avi", "avi")]
        ids = {}
        for name, package in formats:
            source = self.root / name
            inputs = ["-f", "lavfi", "-i", "testsrc2=size=160x90:rate=12"]
            if package == "matroska":
                inputs += ["-f", "lavfi", "-i", "sine=frequency=440:sample_rate=44100", "-c:a", "aac"]
            subprocess.run([ffmpeg, "-loglevel", "error", *inputs, "-t", "1", "-c:v", "mpeg4",
                            "-f", package, str(source)], check=True, timeout=20)
            with self.request(port, "POST", "/files",
                              headers={**auth, "Content-Type": f"multipart/form-data; boundary={BOUNDARY}"},
                              body=multipart([(name, source.read_bytes())])) as response:
                self.assertEqual(response.status, 201, response.peek(200))
                ids[name] = json.load(response)[0]["id"]
        jobs = []
        for action, name in [("thumbnail", "sample.mkv"), ("transcode", "sample.mkv"),
                             ("transcode", "sample.avi")]:
            with self.request(port, "POST", "/files/" + action,
                              headers={**auth, "Content-Type": "application/x-www-form-urlencoded"},
                              body=urlencode({"id": ids[name]})) as response:
                self.assertEqual(response.status, 202, response.peek(200))
                jobs.append((action, name, json.load(response)["id"]))
        outputs = []
        for action, name, job in jobs:
            for _ in range(100):
                with self.request(port, "GET", "/files/job/" + job, headers=auth) as response:
                    self.assertEqual(response.status, 200)
                    report = json.load(response)
                if report["state"] in ("complete", "failed"):
                    break
                time.sleep(0.1)
            self.assertEqual(report["state"], "complete", report)
            path = "/files/id/" + report["output"]
            with self.request(port, "GET", path) as response:
                self.assertEqual(response.status, 200)
                data = response.read()
            if action == "thumbnail":
                self.assertTrue(data.startswith(b"\xff\xd8\xff") and data.endswith(b"\xff\xd9"))
            else:
                converted = self.root / (name + ".mp4")
                converted.write_bytes(data)
                probe = json.loads(subprocess.check_output(
                    [ffprobe, "-v", "error", "-show_entries", "stream=width,height,codec_name",
                     "-of", "json", str(converted)], timeout=15))
                self.assertEqual(probe["streams"][0], {"codec_name": "mpeg4", "width": 160, "height": 90})
                if name == "sample.mkv":
                    self.assertEqual(probe["streams"][1], {"codec_name": "aac"})
                with self.request(port, "GET", path, headers={"Range": "bytes=4-7"}) as response:
                    self.assertEqual((response.status, response.read()), (206, b"ftyp"))
            outputs.append(report["output"])
        with self.request(port, "GET", "/files/catalog", headers=auth) as response:
            recorded = {item["id"]: item["content_type"] for item in json.load(response)}
        self.assertEqual([recorded[id] for id in outputs], ["image/jpeg", "video/mp4", "video/mp4"])
        print("FFmpeg: JPEG thumbnail from MKV, valid MP4 from MKV and AVI, range delivery checked")

    def browser_tool(self, port, operation, data):
        fixture = Path(__file__).with_name("http_file_browser.cjs")
        subprocess.run(["node", str(fixture), os.environ["NEX_TEST_PLAYWRIGHT"],
                        f"http://127.0.0.1:{port}", operation],
                       input=json.dumps(data), encoding="utf-8", check=True, timeout=75)

    def exercise_visibility(self, port, token, object_id):
        path = "/files/public-id/" + object_id
        for visible in (True, False):
            with self.request(port, "POST", "/files/visibility",
                              headers={"Authorization": "Bearer " + token,
                                       "Content-Type": "application/x-www-form-urlencoded"},
                              body=urlencode({"id": object_id, "visible": str(visible).lower()})) as response:
                self.assertEqual(response.status, 204, response.read())
            with self.request(port, "GET", path) as response:
                self.assertEqual(response.status, 200 if visible else 404)

    def exercise_guest_files(self, port, origin, private_id):
        with self.request(port, "GET", "/files/public") as response:
            self.assertEqual((response.status, json.load(response)), (200, []))
        with self.request(port, "GET", "/files/public-id/" + private_id) as response:
            self.assertEqual(response.status, 404)

        def session_form(path, cookie=None):
            with self.request(port, "GET", path, headers={"Cookie": cookie} if cookie else {}) as response:
                html = response.read().decode()
                self.assertEqual(response.status, 200)
                found = re.search(r'name="_csrf" value="([a-f0-9]+)"', html)
                self.assertIsNotNone(found, html)
                parsed = SimpleCookie()
                if not cookie:
                    parsed.load(response.headers["Set-Cookie"])
                    cookie = next(f"{name}={item.value}" for name, item in parsed.items())
                return cookie, found.group(1), html

        guest, csrf, _ = session_form("/files/upload")
        multipart_headers = {"Cookie": guest, "Origin": origin,
                             "Content-Type": f"multipart/form-data; boundary={BOUNDARY}"}
        fixtures = [(f"shared-{i:02}.bin", bytes([i])) for i in range(32)]
        with self.request(port, "POST", "/files/upload", headers=multipart_headers,
                          body=multipart(fixtures, [("_csrf", csrf), ("comment", "public")])) as response:
            self.assertEqual(response.status, 303, response.read())
        with self.request(port, "POST", "/files/upload", headers=multipart_headers,
                          body=multipart(fixtures + [("too-many.bin", b"x")], [("_csrf", csrf)])) as response:
            self.assertEqual(response.status, 413)
        with self.request(port, "GET", "/files/public") as response:
            listed = json.load(response)
        self.assertEqual(len(listed), 32)
        self.assertTrue(all(set(row) == {"id", "name", "size", "content_type"} and row["size"] == 1
                            for row in listed))
        ids = [row["id"] for row in listed]
        with self.request(port, "GET", "/files/public?after=" + ids[-3]) as response:
            self.assertEqual([row["id"] for row in json.load(response)], ids[-2:])
        with self.request(port, "GET", "/files/public-id/" + ids[0], headers={"Range": "bytes=0-0"}) as response:
            self.assertEqual((response.status, len(response.read())), (206, 1))
        with self.request(port, "GET", "/files/manage", headers={"Cookie": guest}) as response:
            self.assertIn(b"Open the full file management link", response.read())
        with self.request(port, "POST", "/files/manage", headers={"Cookie": guest, "Origin": origin,
                                                             "Content-Type": "application/x-www-form-urlencoded"},
                          body=urlencode({"id": ids[0], "_csrf": csrf})) as response:
            self.assertEqual(response.status, 401)

        with self.request(port, "POST", "/files/manage", headers={"Origin": origin,
                                                             "X-NEX-File-Link": self.link_secret}, body=b"") as response:
            self.assertEqual(response.status, 204)
            parsed = SimpleCookie()
            parsed.load(response.headers["Set-Cookie"])
            self.assertEqual(parsed["nex_file_manage"]["path"], "/files/manage")
            manager = "nex_file_manage=" + parsed["nex_file_manage"].value
        _, management_csrf, html = session_form("/files/manage", manager)
        self.assertIn("Remove listed files", html)
        confirmed = re.findall(r'name="id" value="([^"]+)"', html)
        self.assertCountEqual(confirmed, ids)

        # Submit the old snapshot after another upload has become visible.
        with self.request(port, "POST", "/files/upload", headers=multipart_headers,
                          body=multipart([("late.bin", b"late")], [("_csrf", csrf)])) as response:
            self.assertEqual(response.status, 303)
        management_headers = {"Cookie": manager, "Origin": origin,
                              "Content-Type": "application/x-www-form-urlencoded"}
        fields = [("_csrf", management_csrf)] + [("id", object_id) for object_id in confirmed]
        with self.request(port, "POST", "/files/manage", headers=management_headers,
                          body=urlencode(fields + [("id", private_id)])) as response:
            self.assertEqual(response.status, 404)
        with self.request(port, "GET", "/files/public") as response:
            self.assertEqual(len(json.load(response)), 33)
        with self.request(port, "POST", "/files/manage", headers=management_headers,
                          body=urlencode(fields)) as response:
            self.assertEqual((response.status, response.headers["Location"]), (303, "/files/manage"), response.read())
        with self.request(port, "GET", "/files/public") as response:
            self.assertEqual([row["name"] for row in json.load(response)], ["late.bin"])
        if os.environ.get("NEX_TEST_PLAYWRIGHT"):
            self.browser_tool(port, "forms", self.link_secret)
        print("Guest files: 32 files plus fields, public projection, secret-link scope, "
              "atomic rejection and snapshot deletion")
        return ids

    def collection_session(self, port):
        with self.request(port, "GET", "/files/shared") as response:
            self.assertEqual(response.status, 200)
            parsed = SimpleCookie(response.headers["Set-Cookie"])
            session = parsed["nex_file_collection"]
            self.assertEqual(session["path"], "/files/shared")
            html = response.read().decode()
            csrf = re.search(r'name="_csrf" value="([a-f0-9]+)"', html)
            self.assertIsNotNone(csrf, html)
            return f"nex_file_collection={session.value}", csrf.group(1), html

    def upload_collection(self, port, origin, cookie, csrf, files):
        with self.request(port, "POST", "/files/shared",
                          headers={"Cookie": cookie, "Origin": origin,
                                   "Content-Type": f"multipart/form-data; boundary={BOUNDARY}"},
                          body=multipart(files, [("_csrf", csrf)])) as response:
            self.assertEqual((response.status, response.headers["Location"]), (303, "/files/shared"),
                             response.read())

    def public_entries(self, port, after=""):
        with self.request(port, "GET", "/files/public-entries?after=" + after) as response:
            self.assertEqual(response.status, 200, response.peek(100))
            return json.load(response)

    def exercise_collection(self, port, origin, private_id):
        for method, expected in [("GET", b"\x00\x80\xff"), ("HEAD", b"")]:
            with self.request(port, method, "/files/icon") as response:
                self.assertEqual((response.status, response.headers["Content-Type"],
                                  response.headers["Content-Length"], response.read()),
                                 (200, "application/vnd.nex.example", "3", expected))

        cookie, csrf, _ = self.collection_session(port)
        name = "фото & архив + 1.bin"
        self.upload_collection(port, origin, cookie, csrf, [(name, b"first"), (name, b"second")])
        entries = self.public_entries(port)
        self.assertTrue(all(set(row) == {"id", "name", "size", "content_type"} for row in entries))
        same_name = [row for row in entries if row["name"] == name]
        self.assertEqual(len(same_name), 2)
        first, last = same_name
        index = entries.index(first)
        self.assertEqual(self.public_entries(port, first["id"]), entries[index + 1:])
        with self.request(port, "GET", "/files/collection") as response:
            self.assertEqual(response.status, 200)
            self.assertIn(name.replace("&", "&amp;").encode(), response.read())
        with self.request(port, "GET", "/files/details/" + first["id"]) as response:
            self.assertEqual((response.status, json.load(response)), (200, first))
        for path in ("/files/details/" + private_id, "/files/by-name/" + quote(name.upper(), safe="")):
            with self.request(port, "GET", path) as response:
                self.assertEqual(response.status, 404)
        with self.request(port, "GET", "/files/by-name/" + quote(name, safe="")) as response:
            self.assertEqual((response.status, response.read()), (200, b"first"))

        other, other_csrf, html = self.collection_session(port)
        self.assertNotEqual(other, cookie)
        snapshot = re.findall(r'name="id" value="([^"]+)"', html)
        self.assertIn(first["id"], snapshot)
        self.assertIn(last["id"], snapshot)
        self.assertNotIn(private_id, snapshot)
        self.upload_collection(port, origin, cookie, csrf, [("after-confirmation.bin", b"keep")])

        fields = [("_csrf", other_csrf)] + [("id", item) for item in snapshot]
        headers = {"Cookie": other, "Origin": origin,
                   "Content-Type": "application/x-www-form-urlencoded"}
        for overrides, params, expected in [
            ({"Origin": "https://unrelated.example"}, fields, 403),
            ({}, [("_csrf", csrf), ("id", first["id"])], 403),
            ({}, fields + [("id", private_id)], 404),
        ]:
            with self.request(port, "POST", "/files/shared", headers={**headers, **overrides},
                              body=urlencode(params)) as response:
                self.assertEqual(response.status, expected)
        self.assertIn(first, self.public_entries(port))
        with self.request(port, "POST", "/files/shared", headers=headers,
                          body=urlencode(fields)) as response:
            self.assertEqual(response.status, 303, response.read())
        self.assertEqual([row["name"] for row in self.public_entries(port)], ["after-confirmation.bin"])
        print("Typed public listing and lookup, binary GET/HEAD, shared guest upload and snapshot deletion")

    def assert_media(self, port, url, media_type, data):
        with self.request(port, "HEAD", url) as response:
            self.assertEqual((response.status, response.headers["Content-Type"],
                              response.headers["Content-Length"], response.read()),
                             (200, media_type, str(len(data)), b""))
        with self.request(port, "GET", url, headers={"Range": "bytes=4-7"}) as response:
            self.assertEqual((response.status, response.headers["Content-Type"], response.read()),
                             (206, media_type, data[4:8]))
        with self.request(port, "GET", url) as response:
            self.assertEqual((response.status, response.headers["Content-Type"], response.read()),
                             (200, media_type, data))

    def exercise_public_media(self, port, origin, private_id):
        jpeg = base64.b64decode(
            "/9j/4AAQSkZJRgABAgAAAQABAAD//gAQTGF2YzYzLjI0LjEwMAD/2wBDAAgEBAQEBAUFBQUFBQYG"
            "BgYGBgYGBgYGBgYHBwcICAgHBwcGBgcHCAgICAkJCQgICAgJCQoKCgwMCwsODg4RERT/xABdAAEB"
            "AQAAAAAAAAAAAAAAAAACAQYBAQAAAAAAAAAAAAAAAAAAAAUQAAECAgsBAQAAAAAAAAAAAAMCAAQB"
            "FBMyJDPRcrKTYUNUUREBAAAAAAAAAAAAAAAAAAAAAP/AABEIAAIAAgMBIgACEQADEQD/2gAMAwEA"
            "AhEDEQA/AMuCEhKkd3DYT5o/JdN0OE+cHGjJ0GALQjbJtmH3/9k="
        )
        # Valid one-pixel GIF and two MPEG-1 Layer III silent frames.
        gif = base64.b64decode("R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7")
        frame = b"\xff\xfb\x90\x00" + bytes(413)
        id3 = b"ID3\x04\x00\x00\x00\x00\x28\x00" + bytes(5120)
        fixtures = [("photo.bin", jpeg), ("animation.bin", gif), ("audio.bin", id3 + frame * 2),
                    ("old.mp3", frame * 2), ("renamed.mp4", b"plain text")]
        cookie, csrf, _ = self.collection_session(port)
        self.upload_collection(port, origin, cookie, csrf, fixtures)
        ids = {row["name"]: row["id"] for row in self.public_entries(port)}
        direct = [
            ("/files/thumbnail/" + ids["photo.bin"], "image/jpeg", jpeg),
            ("/files/thumbnail/" + ids["animation.bin"], "image/gif", gif),
            ("/files/play-public/" + ids["audio.bin"], "audio/mpeg", id3 + frame * 2),
            ("/files/play-public/" + ids["old.mp3"], "audio/mpeg", frame * 2),
        ]
        for url, media_type, data in direct:
            self.assert_media(port, url, media_type, data)
        for prefix in ("/files/thumbnail/", "/files/video/", "/files/play-public/"):
            with self.request(port, "GET", prefix + private_id) as response:
                self.assertEqual(response.status, 404)
            with self.request(port, "GET", prefix + ids["renamed.mp4"]) as response:
                self.assertEqual(response.status, 415)
        print("Public JPEG/GIF and MP3 from octet streams, HEAD/Range and type rejection")
        return direct

    def pending_media(self, port, url):
        with self.request(port, "HEAD", url) as response:
            self.assertEqual((response.status, response.headers["Retry-After"], response.read()),
                             (202, "2", b""))
        with self.request(port, "GET", url) as response:
            self.assertEqual((response.status, response.headers["Retry-After"]), (202, "2"))
            return json.load(response)["id"]

    def wait_for_media(self, port, url, job, media_type):
        def poll(_):
            with self.request(port, "GET", url) as response:
                if response.status == 202:
                    self.assertEqual(json.load(response)["id"], job)
                    return None
                self.assertEqual((response.status, response.headers["Content-Type"]), (200, media_type))
                self.assertTrue(response.headers["Content-Disposition"].startswith("inline;"))
                return response.read()

        with ThreadPoolExecutor(max_workers=4) as pool:
            results = list(pool.map(poll, range(4)))
        result = next((value for value in results if value), None)
        for _ in range(100):
            if result:
                return result
            time.sleep(0.1)
            result = poll(None)
        self.assertIsNotNone(result, "public media job did not finish")
        return result

    def exercise_public_video(self, port, token, root):
        ffmpeg = Path(os.environ["NEX_TEST_FFMPEG"])
        ffprobe = Path(os.environ.get("NEX_TEST_FFPROBE", ffmpeg.with_name("ffprobe")))
        auth = {"Authorization": "Bearer " + token}
        derivatives = {}
        playback = []
        for container in ("avi", "mkv", "mp4"):
            fixture = self.root / ("public-source." + container)
            subprocess.run([ffmpeg, "-loglevel", "error", "-f", "lavfi", "-i",
                            "testsrc2=size=320x180:rate=24", "-f", "lavfi", "-i",
                            "sine=frequency=750:sample_rate=44100", "-t", "8",
                            "-c:v", "libx264" if container == "mp4" else "mpeg4",
                            "-c:a", "pcm_s16le" if container == "avi" else "aac",
                            fixture], check=True, timeout=20)
            original = fixture.read_bytes()
            with self.request(port, "POST", "/files",
                              headers={**auth, "Content-Type": f"multipart/form-data; boundary={BOUNDARY}"},
                              body=multipart([(fixture.name, original)])) as response:
                self.assertEqual(response.status, 201, response.peek(200))
                source = json.load(response)[0]["id"]

            def visibility(value):
                with self.request(port, "POST", "/files/visibility",
                                  headers={**auth, "Content-Type": "application/x-www-form-urlencoded"},
                                  body=urlencode({"id": source, "visible": str(value).lower()})) as response:
                    self.assertEqual(response.status, 204, response.read())

            visibility(True)
            thumb_url = "/files/thumbnail/" + source
            video_url = "/files/video/" + source
            thumbnail_job = self.pending_media(port, thumb_url)
            if container == "mp4":
                self.assert_media(port, "/files/play-public/" + source, "video/mp4", original)
                self.assert_media(port, video_url, "video/mp4", original)
                derivative_files = []
            else:
                video_job = self.pending_media(port, video_url)
                self.assertNotEqual(video_job, thumbnail_job)
                result = self.wait_for_media(port, video_url, video_job, "video/mp4")
                self.assertLess(result.index(b"moov"), result.index(b"mdat"))
                path = self.object_path(root, source).with_suffix(".browser-h264.mp4")
                self.assertEqual(path.read_bytes(), result)
                streams = json.loads(subprocess.check_output(
                    [ffprobe, "-v", "error", "-show_entries", "stream=codec_name,pix_fmt",
                     "-of", "json", str(path)], timeout=15))["streams"]
                self.assertCountEqual(streams, [{"codec_name": "h264", "pix_fmt": "yuv420p"}, {"codec_name": "aac"}])
                self.assert_media(port, video_url, "video/mp4", result)
                derivative_files = [(video_url, path, result, "video/mp4")]
            thumb = self.wait_for_media(port, thumb_url, thumbnail_job, "image/jpeg")
            self.assertTrue(thumb.startswith(b"\xff\xd8\xff") and thumb.endswith(b"\xff\xd9"))
            path = self.object_path(root, source).with_suffix(".preview.jpg")
            self.assertEqual(path.read_bytes(), thumb)
            self.assert_media(port, thumb_url, "image/jpeg", thumb)
            derivatives[source] = [*derivative_files, (thumb_url, path, thumb, "image/jpeg")]
            visibility(False)
            for url in (thumb_url, video_url):
                with self.request(port, "HEAD", url) as response:
                    self.assertEqual(response.status, 404)
            visibility(True)
            playback.append({"url": video_url, "kind": "video", "original": container})
        if os.environ.get("NEX_TEST_PLAYWRIGHT"):
            self.browser_tool(port, "playback", playback)
        print("Public AVI, MKV and MP4: reusable JPEG previews and byte-range playback")
        return derivatives

    def exercise_browser_media(self, port, token):
        ffmpeg = Path(os.environ["NEX_TEST_FFMPEG"])
        ffprobe = Path(os.environ.get("NEX_TEST_FFPROBE", ffmpeg.with_name("ffprobe")))
        auth = {"Authorization": "Bearer " + token}
        playback = []
        for container, video in [("avi", True), ("mkv", True), ("wav", False)]:
            source = self.root / ("browser." + container)
            inputs = ["-f", "lavfi", "-i", "sine=frequency=750:sample_rate=44100"]
            encode = ["-c:a", "pcm_s16le"] if container != "mkv" else ["-c:a", "aac"]
            if video:
                inputs += ["-f", "lavfi", "-i", "testsrc2=size=320x180:rate=24"]
                encode += ["-c:v", "mpeg4"]
            subprocess.run([ffmpeg, "-loglevel", "error", *inputs, "-t", "8", *encode,
                            str(source)], check=True, timeout=20)
            with self.request(port, "POST", "/files",
                              headers={**auth, "Content-Type": f"multipart/form-data; boundary={BOUNDARY}"},
                              body=multipart([(source.name, source.read_bytes())])) as response:
                self.assertEqual(response.status, 201, response.peek(200))
                original = json.load(response)[0]["id"]
            with self.request(port, "POST", "/files/transcode-" + ("video" if video else "audio"),
                              headers={**auth, "Content-Type": "application/x-www-form-urlencoded"},
                              body=urlencode({"id": original})) as response:
                self.assertEqual(response.status, 202, response.peek(200))
                job = json.load(response)["id"]
            for _ in range(200):
                with self.request(port, "GET", "/files/job/" + job, headers=auth) as response:
                    self.assertEqual(response.status, 200)
                    report = json.load(response)
                if report["state"] in ("complete", "failed"):
                    break
                time.sleep(0.1)
            self.assertEqual(report["state"], "complete", report)
            url = "/files/play/" + report["output"]
            kind = "video" if video else "audio"
            with self.request(port, "GET", url) as response:
                self.assertEqual((response.status, response.headers["Content-Type"]), (200, kind + "/mp4"))
                self.assertTrue(response.headers["Content-Disposition"].startswith("inline;"))
                data = response.read()
            self.assertLess(data.index(b"moov"), data.index(b"mdat"))
            self.assertNotIn(b"moof", data[:data.index(b"mdat")])
            target = source.with_suffix(".out." + container + ".mp4")
            target.write_bytes(data)
            streams = json.loads(subprocess.check_output(
                [ffprobe, "-v", "error", "-show_entries", "stream=codec_name,pix_fmt",
                 "-of", "json", str(target)], timeout=15))["streams"]
            self.assertCountEqual(streams, [{"codec_name": "aac"}] +
                                  ([{"codec_name": "h264", "pix_fmt": "yuv420p"}] if video else []))
            with self.request(port, "GET", url, headers={"Range": "bytes=4-7"}) as response:
                self.assertEqual((response.status, response.read()), (206, b"ftyp"))
            playback.append({"url": url, "kind": kind, "original": container})
        self.browser_tool(port, "playback", playback)

    @staticmethod
    def digest(path):
        with path.open("rb") as f:
            return Transfers.digest_stream(f)

    @staticmethod
    def digest_stream(stream):
        digest = hashlib.sha256()
        for chunk in iter(lambda: stream.read(65536), b""):
            digest.update(chunk)
        return digest.hexdigest()


if __name__ == "__main__":
    unittest.main(verbosity=2)
