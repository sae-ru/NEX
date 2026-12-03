"""Installed implementation of nex sample. Build the physical project once."""
import json
import os
from pathlib import Path, PureWindowsPath
import subprocess
import sys
import tempfile


def fixture_path(name):
    path = Path(name)
    windows = PureWindowsPath(name)
    if (not path.parts or path.is_absolute() or windows.anchor or "\\" in name
            or ":" in name or "\x00" in name or ".." in path.parts):
        raise ValueError("use a relative fixture filename with forward slashes: " + repr(name))
    return path


def read_cases(stream):
    cases = json.load(stream)
    if not isinstance(cases, list) or not cases:
        raise ValueError('expected a nonempty JSON array of ["input text","expected text"] pairs')
    for i, pair in enumerate(cases, 1):
        if not isinstance(pair, list) or len(pair) != 2 or not all(isinstance(s, str) for s in pair):
            raise ValueError(f"example {i}: expected two UTF-8 strings")
    return [(source.encode("utf-8"), expected.encode("utf-8")) for source, expected in cases]


def diagnostic(raw):
    text = raw.decode("utf-8", errors="replace").strip()
    try:
        error = json.loads(text)
        if isinstance(error, dict) and "message" in error:
            location = ""
            if error.get("file"):
                location = f"{error['file']}:{error.get('line', 1)}:{error.get('column', 1)}: "
            return f"{location}{error.get('code', 'build')}: {error['message']}"[:650]
    except ValueError:
        pass
    return text[:650]


def check_case(root, executable, input_name, output_name, source, expected):
    infile, outfile = root / input_name, root / output_name
    infile.parent.mkdir(parents=True, exist_ok=True)
    outfile.parent.mkdir(parents=True, exist_ok=True)
    infile.write_bytes(source)
    if outfile.exists():
        raise ValueError("input and output resolve to the same filesystem entry")
    env = dict(os.environ, NEX_FILES_ROOT=str(root), NEX_FILES_WRITE="1")
    with tempfile.TemporaryFile() as log:
        try:
            run = subprocess.run([executable], cwd=root, env=env, stdin=subprocess.DEVNULL,
                                 stdout=log, stderr=subprocess.STDOUT, timeout=30)
        except subprocess.TimeoutExpired:
            raise ValueError("program exceeded 30 seconds") from None
        if run.returncode:
            log.seek(0)
            raise ValueError(f"program exited {run.returncode}: {diagnostic(log.read(2048))}")
    if not outfile.is_file() or outfile.is_symlink():
        raise ValueError(f"missing regular output file {output_name}")
    with outfile.open("rb") as stream:
        actual = stream.read(len(expected) + 48)
    if actual != expected:
        at = next((i for i, (a, b) in enumerate(zip(actual, expected)) if a != b),
                  min(len(actual), len(expected)))
        raise ValueError(f"{output_name} at byte {at}: expected {expected[at:at+48]!r}, got {actual[at:at+48]!r}")


def main(compiler, input_path, output_path, entry, mode):
    result = {"schema": "nex.sample/1", "ok": False, "passed": 0}
    try:
        source_path, expected_path = fixture_path(input_path), fixture_path(output_path)
        if (source_path == expected_path or source_path in expected_path.parents
                or expected_path in source_path.parents):
            raise ValueError("input and output must be distinct files")
        cases = read_cases(sys.stdin)
        build = subprocess.run([compiler, "build", *([entry] if entry else []), "--profile", "release", "--json"],
                               stdin=subprocess.DEVNULL, capture_output=True)
        if build.returncode:
            raise ValueError("build failed: " + diagnostic(build.stdout or build.stderr))
        artifact = json.loads(build.stdout)
        if not artifact["host_compatible"] or artifact["kind"] != "executable":
            raise ValueError("sample requires a host-native executable")
        executable = Path(artifact["executable"]).resolve(strict=True)
        with tempfile.TemporaryDirectory(prefix="nex-sample-") as temp:
            for i, (source, expected) in enumerate(cases, 1):
                result["case"] = i
                root = Path(temp).resolve() / str(i)
                root.mkdir()
                check_case(root, executable, source_path, expected_path, source, expected)
                result["passed"] = i
        del result["case"]
        result["ok"] = True
    except (OSError, ValueError, KeyError) as error:
        result["message"] = str(error)
    if mode == "json":
        print(json.dumps(result, ensure_ascii=True, separators=(",", ":")))
    elif result["ok"]:
        print(f"PASS {result['passed']}")
    else:
        prefix = f"example {result['case']}: " if "case" in result else ""
        print(prefix + result["message"], file=sys.stderr)
    return 0 if result["ok"] else 1


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
