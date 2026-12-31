"""An isolated MySQL test. Runs a temporary container with loopback-only port mapping."""
import argparse
import json
import os
from pathlib import Path
import secrets
import socketserver
import subprocess
import tempfile
import threading
import time

import mysql.connector
from configure import configure

ROOT = Path(__file__).resolve().parents[2]


def verify(root, nex, container, password):
    port = subprocess.check_output(["docker", "port", container, "3306/tcp"], text=True).strip()
    if not port.startswith("127.0.0.1:"):
        raise RuntimeError("expected loopback")
    settings = {"host": "127.0.0.1", "port": int(port.split(":")[1]), "user": "reader",
                "database": "sample", "connection_timeout": 3}
    for _ in range(60):
        try:
            db = mysql.connector.connect(**settings, password=password)
            db.close()
            break
        except mysql.connector.Error:
            time.sleep(1)
    else:
        raise RuntimeError("MySQL startup timed out")
    # A process grant starts with an empty environment. Only the socket path
    # goes into the policy, never the temporary container's password.
    channel = root / "mysql.sock"
    policy = root / "policy.json"
    with os.fdopen(os.open(policy, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w") as output:
        json.dump({"MYSQL": {"connection": settings, "password_socket": str(channel),
                            "query": "SELECT UPPER(%s)"}}, output)
    grants = configure(policy, root / "bin")
    (root / "nex.json").write_text('{"schema":"nex.project/1","language":"0.30","entry":"checks.nex"}')
    (root / "checks.nex").write_text('''module mysql_test;
import "nex_adapters/services.nex" as svc;
server test fn live_query() -> unit !{io} {
  assert(unwrap(svc::mysql_rows(["nex"])) == [["NEX"]]);
}
''')
    env = {k: v for k, v in os.environ.items() if not k.startswith("MYSQL_")}
    subprocess.run([nex, "dep", "add", "nex_adapters@0.1.0", "--registry", ROOT / "registry"],
                   cwd=root, env=env, check=True, timeout=300)

    class Credential(socketserver.BaseRequestHandler):
        def handle(self):
            self.request.settimeout(2)
            self.request.sendall(password.encode("utf-8"))

    # Both the interpreter and the native process run the same test.
    with socketserver.UnixStreamServer(str(channel), Credential) as server:
        channel.chmod(0o600)
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        try:
            subprocess.run([nex, "test"], cwd=root, env={**env, **grants}, check=True, timeout=300)
        finally:
            server.shutdown()
            thread.join()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--nex", required=True, type=Path)
    args = parser.parse_args()
    # Keep the private directory path below the Unix socket path limit on macOS.
    with tempfile.TemporaryDirectory(prefix="nex-mysql-", dir="/tmp") as temp:
        password = secrets.token_urlsafe(24)
        cid = subprocess.check_output(["docker", "run", "-d", "--rm", "-p", "127.0.0.1::3306",
            "--tmpfs", "/var/lib/mysql", "-e", "MYSQL_ROOT_PASSWORD", "-e", "MYSQL_DATABASE=sample",
            "-e", "MYSQL_USER=reader", "-e", "MYSQL_PASSWORD", "mysql:8.4"],
            env={**os.environ, "MYSQL_ROOT_PASSWORD": secrets.token_urlsafe(32), "MYSQL_PASSWORD": password},
            text=True, timeout=360).strip()
        try:
            verify(Path(temp).resolve(), args.nex.resolve(strict=True), cid, password)
        finally:
            subprocess.run(["docker", "stop", "-t", "8", cid], timeout=30, check=True)
