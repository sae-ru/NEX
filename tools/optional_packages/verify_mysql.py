"""An isolated MySQL test. Runs a temporary container with loopback-only port mapping."""
import argparse
import json
import os
from pathlib import Path
import secrets
import subprocess
import tempfile
import time

import mysql.connector
from configure import configure

ROOT = Path(__file__).resolve().parents[2]


def verify(root, nex, container):
    port = subprocess.check_output(["docker", "port", container, "3306/tcp"], text=True).strip()
    if not port.startswith("127.0.0.1:"):
        raise RuntimeError("expected loopback")
    settings = {"host": "127.0.0.1", "port": int(port.split(":")[1]), "user": "reader",
                "password": os.environ["MYSQL_PASSWORD"], "database": "sample", "connection_timeout": 3}
    for _ in range(60):
        try:
            db = mysql.connector.connect(**settings)
            db.close()
            break
        except mysql.connector.Error:
            time.sleep(1)
    else:
        raise RuntimeError("MySQL startup timed out")
    policy = root / "policy.json"
    policy.write_text(json.dumps({"MYSQL": {"connection": settings, "query": "SELECT UPPER(%s)"}}))
    policy.chmod(0o600)
    grants = configure(policy, root / "bin")
    (root / "nex.json").write_text('{"schema":"nex.project/1","language":"0.30","entry":"checks.nex"}')
    (root / "checks.nex").write_text('''module mysql_test;
import "nex_adapters/services.nex" as svc;
server test fn live_query() -> unit !{io} {
  assert(unwrap(svc::mysql_rows(["nex"])) == [["NEX"]]);
}
''')
    for args in [["dep", "add", "nex_adapters@0.1.0", "--registry", ROOT / "registry"], ["test"]]:
        env = {k: v for k, v in os.environ.items() if not k.startswith("MYSQL_")}
        subprocess.run([nex, *args], cwd=root, env={**env, **grants}, check=True, timeout=300)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--nex", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="nex-mysql-") as temp:
        os.environ.update(MYSQL_ROOT_PASSWORD=secrets.token_urlsafe(32), MYSQL_PASSWORD=secrets.token_urlsafe(24))
        cid = subprocess.check_output(["docker", "run", "-d", "--rm", "-p", "127.0.0.1::3306",
            "--tmpfs", "/var/lib/mysql", "-e", "MYSQL_ROOT_PASSWORD", "-e", "MYSQL_DATABASE=sample",
            "-e", "MYSQL_USER=reader", "-e", "MYSQL_PASSWORD", "mysql:8.4"], text=True, timeout=360).strip()
        try:
            verify(Path(temp).resolve(), args.nex.resolve(strict=True), cid)
        finally:
            subprocess.run(["docker", "stop", "-t", "8", cid], timeout=30, check=True)
