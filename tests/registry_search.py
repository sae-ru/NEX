"""Exercise HTTPS discovery and digest-pinned installation against an isolated registry."""
import argparse
import http.server
import json
import os
from pathlib import Path
import ssl
import subprocess
import sys
import tempfile
import threading
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from nex_registry import export_release, write_index
from nex_find import registry_candidates, search_terms


def test(nex, root):
    registry = root / "registry"
    project = root / "app"
    project.mkdir()
    (project / "nex.json").write_text('{"schema":"nex.project/1","entry":"demo.nex","language":"0.30"}')
    (project / "demo.nex").write_text("module demo;\n")

    def publish(name, text, deps):
        folder = root / name
        folder.mkdir()
        meta = {"schema": "nex.package/1", "name": name, "version": "1.0.0", "dependencies": deps}
        (folder / "nex-package.json").write_text(json.dumps(meta))
        (folder / "api.nex").write_text(text)
        export_release(folder, registry, name, "1.0.0")

    publish("units", "module units; pub fn scale() -> i64 { return 42; }", {})
    publish("unused", "module unused; pub fn ignore() -> i64 { return 0; }", {})
    publish("rates", 'module rates; import "units/api.nex" as u;\n'
                     'pub fn rate_lookup() -> i64 { return u::scale(); }', {"units": "1.0.0"})
    write_index(registry)
    key, certificate = root / "server.key", root / "server.crt"
    subprocess.run(["openssl", "req", "-new", "-newkey", "rsa:2048", "-nodes", "-x509",
                    "-keyout", key, "-out", certificate, "-days", "1", "-subj", "/CN=localhost",
                    "-addext", "subjectAltName=IP:127.0.0.1"], capture_output=True, check=True, timeout=30)
    env = dict(os.environ, NEX_PYTHON=sys.executable, SSL_CERT_FILE=str(certificate), NO_PROXY="127.0.0.1", no_proxy="127.0.0.1")
    visits = []

    class Handler(http.server.SimpleHTTPRequestHandler):
        def __init__(self, *args, **kwargs):
            super().__init__(*args, directory=str(registry), **kwargs)

        def log_message(self, *args):
            visits.append(self.path)

    def invoke(*args, success=True):
        result = subprocess.run([nex, *args, "--json"], env=env, cwd=project, capture_output=True,
                                text=True, timeout=45)
        if success != (result.returncode == 0):
            raise AssertionError((result.stdout[:500], result.stderr[:500]))
        return json.loads(result.stdout)

    with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(certificate, key)
        server.socket = context.wrap_socket(server.socket, server_side=True)
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            url = f"https://127.0.0.1:{server.server_port}"
            query = ["find", "rate_lookup", "--registry", url, "--limit", "1"]
            hit = invoke(*query)["results"][0]
            assert hit["imports"] == ["rates/api.nex"], hit
            assert visits == ["/index.json", "/rates/1.0.0.json", "/units/1.0.0.json"], visits
            assert not (project / "vendor").exists()
            index = json.loads((registry / "index.json").read_bytes())
            next(r for r in index["releases"] if r["name"] == "rates")["sha256"] = "0" * 64
            (registry / "index.json").write_text(json.dumps(index))
            assert "SHA-256" in invoke(*query, success=False)["message"]
            invoke("find", "rate_lookup", "--registry", url.replace("https:", "http:"), success=False)
            invoke(*hit["package"]["install_argv"][1:])
        finally:
            server.shutdown()
            worker.join(timeout=5)
    assert len(invoke("dep", "verify")["packages"]) == 2
    with mock.patch("nex_find.tempfile.TemporaryDirectory", side_effect=AssertionError("must not stage installed modules")):
        found = list(registry_candidates(nex, "rate_lookup", search_terms("rate_lookup"), [], project))
        assert found and found[0][-1]["package"]["installed"]
    print("PASS: HTTPS lookup, exact closure, digest mismatch, local read-only lookup")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("nex", type=Path)
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="registry-test-") as folder:
        test(options.nex.resolve(strict=True), Path(folder).resolve())
