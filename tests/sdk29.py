"""SDK 2.9. Offline CTest plus opt-in locked browser and PostGIS tests."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing, contextmanager
import http.client
import json
import os
from pathlib import Path
import re
import sqlite3
import subprocess
import sys
import tempfile

from host_fixture import stop_server


NEX = Path(sys.argv[1]).resolve()


def run(*args, ok=True, env=None, cwd=None, timeout=120):
    p = subprocess.run(args, capture_output=True, text=True, cwd=cwd, env=env, timeout=timeout)
    if (p.returncode == 0) != ok:
        raise AssertionError((args, p.returncode, p.stdout[-1200:], p.stderr[-1600:]))
    return p.stdout


def cli(*args, **kwargs):
    return run(NEX, *args, **kwargs)


def generate():
    info = json.loads(cli("ui", "starter", "--directory", "app", "--json"))
    assert info["ok"] and info["starter"]
    cli("ui", "oidc", "--directory", "sessions",
        env=dict(os.environ, NEX_PYTHON=str(Path("absent-python").absolute())))
    assert Path("sessions/oidc.example.json").is_file() and not Path("app/oidc.example.json").exists()
    assert Path("sessions/oidc-postgres.sql").is_file() and not Path("app/oidc-postgres.sql").exists()
    oidc = json.loads(cli("describe", "--field", "browser_bindings.ui.oidc", "--json"))["value"]
    assert "session_store" in oidc and "refresh" in oidc
    assert not list(Path("sessions").rglob("*.py")) and not Path("sessions/requirements.txt").exists()
    cli("check", "sessions/main.nex", "--strict")
    cli("ui", "starter", "--directory", "app", ok=False)
    widget = {"name": "toggle", "package": "antd", "export": "Switch",
              "props": {"checked": "bool"}, "events": {"onChange": "bool"}}
    def manifest(*items):
        Path("widgets.json").write_text(json.dumps({"schema": "nex.ui/1", "components": items}))
    for bad in (dict(widget, package="absent"), dict(widget, props={"dangerouslySetInnerHTML":"str"}),
                dict(widget, events={"onClick": "any"}), dict(widget, name="foo-bar")):
        manifest(bad)
        cli("ui", "widgets.json", "--directory", "custom", ok=False)
        assert not Path("custom").exists()
    manifest(widget, widget)
    cli("ui", "widgets.json", "--directory", "custom", ok=False)
    manifest(widget)
    cli("ui", "widgets.json", "--directory", "custom")
    assert "p_checked: bool" in Path("custom/ui_bindings.nex").read_text(encoding="utf8")
    cli("check", "custom/ui_bindings.nex", "--strict")
    os.chdir("app")
    cli("check", "main.nex", "--strict")
    cli("check", "server.nex", "--strict")
    assert json.loads(cli("test", "main.nex", "--target", "web", "--json"))["ok"]
    cli("web", "main.nex", "--directory", "web-build")
    emitted = Path("web-build/src/program.ts").read_text(encoding="utf8")
    assert "changes/" not in emitted and "records/" not in emitted
    Path("geotest.nex").write_text('''module geotest;
import "std/geo.nex" as geo;
test fn boundaries() -> unit {
  assert(is_ok(geo::point(-180.0,90.0)));
  assert(!is_ok(geo::point(180.1,0.0)));
  assert(!is_ok(geo::params(geo::Point(0.0,-90.1))));
}
server fn main() -> unit !{db} {
  let a = unwrap(geo::point(0.0,0.0));
  let b = unwrap(geo::point(1.0,0.0));
  let m = unwrap(geo::distance(a,b));
  assert(m > 111319.0 && m < 111320.0);
  assert(unwrap(geo::within(a,b,111320.0)));
  assert(!unwrap(geo::within(a,b,111319.0)));
  assert(!is_ok(geo::within(a,b,-1.0)));
}
''')
    cli("test", "geotest.nex", "--json")
    if "--postgis" in sys.argv:
        assert os.environ.get("NEX_POSTGRES_DSN")
        cli("run", "geotest.nex", "--quiet")
        print("PostGIS distance and containment passed", flush=True)
    print("SDK generator, type checking, client tests, web emission and geographic bounds passed", flush=True)


@contextmanager
def server(executable, use_web):
    options = ["--auth", "auth.json", "--database", "store.sqlite", "--port", "0", "--workers", "4"]
    if use_web:
        options.extend(["--static", "web-build/dist"])
    child = subprocess.Popen([executable, *options], stdout=subprocess.PIPE, text=True,
                              creationflags=subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0)
    try:
        line = child.stdout.readline()
        match = re.fullmatch(r"NEX server http://127\.0\.0\.1:(\d+)\n", line)
        assert match, line
        yield int(match[1])
    finally:
        if child.poll() is None:
            stop_server(child)
        assert child.wait(timeout=20) == 0


def check_oidc_settings(executable):
    """The default CTest suite needs neither a live issuer nor Docker."""
    doc = json.loads(Path("../sessions/oidc.example.json").read_text(encoding="utf8"))
    config = Path("oidc.json").absolute()
    assets = Path("public").absolute()
    assets.mkdir()
    (assets / "index.html").write_text("test", encoding="utf8")
    secret = Path("secret").absolute()
    secret.write_text("fixture-only", encoding="utf8")
    doc.update(client_secret_file=str(secret), issuer="https://127.0.0.1:1/realms/test")
    options = ["--auth", "auth.json", "--database", "store.sqlite", "--port", "0",
               "--static", str(assets), "--oidc", str(config)]

    def rejected(change, reason="invalid --oidc configuration", extra=()):
        config.write_text(json.dumps({**doc, **change}), encoding="utf8")
        result = subprocess.run([executable, *options, *extra], capture_output=True, text=True, timeout=10)
        assert result.returncode and reason in result.stderr, result.stderr
        assert "fixture-only" not in result.stderr

    rejected({"issuer": "http://127.0.0.1:1/realms/test"})
    rejected({"client_secret_file": str(assets / "index.html")})
    rejected({"read_only_posts": ["/oidc/logout"]})
    rejected({"session_max_seconds": 0})
    rejected({"refresh_before_seconds": 301})
    rejected({"auto_refresh": "false"})
    rejected({"session_store": {"driver": "postgres", "dsn_file": str(secret), "key_file": str(secret)}})
    rejected({"session_store": {"driver": "other"}})
    rejected({}, "exclusive session authentication", ["--cors-origin", "https://other.example"])


def exercise(port, alice, bob):
    def request(endpoint, body, expected, token=alice, method="POST"):
        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
        try:
            headers = {"Content-Type":"application/json", "Connection":"close"}
            if token:
                headers["Authorization"] = "Bearer " + token
            data = body if isinstance(body, str) else json.dumps(body)
            connection.request(method, "/api/" + endpoint, data.encode(), headers)
            response = connection.getresponse()
            content = response.read()
            if expected is None:
                return response.status
            assert response.status == expected, (endpoint, response.status, expected, content[:240])
            return json.loads(content) if expected == 200 else None
        finally:
            connection.close()

    page = dict(index="1", size="10", filter="")
    rows = request("page", page, 200)
    assert rows["total"] == "2", rows
    assert request("session", "", 200, method="GET") == {"actor": "alice"}
    assert request("page", page, 200, bob)["records"] == []
    assert request("page", dict(page, filter="Sam"), 200)["total"] == "1"
    assert len(request("page", dict(page, size="1", index="2"), 200)["records"]) == 1
    request("page", dict(page, size="51"), 400)
    change = dict(actor="alice", operation="one", expected="1", target="demo", value="Approved")
    request("change", change, 401, "")
    request("change", dict(change, actor="bob"), 404, bob)
    request("change", dict(change, target="archive"), 403)
    request("change", dict(change, target="new-record"), 404)
    request("change", dict(change, expected="2"), 409)
    request("change", dict(change, value="Sample"), 422)
    request("change", dict(change, value="x"*81), 422)
    request("change", dict(change, value="x"*4096), 413)
    for invalid in (dict(change, actor="bob"), dict(change, writable=True),
                    dict(change, value=" "), dict(change, expected=1), dict(change, operation=""),
                    '{"target":"archive",' + json.dumps(change)[1:], '{"actor":'):
        request("change", invalid, 400)
    request("change?actor=bob", change, 400)
    request("provision", change, 404)
    assert request("page", page, 200) == rows
    # Fail only the receipt write, after the tentative record update.
    with closing(sqlite3.connect("store.sqlite")) as database:
        database.execute("""CREATE TRIGGER reject_receipt BEFORE INSERT ON nex_kv
                           WHEN NEW.key = 'changes/stopped'
                           BEGIN SELECT RAISE(ABORT, 'fixture'); END""")
        try:
            request("change", dict(change, operation="stopped"), 503)
            assert request("page", page, 200) == rows
        finally:
            database.execute("DROP TRIGGER reject_receipt")
    with ThreadPoolExecutor(max_workers=4) as pool:
        receipts = list(pool.map(lambda _: request("change", change, 200), range(4)))
        assert receipts == [dict(operation="one", target="demo", version="2")]*4, receipts
        request("change", dict(change, value="Other"), 409)
        request("change", dict(change, operation="two"), 409)
        def race(i):
            return request("change", dict(change, expected="2", operation=f"r{i}", value=f"Edit {i}"), None)
        assert sorted(pool.map(race, range(4))) == [200,409,409,409]
    assert request("change", change, 200) == receipts[0]
    check = request("page", dict(page, filter="demo"), 200)
    assert check["records"][0]["version"] == "3"
    print("Authenticated API, ownership, schema, business rules, rollback, replay and concurrent edits passed", flush=True)


def suite():
    generate()
    visual = "--visual" in sys.argv
    if visual:
        run("npm", "ci", "--ignore-scripts", "--no-fund", "--no-audit", cwd="web-build",timeout=300)
        run("npm", "run", "build", cwd="web-build")
    def token(user):
        return json.loads(cli("token", "--user", user, "--auth", "auth.json", "--json"))["token"]
    alice, bob = token("alice"), token("bob")
    setup = json.loads(cli("build", "provision.nex", "-o", str(Path("setup").absolute()), "--json"))["executable"]
    def seed(owner):
        run(setup, env=dict(os.environ, NEX_DATABASE=str(Path("store.sqlite").absolute()),
                            NEX_STORAGE_OWNER=owner))
    seed("alice")
    executable = json.loads(cli("build", "server.nex", "--target", "server", "--profile", "release",
                                 "-o", str(Path("editor").absolute()), "--json"))["executable"]
    check_oidc_settings(executable)
    with server(executable, False) as port:
        exercise(port, alice, bob)
    if visual:
        # Neither the winning concurrent writer nor a previous screenshot run
        # should change the starting state for a visual comparison.
        output = Path(sys.argv[sys.argv.index("--visual")+1])
        assert output.is_absolute()
        baseline = []
        if "--baseline" in sys.argv:
            baseline = [Path(sys.argv[sys.argv.index("--baseline")+1])]
            assert baseline[0].is_absolute()
        for owner, dest in (("browser", output), ("repeat", output.with_name(output.name+"-repeat"))):
            seed(owner)
            bearer = token(owner)
            with server(executable, True) as port:
                print(run("node", "visual.mjs", "web-build", f"http://127.0.0.1:{port}", dest, *baseline,
                          env=dict(os.environ, NEX_UI_TOKEN=bearer)))
            baseline = [output]


if __name__ == "__main__":
    original = Path.cwd()
    with tempfile.TemporaryDirectory(prefix="nex-ui-") as root:
        try:
            os.chdir(root)
            suite()
        finally:
            os.chdir(original)
