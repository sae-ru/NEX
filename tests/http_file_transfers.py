"""Exercise the native file handler directly and, optionally, through Apache."""
import base64
import contextlib
import hashlib
import http.client
import json
import signal
import sqlite3
import os
from pathlib import Path
import re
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
    def apache(self, backend_port, port):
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
            f"<Location /u>\nLimitRequestBody {TOKEN_LIMIT}\nRequire all granted\n</Location>",
            f"ProxyPass /u http://127.0.0.1:{backend_port}/u nocanon",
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
    def native(self, executable, root, auth, origin, *, may_crash=False):
        server_log = self.root / "nex.log"
        env_tool = os.environ.get("NEX_TEST_FFMPEG")
        tool = ["--http-files-ffmpeg", env_tool] if env_tool else []
        with server_log.open("w+") as log:
            app = subprocess.Popen(
                [executable, "--auth", str(auth), "--database", str(self.root / "app.sqlite"),
                 "--files-root", str(root), "--http-files-prefix", "/u",
                 "--http-files-limit", str(TOKEN_LIMIT), "--http-files-origin", origin,
                 "--port", "0", *tool], stdout=log, stderr=log,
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
        encoded = "/u/dl/" + quote(legacy_name, safe="")
        with self.native(executable, root, auth, origin, may_crash=True) as (app, backend):
            with self.apache(backend, front_port):
                port = front_port or backend
                upload = self.exercise(port, backend, root, origin, token,
                                       encoded, legacy, legacy_size, app.pid)
                self.verify_migrated_object(port, previous_id)
                self.exercise_forms(port, origin, token)
                if os.environ.get("NEX_TEST_FFMPEG"):
                    self.exercise_media(port, token)
                orphan = self.crash_partial(port, root, token, app)
        # Also recreate the disk state left by a crash immediately after
        # committing a catalog deletion and before unlinking the data.
        deleted, kept = (row["id"] for row in upload)
        deleted_file = self.object_path(root, deleted)
        self.assertTrue(deleted_file.is_file())
        with sqlite3.connect(self.root / "app.sqlite") as db:
            self.assertEqual(db.execute("DELETE FROM nex_http_objects WHERE id=?", (deleted,)).rowcount, 1)
        with self.native(executable, root, auth, origin) as (app, backend):
            with self.apache(backend, front_port):
                port = front_port or backend
                self.assertFalse(orphan.exists())
                self.assertFalse(deleted_file.exists())
                self.assertTrue(self.object_path(root, kept).is_file())
                with self.request(port, "GET", "/u/id/" + deleted) as response:
                    self.assertEqual(response.status, 404)
                with self.request(port, "GET", "/u/id/" + kept) as response:
                    self.assertEqual(response.status, 200)
                    self.assertTrue(response.read().startswith(b"xyz"))
                with self.request(port, "GET", encoded, headers={"Range": "bytes=-4"}) as response:
                    self.assertEqual((response.status, response.read()), (206, b"tail"))
                self.verify_migrated_object(port, previous_id)
        print("SQLite crash recovery: staged orphan removed, committed deletion reconciled, "
              "remaining object and legacy URL verified after restart")

    @staticmethod
    def object_path(root, object_id):
        batch, index = object_id.rsplit("-", 1)
        return root / ".nex-http-uploads" / batch / (index + ".data")

    @staticmethod
    def batches(root):
        return sorted(p for p in (root / ".nex-http-uploads").iterdir() if p.is_dir())

    def verify_migrated_object(self, port, object_id):
        with self.request(port, "GET", "/u/id/" + object_id) as response:
            self.assertEqual((response.status, response.read()), (200, b"pre-catalog file"))
        with sqlite3.connect(self.root / "app.sqlite") as db:
            record = db.execute("SELECT name,sha256 FROM nex_http_objects WHERE id=?",
                                (object_id,)).fetchone()
        self.assertEqual(record, ("previous.bin", hashlib.sha256(b"pre-catalog file").hexdigest()))

    def crash_partial(self, port, root, token, app):
        baseline = set(self.batches(root))
        with socket.create_connection(("127.0.0.1", port), timeout=3) as client:
            header = (f"POST /u HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nAuthorization: Bearer {token}\r\n"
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
        with self.request(port, "GET", "/u/y") as response:
            self.assertEqual(response.status, 200)
            self.assertIn(b"Sign in to upload", response.read())
        with self.request(port, "POST", "/u", headers=form, body=multipart(parts)) as response:
            self.assertEqual(response.status, 201, response.peek(300))
            uploaded = json.load(response)
        self.assertEqual([row["name"] for row in uploaded], [name for name, _ in parts])
        self.assertEqual([row["first_bytes"] for row in uploaded], ["AP94", "eHl6"])
        for row, (_, payload) in zip(uploaded, parts):
            with self.request(port, "GET", "/u/id/" + row["id"]) as response:
                self.assertEqual((response.status, response.read()), (200, payload))
                self.assertIn("filename*=UTF-8''", response.headers["Content-Disposition"])
        raw = {"Content-Type": "application/octet-stream", **auth}
        fill = b"\x00" * TOKEN_LIMIT
        with self.request(port, "POST", "/u", headers=raw, body=fill) as response:
            self.assertEqual(response.status, 201, response.peek(300))
            self.assertEqual(json.load(response)[0]["size"], str(TOKEN_LIMIT))
        exact_parts = [("exact.bin", b"")]
        padding = b"x" * (TOKEN_LIMIT - len(multipart(exact_parts)))
        exact = multipart([("exact.bin", padding)])
        for payload, status in [(exact, 201), (multipart([("exact.bin", padding + b"x")]), 413)]:
            with self.request(port, "POST", "/u", headers=form, body=payload) as response:
                self.assertEqual(response.status, status)
                response.read()
        baseline = self.batches(root)
        with self.request(port, "POST", "/u", headers=raw, body=fill + b"x") as response:
            self.assertEqual(response.status, 413)
            response.read()
        with self.request(backend, "POST", "/u", headers=raw,
                          body=iter([fill, b"x"]), chunked=True) as response:
            self.assertEqual(response.status, 413)
            response.read()
        with self.request(port, "POST", "/u", headers=form,
                          body=multipart([("part.bin", b"x")] * 33)) as response:
            self.assertEqual(response.status, 413)
            response.read()
        with self.request(port, "POST", "/u/rejected", headers=form,
                          body=multipart(parts)) as response:
            self.assertEqual(response.status, 404)
            response.read()
        self.assertEqual(self.batches(root), baseline)
        with socket.create_connection(("127.0.0.1", port), timeout=3) as client:
            header = (f"POST /u HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nAuthorization: Bearer {token}\r\n"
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
        path = "/u/id/" + ready[0].name + "-0"
        with self.request(port, "GET", path) as ongoing:
            self.assertEqual(ongoing.read(1), b"\x00")
            with self.request(port, "DELETE", path, headers=auth) as deleted:
                self.assertEqual((deleted.status, deleted.read()), (204, b""))
            self.assertEqual(ongoing.read(), fill[1:])
        with self.request(port, "GET", path) as response:
            self.assertEqual(response.status, 404)
        (root / "alias.bin").symlink_to(legacy)
        with self.request(port, "GET", "/u/dl/alias.bin") as response:
            self.assertEqual(response.status, 404)
        with self.request(port, "GET", "/u/catalog", headers=auth) as response:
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
        with self.request(port, "GET", "/u/login") as response:
            self.assertEqual(response.status, 401)
            self.assertTrue(response.headers["WWW-Authenticate"].startswith("Basic "))
        basic = "Basic " + base64.b64encode(f"alice:{token}".encode()).decode()
        with self.request(port, "GET", "/u/login", headers={"Authorization": basic}) as response:
            self.assertEqual((response.status, response.headers["Location"]), (303, "/u/y"))
            jar = SimpleCookie()
            for value in response.headers.get_all("Set-Cookie"):
                jar.load(value)
        self.assertTrue(jar["nex_file_session"]["httponly"])
        self.assertEqual(jar["nex_file_session"]["samesite"], "Lax")
        cookie = "; ".join(f"{name}={item.value}" for name, item in jar.items())
        with self.request(port, "GET", "/u/session", headers={"Cookie": cookie}) as response:
            self.assertEqual((response.status, response.read()), (200, b"ready"))
        with self.request(port, "GET", "/u/y", headers={"Cookie": cookie}) as response:
            html = response.read().decode()
            self.assertIn("multiple", html)
            csrf = re.search(r'name="_csrf" value="([0-9a-f]{32})"', html).group(1)
        browser = {"Cookie": cookie, "Origin": origin,
                   "Content-Type": f"multipart/form-data; boundary={BOUNDARY}"}
        parts = [("form-a.bin", b"alpha"), ("form-b.bin", b"beta")]
        with self.request(port, "POST", "/u", headers=browser, body=multipart(parts)) as response:
            self.assertEqual(response.status, 403)
            response.read()
        with self.request(port, "POST", "/u", headers=browser,
                          body=multipart(parts, [("_csrf", csrf)])) as response:
            self.assertEqual((response.status, response.headers["Location"]), (303, "/u/y"))
            response.read()
        with self.request(port, "GET", "/u/catalog", headers={"Cookie": cookie}) as response:
            files = {row["name"]: row["id"] for row in json.load(response)}
        self.assertTrue({"form-a.bin", "form-b.bin"} <= files.keys())
        unwanted = files["form-a.bin"]
        form = {**browser, "Content-Type": "application/x-www-form-urlencoded"}
        with self.request(port, "POST", "/u/remove", headers=form,
                          body=urlencode({"id": unwanted, "_csrf": "wrong"})) as response:
            self.assertEqual(response.status, 403)
            response.read()
        with self.request(port, "POST", "/u/remove", headers=form,
                          body=urlencode({"id": unwanted, "_csrf": csrf})) as response:
            self.assertEqual((response.status, response.headers["Location"]), (303, "/u/y"))
            response.read()
        with self.request(port, "GET", "/u/id/" + unwanted) as response:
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
            with self.request(port, "POST", "/u",
                              headers={**auth, "Content-Type": f"multipart/form-data; boundary={BOUNDARY}"},
                              body=multipart([(name, source.read_bytes())])) as response:
                self.assertEqual(response.status, 201, response.peek(200))
                ids[name] = json.load(response)[0]["id"]
        jobs = []
        for action, name in [("thumbnail", "sample.mkv"), ("transcode", "sample.mkv"),
                             ("transcode", "sample.avi")]:
            with self.request(port, "POST", "/u/" + action,
                              headers={**auth, "Content-Type": "application/x-www-form-urlencoded"},
                              body=urlencode({"id": ids[name]})) as response:
                self.assertEqual(response.status, 202, response.peek(200))
                jobs.append((action, name, json.load(response)["id"]))
        outputs = []
        for action, name, job in jobs:
            for _ in range(100):
                with self.request(port, "GET", "/u/job/" + job, headers=auth) as response:
                    self.assertEqual(response.status, 200)
                    report = json.load(response)
                if report["state"] in ("complete", "failed"):
                    break
                time.sleep(0.1)
            self.assertEqual(report["state"], "complete", report)
            path = "/u/id/" + report["output"]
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
        with self.request(port, "GET", "/u/catalog", headers=auth) as response:
            recorded = {item["id"]: item["content_type"] for item in json.load(response)}
        self.assertEqual([recorded[id] for id in outputs], ["image/jpeg", "video/mp4", "video/mp4"])
        print("FFmpeg: JPEG thumbnail from MKV, valid MP4 from MKV and AVI, range delivery checked")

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
