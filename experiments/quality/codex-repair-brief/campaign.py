"""Paired trials for the automatic repair context of a failing NEX test."""
import argparse
from datetime import datetime, timezone
import difflib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "codex-multimodule"))
import run as prior
import deep
import empty_input
import contract

pilot = prior.pilot
CASES = {"deep": deep, "empty": empty_input, "contract": contract}
ORDER = (
    (("deep", "plain"), ("deep", "brief"), ("empty", "brief"), ("empty", "plain"),
     ("contract", "plain"), ("contract", "brief")),
    (("contract", "brief"), ("contract", "plain"), ("empty", "plain"), ("empty", "brief"),
     ("deep", "brief"), ("deep", "plain")),
)
TIMEOUT = 300
ENTRY = "entry.nex"
PROMPT = """Repair the failing test in this NEX 0.30 application. Find the cause, fix
production code and run ./nex test entry.nex --json. The README describes the
public contract. Preserve its interfaces and do not change tests, manifest,
README or launcher. Use only this checkout and its public SDK commands. Do not
consult other projects, previous trials or the internet. Briefly report the
repair and verification. The initial SDK failure follows.
"""


def json_bytes(obj):
    return json.dumps(obj, ensure_ascii=False, separators=(",", ":"), sort_keys=True).encode()


def public_files(case, nex):
    return {"README.md": case.README, ENTRY: case.VISIBLE,
            "nex.json": '{"schema":"nex.project/1","language":"0.30","entry":"entry.nex"}\n',
            "nex": "#!/bin/sh\nexec " + shlex.quote(str(nex)) + ' "$@"\n'}


def create(root, case, nex):
    for name, content in {**case.SOURCES, **public_files(case, nex)}.items():
        (root / name).write_text(content, encoding="utf-8")
    (root / "nex").chmod(0o700)


def test_symbol(source, name):
    module = re.search(r"(?m)^\s*module\s+([\w:]+)\s*;", source)
    if not module:
        raise ValueError("Missing module for " + name)
    return module[1] + "::" + name


def diagnose(root, nex):
    _, failure = prior.run_json([nex, "test", ENTRY, "--json"], root, False)
    if failure.get("code") != "E_ASSERT" or not failure.get("test_failure", {}).get("comparison"):
        raise ValueError("Expected a real assertion with comparison: " + str(failure)[:350])
    return failure


def function_brief(root, nex, symbol):
    _, brief = prior.run_json([nex, "context", ENTRY, "--kind", "brief", "--symbol", symbol, "--json"], root, True)
    if brief.get("schema") != "nex.function-brief/1" or brief["symbol"] != symbol:
        raise ValueError("Unexpected function context")
    return brief


def callee_name(signature):
    match = re.search(r"\bfn ([^ (<]+)", signature)
    return match[1] if match else None


def repair_context(root, nex, failure):
    # Never consult an oracle, module filename, known solution, or fixture metadata.
    test = function_brief(root, nex, failure["test_failure"]["symbol"])
    names = [callee_name(s) for s in test["callees"] if s.startswith("pub ")]
    target = next((name for name in names if name), None)
    body = function_brief(root, nex, target) if target else test
    context = {k: body[k] for k in ("symbol", "file", "line", "source", "source_truncated",
                                     "callees", "callees_truncated")}
    context["inspect"] = [["./nex", "context", ENTRY, "--kind", "brief", "--symbol", name, "--json"]
                          for name in filter(None, map(callee_name, body["callees"][:3]))]
    return context


def verify(root, case, nex):
    with tempfile.TemporaryDirectory(prefix="brief-verifier-") as temp:
        clean = Path(temp)
        create(clean, case, nex)
        for name in public_files(case, nex):
            p = root / name
            if p.is_symlink() or not p.is_file() or p.stat().st_size != (clean/name).stat().st_size or p.read_bytes() != (clean/name).read_bytes():
                return {"ok": False, "reason": "protected file changed", "file": name}, ""
        changed, patch = [], []
        for name, source in case.SOURCES.items():
            p = root / name
            if p.is_symlink() or not p.is_file() or p.stat().st_size > 65536:
                return {"ok": False, "reason": "invalid source", "file": name}, ""
            data = p.read_bytes()
            if data != source.encode():
                changed.append(name)
                patch.extend(difflib.unified_diff(source.splitlines(True), data.decode(errors="replace").splitlines(True),
                                                  fromfile="a/"+name, tofile="b/"+name))
            (clean/name).write_bytes(data)
        (clean/"hidden.nex").write_text(case.HIDDEN, encoding="utf-8")
        checks = {key: prior.fixture.check(nex, clean, file, test_symbol(src, name))
                  for key, file, src, name in (("visible", ENTRY, case.VISIBLE, "regression"),
                                               ("hidden", "hidden.nex", case.HIDDEN, "acceptance"))}
        return {"ok": all(c["ok"] for c in checks.values()), "checks": checks,
                "changed": changed, "held_out": case.HELD_OUT}, "".join(patch)


def controls(case, nex):
    with tempfile.TemporaryDirectory(prefix="brief-control-") as temp:
        root = Path(temp)
        create(root, case, nex)
        failure = diagnose(root, nex)
        context = repair_context(root, nex, failure)
        if context["file"] not in case.SOURCES:
            raise ValueError("The diagnostic must resolve to application code")
        before, _ = verify(root, case, nex)
        for name, data in case.FIXED.items():
            (root/name).write_text(data)
        after, _ = verify(root, case, nex)
        if any(c.get("code") != "E_ASSERT" for c in before["checks"].values()) or not after["ok"]:
            raise ValueError("Fixture control failed: " + str((before, after)))
        return {"comparison": failure["test_failure"]["comparison"], "starter": before,
                "fixed": after, "selected": context["symbol"], "selected_file": context["file"]}


