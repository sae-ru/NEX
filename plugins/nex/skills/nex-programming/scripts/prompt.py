"""Render the task before an agent starts. No project files are created here."""
import contextlib
import io
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys

# The SDK invokes this packaged sibling with isolated Python (-I).
sys.path.insert(0, str(Path(__file__).resolve().parent))
import api


def local_file(project_root, name):
    path = Path(name)
    if path.is_absolute() or not path.parts or '..' in path.parts:
        raise ValueError(f"expected a project-relative file: {name!r}")
    resolved = (project_root / path).resolve()
    if not resolved.is_relative_to(project_root) or not resolved.is_file():
        raise ValueError(f"expected a file inside this project: {name!r}")
    return resolved


def bounded(path, limit):
    with path.open("rb") as stream:
        data = stream.read(limit + 1)
    return data.decode("utf-8") if len(data) <= limit else None


def render(compiler, task, input_name, output_name, selectors):
    if not task.strip():
        raise ValueError("provide a task as an argument or on stdin")
    if bool(input_name) != bool(output_name):
        raise ValueError("provide both file paths")
    if not all(isinstance(s, str) and s for s in selectors):
        raise ValueError("expected SDK operation selectors")
    project_root = Path.cwd().resolve()
    manifest = project_root / "nex.json"
    new = not os.path.lexists(manifest)
    if new:
        if any(p.name != ".git" for p in project_root.iterdir()):
            raise ValueError("run in an empty project directory or beside nex.json")
        entry = "src/main.nex"
        source = ""
        context = ["New native NEX project. Initialize in the first editing call."]
    else:
        raw = bounded(local_file(project_root, "nex.json"), 65536)
        if raw is None:
            raise ValueError("nex.json exceeds 64 KiB")
        project = json.loads(raw)
        if not isinstance(project, dict) or not isinstance(project.get("entry"), str):
            raise ValueError("expected an entry path in nex.json")
        entry = project["entry"]
        source = bounded(local_file(project_root, entry), 6144)
        context = [f"Project language {project.get('language', 'SDK default')}. Entry: {entry}"]
        if source is not None:
            context.append(f"Current {entry}\n{source}")
        else:
            context.append("Entry exceeds 6 KiB. Inspect the affected symbol with nex context --kind brief before editing.")
        launcher_path = project_root / "run"
        if launcher_path.is_file() and launcher_path.resolve().is_relative_to(project_root):
            with launcher_path.open("rb") as stream:
                launcher = stream.read(2049)
            if len(launcher) <= 2048 and launcher.startswith(b"#!"):
                context.append("./run\n" + launcher.decode("utf-8", errors="replace"))

    if selectors:
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            if api.lookup(compiler, selectors, start=True, show_commands=False):
                raise ValueError("invalid SDK operation selector")
        signatures = buf.getvalue().strip()
        if len(signatures.encode()) > 6144:
            raise ValueError("selected signatures exceed 6 KiB; select module.member operations")
        context.append(signatures)
    selected = shutil.which("nex")
    nex = "nex" if selected and os.path.samefile(selected, compiler) else compiler
    cmd = lambda *words: api.shell_command([nex, *words])
    windows = os.name == "nt"
    first = []
    if not windows:
        first.append("set -e")
    if new:
        first.append(cmd("init", ".", "--quiet"))
        if windows:
            first.append("if ($LASTEXITCODE) { exit $LASTEXITCODE }")
    if source is None:
        first.append("# Apply a targeted edit to the inspected function.")
    elif windows:
        first.extend(["$source = @'", "// Fill in the complete NEX source here.", "'@",
                      "[IO.File]::WriteAllText((Join-Path $PWD " + api.shell_command([entry])[2:] + "), $source, [Text.UTF8Encoding]::new($false))"])
    else:
        first.extend(["cat > " + shlex.quote(entry) + " <<'NEX_SOURCE'", "// Fill in the complete NEX source here.", "NEX_SOURCE"])
    if new and not windows and "./run" in task:
        grant = 'export NEX_FILES_ROOT="$PWD" NEX_FILES_WRITE=1\n' if input_name else ''
        first.extend(["cat > run <<'NEX_RUN'", "#!/bin/sh", grant + "exec " + cmd("run", "--quiet"),
                      "NEX_RUN", "chmod +x run"])
    if input_name:
        check = cmd("sample", "--input", input_name, "--output", output_name)
        example = '[["input text","expected output"]]'
        if windows:
            first.extend(["$OutputEncoding = [Text.UTF8Encoding]::new($false)", "@'", example, "'@ | " + check,
                          "exit $LASTEXITCODE"])
        else:
            first.extend([check + " <<'NEX_CASES'", example, "NEX_CASES"])
    else:
        first.append(cmd("test", "--json"))
        if windows:
            first.append("exit $LASTEXITCODE")
    if source is not None:
        context.append("First tool call: execute the filled-in template below. All entry source and command syntax needed to start are already in this message. Skip pwd, ls, cat of the entry/launcher and CLI help. Inspect further only for a missing dependency or a failed check.")
    context.append("Fill the shell template with the requested change and your real tests. Use one tool call for the edit and check; allow 30 s or more initially and on any wait. Run any additional acceptance checks the task requires.")
    if new:
        index = api.sdk_json(compiler, "describe", "--kind", "index")
        if "source_syntax" in index["fields"]:
            context.append("Start with module app; use inferred locals (var n = 0;), for item in values { ... }, "
                           "named fields and immutable updates (value with { field: next }). "
                           "Read results on every path. Use discard: expr; only for intentional discards. "
                           "Check syntax with " + cmd("describe", "--field", "source_syntax", "--json"))
        else:
            context.append("Start with module app; type each local, e.g. var n: i64 = 0;. Exit while loops via the condition or return.")
    context.append("\n".join(first))
    return task.rstrip() + "\n\n--- Native NEX project context ---\n" + "\n\n".join(context)


def main(compiler, mode, task, input_name, output_name, *selectors):
    try:
        if not task and not sys.stdin.isatty():
            task = sys.stdin.read(65537)
        if len(task.encode()) > 65536:
            raise ValueError("task exceeds 64 KiB")
        prompt = render(compiler, task, input_name, output_name, selectors)
    except (OSError, ValueError, KeyError, subprocess.TimeoutExpired) as error:
        if mode == "json":
            print(json.dumps({"ok": False, "message": str(error)}))
        else:
            print(str(error), file=sys.stderr)
        return 1
    print(json.dumps({"schema": "nex.prompt/1", "ok": True, "prompt": prompt}, ensure_ascii=False)
          if mode == "json" else prompt)
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
