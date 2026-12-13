"""Pair fresh Codex sessions using manual discovery and SDK 2.1 package search."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import sys
import subprocess
import tempfile
import time


TASKS = [
    ("crc", "Compute the standard CRC32 checksum of input.", "i64", "nex_zlib", "crc32",
     [("", "0"), ("123456789", "3421780262"), ("abc", "891568578")]),
    ("sha", "Compute the lowercase hexadecimal SHA-256 digest of input.", "str", "nex_crypto", "sha256_hex",
     [(s, json.dumps(hashlib.sha256(s.encode()).hexdigest())) for s in ("", "NEX", "abc")]),
    ("url", "Percent-encode input as a single URL component using uppercase escapes.", "str", "nex_curl", "url_escape",
     [("a/b c", '"a%2Fb%20c"'), ("A&?%", '"A%26%3F%25"'), ("", '""')])
]
INSTRUCTIONS = """Produce one NEX 0.30 source file, starting with module answer; followed by the required import and one
pub server fn solve(input: bytes) -> {returns} !{{ffi}} {{ ... }}
{task} Use the existing native package function, not an implementation from scratch.
NEX import syntax is import "PACKAGE/FILE.nex" as lib; and calls are lib::function(...).
Use at most three shell commands to discover the exact import and signature. Do not scan binaries.
{method}
Use only this working directory and its ./nex launcher. Do not access other files, network, history,
other tasks, or any credentials. This is a read-only evaluation. Do not edit files, run code or test.
Return just the complete file as plain text. An independent harness will compile it and test unseen inputs.
"""
METHODS = {"manual": "Inspect nex.json and the relevant vendor/*/bindings.nex. Do not use nex find.",
           "find": 'Run ./nex find "short operation name" --limit 1. Read other files only if needed.'}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def strip_fence(text):
    return re.sub(r"^```(?:nex)?\s*|\s*```$", "", text.strip()).strip() + "\n"


def cli(nex, cwd, *args):
    output = subprocess.check_output([nex, *args, "--json"], cwd=cwd, timeout=60)
    return json.loads(output)


def grade(nex, cwd, source, task):
    _, _, _, package, symbol, cases = task
    if (not source.startswith("module answer;") or len(source.encode()) > 4096
            or source.count("import ") != 1 or f'"{package}/bindings.nex"' not in source
            or not re.search(r"::" + symbol + r"\s*\(", source)
            or re.search(r"\b(test|extern|foreign)\b|!\s*\{[^}]*,", source)):
        return False, "Use just the requested native binding and one solve function."
    assertions = [f"  assert(solve(utf8_bytes({json.dumps(s)})) == {v});" for s, v in cases]
    program = source + "\nserver test fn check_answer() -> unit !{ffi} {\n" + "\n".join(assertions) + "\n}\n"
    (cwd / "answer.nex").write_text(program, encoding="utf8")
    host = cli(nex, cwd, "dep", "host", package)["host"]["file"]
    checked = subprocess.run([nex, "test", "--foreign", host], cwd=cwd, capture_output=True,
                             encoding="utf8", timeout=150)
    return checked.returncode == 0, (checked.stderr or checked.stdout)[:380]


def trial(args, task, arm, attempt, feedback):
    name, operation, returns, *_ = task
    run_id = f"{name}-{arm}-{attempt}"
    log = args.out / (run_id + ".jsonl")
    started = time.monotonic()
    with tempfile.TemporaryDirectory(prefix="package-trial-") as scratch:
        root = Path(scratch)
        launcher = root / "nex"
        launcher.write_text("#!/bin/sh\nexport NEX_PYTHON=" + shlex.quote(sys.executable) +
                            "\nexec " + shlex.quote(str(args.nex)) + ' "$@"\n', encoding="utf8")
        launcher.chmod(0o700)
        (root / "nex.json").write_text('{"schema":"nex.project/1","entry":"answer.nex","language":"0.30"}\n')
        (root / "answer.nex").write_text("module answer;\n")
        for package in sorted(args.registry.glob("*/1.0.0.json")):
            if json.loads(package.read_bytes())["manifest"].get("native"):
                cli(args.nex, root, "dep", "add", package.parent.name + "@1.0.0", "--registry", args.registry)
        prompt = INSTRUCTIONS.format(returns=returns, task=operation, method=METHODS[arm]) + feedback
        command = ["codex", "--no-daemon", "-a", "never", "exec", "--ignore-user-config", "--ephemeral",
                   "--skip-git-repo-check", "-s", "read-only", "-m", args.model, "-c", 'forced_login_method="chatgpt"',
                   "-c", 'model_reasoning_effort="low"', "-c", 'web_search="disabled"', "--disable", "apps",
                   "--disable", "plugins", "--disable", "multi_agent", "--json", "-"]
        with log.open("xb") as stream, log.with_suffix(".stderr").open("xb") as error:
            result = subprocess.run(command, input=prompt.encode(), cwd=root, stdout=stream, stderr=error, timeout=300)
        events = [json.loads(line) for line in log.read_bytes().splitlines()]
        usage = [e["usage"] for e in events if e["type"] == "turn.completed"]
        if result.returncode or len(usage) != 1 or any(e["type"] == "turn.failed" for e in events):
            raise RuntimeError(f"no complete usage for {run_id}, retain raw log and stop")
        raw = usage[0]
        inp, cached, output = (raw[k] for k in ("input_tokens", "cached_input_tokens", "output_tokens"))
        items = [e["item"] for e in events if e["type"] == "item.completed"]
        messages = [i["text"] for i in items if i["type"] == "agent_message"]
        source = strip_fence(messages[-1] if messages else "")
        log.with_suffix(".nex").write_text(source, encoding="utf8")
        accepted, reason = grade(args.nex, root, source, task)
        commands = [i for i in items if i["type"] == "command_execution"]
        looked_up = any("./nex find " in i["command"] and i.get("exit_code") == 0 for i in commands)
        if looked_up != (arm == "find"):
            accepted, reason = False, "Follow the assigned discovery method."
        log.with_suffix(".verification").write_text(reason, encoding="utf8")
        row = dict(task=name, mode=arm, attempt=attempt, accepted=accepted, input=inp, cached_input=cached,
                   output=output, total=inp+output, uncached_plus_output=inp-cached+output,
                   commands=len(commands), find_succeeded=looked_up, seconds=round(time.monotonic()-started, 2),
                   log_sha256=sha(log.read_bytes()), source_sha256=sha(source.encode()))
        print(json.dumps(row), flush=True)
        return row, "\nPrevious answer:\n" + source + "\nAcceptance feedback:\n" + reason


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--nex", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--model", required=True)
    args = parser.parse_args()
    args.nex = args.nex.resolve(strict=True)
    args.registry = args.nex.parents[1] / "share/nex/registry"
    args.out.mkdir(parents=True, exist_ok=False)
    report = dict(model=args.model, effort="low", sdk_sha256=sha(args.nex.read_bytes()),
                  codex=subprocess.check_output(["codex", "--version"], text=True).strip(), trials=[])
    for index, task in enumerate(TASKS):
        for arm in (("manual", "find") if index % 2 == 0 else ("find", "manual")):
            feedback = ""
            for attempt in (1, 2):
                row, feedback = trial(args, task, arm, attempt, feedback)
                report["trials"].append(row)
                (args.out / "results.json").write_text(json.dumps(report, indent=2) + "\n")
                if row["accepted"]:
                    break


if __name__ == "__main__":
    main()