def trial(dest, block, position, task, arm, cli, nex, env):
    dest.mkdir()
    case = CASES[task]
    with tempfile.TemporaryDirectory(prefix="nex-project-") as directory:
        root = Path(directory)
        create(root, case, nex)
        record = {"block": block, "position": position, "task": task, "arm": arm,
                  "started_utc": datetime.now(timezone.utc).isoformat(), "starter_sha256": prior.project_hash(root)}
        pilot.save(dest/"start.json", record)
        start = time.monotonic()
        failure = diagnose(root, nex)
        diag = json_bytes(failure)
        prompt = PROMPT.encode() + diag
        brief = b""
        if arm == "brief":
            brief = json_bytes(repair_context(root, nex, failure))
            prompt += b"\nSDK repair context:\n" + brief
        prepared = time.monotonic()
        (dest/"prompt.txt").write_bytes(prompt)
        raw = dest/"raw.jsonl"
        timed_out = False
        with raw.open("xb") as stdout, (dest/"stderr.log").open("xb") as stderr:
            agent_start = time.monotonic()
            proc = subprocess.Popen([cli,*prior.POLICY,"-C",str(root),"-"], cwd=root, env=env, stdin=subprocess.PIPE,
                                    stdout=stdout, stderr=stderr, start_new_session=True)
            try:
                proc.communicate(prompt, timeout=TIMEOUT)
            except subprocess.TimeoutExpired:
                timed_out = True
                pilot.stop(proc)
            except BaseException:
                pilot.stop(proc)
                raise
        agent_done = time.monotonic()
        verified, patch = verify(root, case, nex)
        finished = time.monotonic()
        usage = pilot.metering(raw)
        accepted = bool(verified["ok"] and proc.returncode == 0 and not timed_out
                        and usage["events"].get("turn.completed") == 1 and not usage["events"].get("turn.failed"))
        (dest/"candidate.patch").write_text(patch, encoding="utf-8")
        record.update(usage, accepted=accepted, acceptance=verified, exit_code=proc.returncode, timed_out=timed_out,
                      packet_seconds=round(prepared-start,3), agent_seconds=round(agent_done-agent_start,3),
                      end_to_end_seconds=round(finished-start,3), raw_sha256=pilot.digest(raw),
                      patch_sha256=pilot.sha(patch.encode()), diagnostic_sha256=pilot.sha(diag),
                      prompt_sha256=pilot.sha(prompt), context_bytes=len(brief),
                      context_sha256=pilot.sha(brief) if brief else None)
        pilot.save(dest/"result.json", record)
        print(block, position, task, arm, accepted, record["end_to_end_seconds"], usage["usage"], flush=True)
        if not usage["events"].get("turn.completed") and not usage["items_completed"]:
            raise RuntimeError("Model service did not start work. Inspect the recorded trial.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nex", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--controls-only", action="store_true")
    args = parser.parse_args()
    os.umask(0o077)
    nex = args.nex.resolve(strict=True)
    out = args.out.resolve()
    if out.is_relative_to(prior.ROOT) and subprocess.run(
            ["git", "check-ignore", "-q", "--", str(out/"raw.jsonl")], cwd=prior.ROOT).returncode:
        parser.error("use a fresh ignored directory")
    out.mkdir(parents=True, exist_ok=False)
    sdk_hash = pilot.digest(nex)
    checked = {name: controls(case, nex) for name, case in CASES.items()}
    pilot.save(out/"controls.json", checked)
    print("All starter and reference controls passed.", flush=True)
    if args.controls_only:
        return
    cli = shutil.which("codex")
    env = {k: os.environ[k] for k in ("HOME","PATH","TMPDIR","LANG","LC_ALL","USER","SHELL","LOGNAME","SYSTEMROOT") if k in os.environ}
    env["NO_COLOR"] = "1"
    login = subprocess.run([cli,"login","status"], env=env, capture_output=True, text=True, timeout=15)
    if login.returncode or "Logged in using ChatGPT" not in login.stdout+login.stderr:
        parser.error("Codex ChatGPT login required")
    paths = [Path(__file__), HERE/"README.md", Path(prior.__file__), Path(pilot.__file__), Path(prior.fixture.__file__),
             *(Path(c.__file__) for c in CASES.values())]
    protocol = {"source_base": subprocess.check_output(["git","rev-parse","HEAD"], cwd=prior.ROOT, text=True).strip(),
                "source_hashes": {str(p.relative_to(prior.ROOT)): pilot.digest(p) for p in paths},
                "sdk_sha256": sdk_hash, "model": prior.MODEL, "policy": prior.POLICY, "timeout": TIMEOUT,
                "cli_version": subprocess.check_output([cli,"--version"], text=True, env=env).strip(),
                "cli_sha256": pilot.digest(cli), "order": ORDER, "prompt": PROMPT, "min_speedup": 0.15}
    pilot.save(out/"protocol.json", protocol)
    for block, order in enumerate(ORDER, 1):
        for position, (task, arm) in enumerate(order, 1):
            trial(out/f"b{block}-{position}-{task}-{arm}", block, position, task, arm, cli, nex, env)
    if pilot.digest(nex) != sdk_hash:
        raise RuntimeError("SDK changed during trials")


if __name__ == "__main__":
    main()
