"""Check std/fs in a task and across independent native HTTP requests."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
from pathlib import Path
import http.client
import json
import os
import re
import subprocess
import sys
import tempfile

sdk = Path(sys.argv[1]).resolve()
MIB = 1 << 20
common = '''module scoped;
import "std/fs.nex" as fs;
'''
program = common + '''
server fn check_file() -> result<bool> !{task, fs} {
  let info = fs::stat("example.jpg")?;
  return ok(info.size > 0);
}
server fn main() -> i64 !{task, fs} {
  assert(unwrap(check_file()));
  assert(unwrap(fs::mkdir("work")));
  let path = unwrap(fs::temp_file("work"));
  assert(unwrap(fs::publish(path, utf8_bytes("hello"))));
  assert(unwrap(fs::rename(path, "work/data")));
  assert(len(unwrap(fs::list_dir("work", 1))) == 1);
  assert(error_code(fs::remove_dir("work")) == "E_DIRECTORY_NOT_EMPTY");
  assert(unwrap(fs::remove_file("work/data")));
  assert(unwrap(fs::remove_dir("work")));
  return 0;
}
'''
handler = common + '''
import "std/http.nex" as http;

fn reply(status: i64, text: str) -> http::ApiResponse {
  return http::ApiResponse(status, utf8_bytes(text), "text/plain", []);
}

server fn handle(request: http::ApiRequest) -> http::ApiResponse !{task, fs} {
  if request.path == "/api/outside" {
    return reply(403, error_code(fs::publish("../outside", request.body)));
  }
  if request.method == "POST" {
    let written = fs::publish("current", request.body);
    if !is_ok(written) { return reply(403, error_code(written)); }
    return reply(201, "ok");
  }
  if request.method == "DELETE" {
    assert(unwrap(fs::remove_file("current")));
    return reply(200, str(len(unwrap(fs::list_dir(".", 8)))));
  }
  let info = unwrap(fs::stat("current"));
  assert(info.modified_unix_seconds > 0);
  let stream = unwrap(file_open_read("current"));
  var data = utf8_bytes("");
  while len(data) < info.size {
    let chunk = unwrap(file_read(stream, 1048576));
    assert(len(chunk) > 0);
    data = data + chunk;
  }
  assert(file_close(stream));
  assert(len(data) == info.size);
  return http::ApiResponse(200, data, "application/octet-stream", []);
}
'''


def run(*args, code=0, env=None):
    result = subprocess.run(args, capture_output=True, timeout=600, env=env)
    assert result.returncode == code, (result.stdout[:800], result.stderr[:900])
    return result.stdout


def build(source, *flags):
    Path("main.nex").write_text(source)
    run(sdk, "check", "main.nex", "--strict", "--json")
    return json.loads(run(sdk, "build", "main.nex", "--profile", "release", "--json", *flags))["executable"]


@contextmanager
def host(*grant):
    proc = subprocess.Popen([server, "--port", "0", "--api-auth", "handler", "--workers", "4",
                             "--queue", "8", "--api-body-limit", str(9*MIB), *grant],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
    try:
        line = proc.stdout.readline()
        port = re.search(rb"127\.0\.0\.1:(\d+)", line)
        assert port, (line, proc.stderr.readline())
        yield int(port[1])
    finally:
        proc.terminate()
        proc.communicate(timeout=15)


def request(method, body=b"", path="/api/data"):
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=20)
    try:
        conn.request(method, path, body, {"Content-Type": "application/octet-stream"})
        res = conn.getresponse()
        return res.status, res.read()
    finally:
        conn.close()


@contextmanager
def working_directory(tmp):
    previous = Path.cwd()
    os.chdir(tmp)
    try:
        yield
    finally:
        os.chdir(previous)


with tempfile.TemporaryDirectory() as tmp, working_directory(tmp):
    root = Path(tmp).resolve() / "files"
    root.mkdir()
    (root/"example.jpg").write_bytes(b"x")
    env = dict(os.environ, NEX_FILES_ROOT=str(root), NEX_FILES_WRITE="1")
    Path("main.nex").write_text(common + """
server fn local_helper() -> result<fs::Entry> !{fs} { return fs::stat("example.jpg"); }
server fn main() -> i64 !{task, fs} { return unwrap(local_helper()).size; }
""")
    rejected = subprocess.run([sdk, "check", "main.nex", "--strict", "--json"], capture_output=True, timeout=60)
    assert rejected.returncode and json.loads(rejected.stdout)["code"] == "E_EFFECT"
    standalone = build(program)
    run(sdk, "eval", "main.nex", "--json", env=env)
    run(standalone, env=env)
    (root/"example.jpg").unlink()
    print("strict and native task filesystem passed", flush=True)
    server = build(handler, "--target", "server")
    grant = ["--files-root", str(root)]
    for config in [[], grant]:
        with host(*config) as port:
            denied = request("POST", b"denied")
            assert denied == (403, b"CAPABILITY"), (config, denied)
            assert not list(root.iterdir())
    with host(*grant, "--files-write", "1") as port:
        assert request("POST", b"x", "/api/outside") == (403, b"VALIDATION")
        assert not Path("outside").exists()
        for payload in [b"\0\xff", bytes(range(256))*4096, bytes(range(256))*32768]:
            assert request("POST", payload) == (201, b"ok")
            status, data = request("GET")
            assert status == 200 and data == payload, (status, len(data), data[:80])
        assert request("POST", payload + b"x") == (403, b"LIMIT")
        assert (root/"current").read_bytes() == payload
        versions = [bytes([i])*2*MIB for i in range(4)]
        with ThreadPoolExecutor(4) as pool:
            jobs = [pool.submit(request, "POST", data) for data in versions]
            for job in jobs:
                assert job.result() == (201, b"ok")
        assert request("GET")[1] in versions
        deleted = request("DELETE")
        assert deleted == (200, b"0"), (deleted, list(root.iterdir()))
    assert not list(root.iterdir())
    print("4 workers, grants, 8 MiB, stream readback, atomic replacement and cleanup passed")
