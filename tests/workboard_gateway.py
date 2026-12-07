"""Acceptance for Workboard with a test Dex issuer, S3 endpoint and PostgreSQL."""
import argparse
from contextlib import ExitStack
from html import unescape
import json
import os
from pathlib import Path
import queue
import re
import shutil
import subprocess
import sys
import threading
from urllib.parse import urljoin

from host_fixture import stop_server

# tests/numbers.py is a NEX fixture, while the gateway imports Python's numbers module.
sys.path.remove(str(Path(__file__).resolve().parent))
import requests
from werkzeug.serving import make_server


def sign_in(client, base, user, password):
    page = client.get(base + "/login", timeout=15)
    assert page.ok and "code_challenge=" in page.history[0].headers["Location"], page.url
    action = re.search(r'<form[^>]+action="([^"]*)"', page.text)
    assert action, page.url
    target = urljoin(page.url, unescape(action[1]))
    result = client.post(target, data={"login": user, "password": password}, timeout=15)
    assert result.ok and result.url.rstrip("/") == base, (result.status_code, result.url)
    assert "name=\"csrf\"" in result.text, result.text[:500]
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("compiler", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    root = args.output.resolve()
    repo = Path(__file__).resolve().parents[1]
    shutil.copytree(repo / "examples/workboard", root, ignore=shutil.ignore_patterns(".nex", "var", "__pycache__"))
    registry = root / "registry"
    for name in ("workboard_pg", "workboard_jobs"):
        shutil.copytree(repo / "packages" / name, registry / name / "0.1.0")
    sys.path.insert(0, str(root / "gateway"))
    from app import create_app

    def nex(*command):
        task = subprocess.run([compiler, *command, "--json"], cwd=root, env=os.environ,
                              capture_output=True, text=True, timeout=360)
        assert task.returncode == 0, (command, task.stderr[:1500], task.stdout[:3500])
        return json.loads(task.stdout)

    for name in ("workboard_pg", "workboard_jobs"):
        nex("dep", "add", name + "@0.1.0", "--registry", registry)
    nex("run", "postgres_migrate.nex")
    server = Path(nex("build", "server_postgres.nex", "--target", "server", "--profile", "release")["executable"])
    auth = root / "auth.json"
    token = nex("token", "--user", "metrics", "--auth", auth)["token"]
    local_key = Path(os.environ["WORKBOARD_API_KEY_FILE"]).resolve(strict=True)
    with ExitStack() as cleanup:
        log = cleanup.enter_context((root / "native.log").open("w"))
        proc = subprocess.Popen([server, "--auth", auth, "--database", root / "http.sqlite", "--port", "0",
                                 "--api-proxy-key", local_key],
                                cwd=root, stdout=subprocess.PIPE, stderr=log, text=True)
        cleanup.callback(stop_server, proc)
        lines = queue.Queue()
        threading.Thread(target=lambda: lines.put(proc.stdout.readline()), daemon=True).start()
        listen = re.fullmatch(r"NEX server (http://127\.0\.0\.1:\d+)\n", lines.get(timeout=20))
        assert listen, (proc.poll(), (root / "native.log").read_text())
        os.environ["WORKBOARD_NEX_ORIGIN"] = listen[1]
        with requests.Session() as direct:
            assert direct.get(listen[1] + "/api/items", headers={"Authorization": "Bearer " + token},
                              timeout=10).status_code == 401

        base = os.environ["WORKBOARD_PUBLIC_ORIGIN"]
        gateway = make_server("127.0.0.1", int(base.rsplit(":", 1)[1]), create_app(), threaded=True)
        cleanup.callback(gateway.server_close)
        cleanup.callback(gateway.shutdown)
        threading.Thread(target=gateway.serve_forever, daemon=True).start()
        shared_password = os.environ["NEX_TEST_OIDC_PASSWORD"]
        alice = cleanup.enter_context(requests.Session())
        bob = cleanup.enter_context(requests.Session())
        alice_page = sign_in(alice, base, os.environ["NEX_TEST_OIDC_ALICE"], shared_password)
        csrf = re.search(r'name="csrf" value="([^"]+)"', alice_page.text)[1]
        headers = {"Origin": base}
        form = {"csrf": csrf, "text": "alice private item"}
        assert alice.post(base + "/items", data=form, headers=headers, timeout=20).status_code == 200

        payload = bytes(range(256)) * 32
        added = alice.post(base + "/attachments", data={"csrf": csrf},
                           files={"attachment": ("Данные.bin", payload)}, headers=headers, timeout=20)
        assert added.ok and "Данные.bin" in added.text, added.text[:500]
        owned = re.search(r'href="(/attachments/[0-9a-f]{32})">Данные.bin', added.text)[1]
        downloaded = alice.get(base + owned, timeout=15)
        assert downloaded.content == payload and "filename*=UTF-8" in downloaded.headers["Content-Disposition"]

        bob_page = sign_in(bob, base, os.environ["NEX_TEST_OIDC_BOB"], shared_password)
        assert "alice private item" not in bob_page.text and "Данные.bin" not in bob_page.text
        assert bob.get(base + owned, timeout=15).status_code == 404
        summary = alice.post(base + "/jobs", data={"csrf": csrf}, headers=headers, timeout=20)
        assert summary.ok and "ready" in summary.text
        nex("run", "postgres_worker.nex")
        done = alice.get(base, timeout=20)
        assert done.ok and "done" in done.text
        assert alice.post(base + owned + "/delete", data={"csrf": csrf}, headers=headers, timeout=20).ok
        assert alice.get(base + owned, timeout=15).status_code == 404
        assert alice.post(base + "/logout", data={"csrf": csrf}, headers=headers, timeout=20).ok
        assert "Sign in with your account" in alice.get(base, timeout=15).text

    result = {"ok": True, "oidc_round_trip": True, "postgres_tasks": True, "job_recovered_by_worker": True,
              "s3_upload_download_delete": True, "separate_principals": True}
    (root / "receipt.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result))


if __name__ == "__main__":
    main()
