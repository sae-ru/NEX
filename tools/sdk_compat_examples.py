"""Execute the published 0.30 SDK example corpus against two compiler installations."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


# Reviewed entry points from the published examples. Named checks belong to the
# application, so adding an unrelated test to an installed library is compatible.
# Java FIFO and the insertion-ordered map first appeared after the 0.280.1 distribution.
PROGRAMS = {
    "insertion-ordered-map": {
        "main.nex": ("east\nwest\n", ("insertion_order_example::reinsertion_appends",)),
    },
    "hash-containers": {
        "main.nex": ("hash-containers-ok\n", ("hash_inventory::retained_values",)),
        "tasks.nex": ("42\n", ("hash_tasks::snapshots_across_tasks",)),
    },
    "java-circular-fifo": {
        "main.nex": ("java-circular-fifo-ok\n", ("java_circular_fifo_example::overwrite_and_iterator_alias",)),
    },
    "java-long": {"main.nex": ("java-long-ok\n", ("java_long_example::exact_long_wrap",))},
    "native-host-session": {"app/main.nex": ("42\n", ())},
    "persistent-ui": {"main.nex": ("41\n42\n43\n", ("persistent_ui::shared_state_after_suspension",))},
    "reference-provider-debugging": {"app/main.nex": ("42\n", ())},
    "reference-task-profiling": {"app/main.nex": ("42\n", ())},
    "reference-task-providers": {"app/main.nex": ("42\n", ("provider_app::aliases",))},
    "references": {
        "main.nex": ("42\n", ("references::aliases_and_captures",)),
        "tasks.nex": ("42\n", ("reference_tasks::shared_background_counter",)),
    },
    "sequence-containers": {
        "main.nex": ("sequence-containers-ok\n", ("work_containers::retained_versions",)),
        "tasks.nex": ("42\n", ("task_containers::snapshots_across_tasks",)),
    },
    "source-syntax": {"main.nex": ("1485\n", ("transfers::totals",))},
}
# Most published examples have a unit main. Check integer results separately
# from process exit codes, since a missing result is not a successful i64 main.
I64_MAIN_RESULTS = {("source-syntax", "main.nex"): 0}
WORKBOARD = {
    "client.nex": ("web", ("workboard::client_app::persistent_requests_and_worker_values",)),
    "server.nex": ("native", ("workboard::server_app::principal_export_names",)),
    "model.nex": ("native", ("workboard::model::snapshot_contract", "workboard::model::Unicode_summary")),
}
TEST_PROJECTS = {
    "workboard": WORKBOARD,
    "web-bindings": {"main.nex": ("web", ("web_bindings::binding_event_changes_state",))},
}
SERVER_PROJECTS = {"http-files": "main.nex"}
SOURCE_PROJECTS = dict.fromkeys((
    "bytes-construction", "bytes-construction/effects", "bytes-construction/tasks",
    "containers", "exception-filters", "exceptions", "finally", "gpu-scalar", "java-int",
    "learn/contracts", "learn/cpu-map", "learn/hello", "learn/modules", "learn/tasks",
    "learn/text-bytes", "learn/traits", "learn/typed-errors", "learn/values",
    "list-construction", "list-construction/effects", "list-construction/tasks", "models",
    "operation-patches", "ordered-containers", "runtime-contracts", "runtime-generic-contracts",
    "runtime-loop-contracts", "runtime-value-contracts", "source-contracts", "stdlib",
    "task-streams", "tasks", "text-construction", "text-construction/effects",
    "text-construction/tasks", "traits", "type-patches", "verification", "windows-host",
), "main.nex") | {
    "ffi/project": "app/main.nex", "llm-quick": "src/main.nex", "native-libraries": "app/main.nex",
    "project-build": "app/main.nex", "project-tasks": "app/main.nex", "server-debug": "service/main.nex",
    "server-workload": "api/main.nex", "task-write-providers": "app/main.nex",
    "tic-tac-toe": "src/main.nex", "traits/api": "service.nex",
}


PUBLISHED_02801 = (set(PROGRAMS) - {"java-circular-fifo", "insertion-ordered-map", "source-syntax"}) | {"workboard"}
LOCKED_PROJECTS = {"hash-containers", "sequence-containers", "java-long",
                   "insertion-ordered-map", "java-circular-fifo"}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def invoke(nex, project, *args, expected_error=None, runtime_cache=None):
    env = os.environ.copy()
    env.pop("NEX_RESOURCE_DIR", None)
    if runtime_cache is not None:
        env["NEX_RUNTIME_CACHE_DIR"] = str(runtime_cache)
    proc = subprocess.run([str(nex), *args, "--json"], cwd=project, env=env,
                          capture_output=True, timeout=300)
    if proc.returncode and expected_error is None:
        message = (proc.stdout + proc.stderr).decode("utf-8", "replace")[:1500]
        raise ValueError(f"{project.name}: {' '.join(args)} exited {proc.returncode}: {message}")
    report = json.loads(proc.stdout)
    if expected_error is not None:
        if (proc.returncode <= 0 or report.get("ok") is not False
                or report.get("code") != expected_error):
            raise ValueError(f"{project.name}: expected {expected_error} from {args[0]}, got {report.get('code')}")
        return report
    if report.get("ok") is not True:
        raise ValueError(f"{project.name}: {' '.join(args)} did not return a positive report")
    return report


def check_lock(nex, project, entry, sha, scratch):
    original = project / "nex.lock.json"
    if not original.is_file():
        raise ValueError(f"{project.name}: the SDK changed the published dependency lock")
    contents = original.read_bytes()
    if digest(contents) != sha:
        raise ValueError(f"{project.name}: the SDK changed the published dependency lock")
    lock = json.loads(contents)
    deps = lock.get("dependencies")
    if lock.get("schema") != "nex.lock/1" or lock.get("language") != "0.30" or not isinstance(deps, dict):
        raise ValueError(f"{project.name}: invalid published dependency lock")
    result = {"sha256": sha, "dependencies": sorted(deps)}
    if not deps:
        if project.name in LOCKED_PROJECTS:
            raise ValueError(f"{project.name}: published example lost its dependency pins")
        return result
    # Check a stale but well-formed lock in a separate source copy. A project
    # may carry pins for several entry points, so change every dependency hash.
    for pin in deps.values():
        value = pin["source_hash"]
        if not re.fullmatch(r"[a-f0-9]{64}", value):
            raise ValueError(f"{project.name}: invalid source hash in dependency lock")
        pin["source_hash"] = ("1" if value[0] == "0" else "0") + value[1:]
    shutil.copytree(project, scratch, ignore=shutil.ignore_patterns(".nex", "node_modules", ".build"))
    stale = scratch / original.name
    body = json.dumps(lock, sort_keys=True).encode("utf-8")
    stale.write_bytes(body)
    error = invoke(nex, scratch, "check", entry, expected_error="E_LOCK")
    if not stale.is_file() or stale.read_bytes() != body:
        raise ValueError(f"{project.name}: check rewrote the stale lock")
    return {**result, "stale_lock_error": error["code"], "stale_lock_sha256": digest(body)}


def named_tests(nex, project, entry, backend, names, build_dir, runtime_cache):
    records = []
    for name in names:
        options = ["--target", "web"] if backend == "web" else []
        result = invoke(nex, project, "test", entry, "--symbol", name, "--build-directory",
                        str(build_dir), *options, runtime_cache=runtime_cache)
        rows = result["tests"]
        if (len(rows) != 1 or rows[0].get("name") != name or rows[0].get("ok") is not True
                or rows[0].get("native") is not (backend == "native")
                or rows[0].get("web") is not (backend == "web")):
            raise ValueError(f"{entry}: missing reference/{backend} agreement for {name}")
        records.append({"name": name, "backend": backend, "reference_agreement": True})
    return records


def check_entry(nex, project, entry):
    revision = invoke(nex, project, "check", entry).get("revision")
    if not isinstance(revision, str) or len(revision) != 64:
        raise ValueError(f"No checked revision for {entry}")
    return revision


def observe(nex, project, name, build_dir, runtime_cache, examples):
    entries = []
    if name in TEST_PROJECTS:
        for entry, (backend, tests) in TEST_PROJECTS[name].items():
            entries.append({"entry": entry, "revision": check_entry(nex, project, entry),
                            "tests": named_tests(nex, project, entry, backend, tests, build_dir, runtime_cache)})
    elif name in SERVER_PROJECTS:
        entry = SERVER_PROJECTS[name]
        revision = check_entry(nex, project, entry)
        build = ("build", entry, "--target", "server", "--profile", "release", "--build-directory", str(build_dir))
        if sys.platform == "win32" and name == "http-files":
            error = invoke(nex, project, *build, expected_error="E_TARGET", runtime_cache=runtime_cache)
            if error.get("message") != "native HTTP file handlers currently require Linux or macOS":
                raise ValueError(f"{name}/{entry}: unexpected native server target diagnostic")
            entries.append({"entry": entry, "revision": revision, "native_server_build_error": error["code"]})
        else:
            built = invoke(nex, project, *build, runtime_cache=runtime_cache)
            executable = built.get("executable")
            if (built.get("revision") != revision or not isinstance(executable, str)
                    or not Path(executable).is_file()):
                raise ValueError(f"{name}/{entry}: missing native server artifact for the checked revision")
            entries.append({"entry": entry, "revision": revision, "native_server_build": True})
    elif name in SOURCE_PROJECTS:
        entry = SOURCE_PROJECTS[name]
        if name == "ffi/project":
            (project / "core").mkdir(exist_ok=True)
            (project / "core/main.nex").write_bytes((examples / "ffi/source.nex.in").read_bytes()
                                                    .replace(b"@MANIFEST_SHA256@", b"0" * 64))
            shutil.copyfile(project / "app/main.nex.in", project / entry)
        if name == "tic-tac-toe":
            (project / "src/gui.nex").write_bytes((project / "src/gui.nex.in").read_bytes()
                                                   .replace(b"@PIN@", b"0" * 64))
        entries.append({"entry": entry, "revision": check_entry(nex, project, entry), "source_checked": True})
    else:
        for entry, (expected, tests) in PROGRAMS[name].items():
            revision = check_entry(nex, project, entry)
            reference = invoke(nex, project, "eval", entry)
            native = invoke(nex, project, "run", entry, "--profile", "release", "--build-directory",
                            str(build_dir), runtime_cache=runtime_cache)
            expected_value = I64_MAIN_RESULTS.get((name, entry))
            if (reference.get("stdout") != native.get("stdout") or native.get("exit_code") != 0
                    or type(native["exit_code"]) is not int or native.get("stderr") != ""
                    or "value" not in reference or type(reference["value"]) is not type(expected_value)
                    or reference["value"] != expected_value
                    or not isinstance(reference.get("stdout"), str)
                    or (expected is not None and expected != native["stdout"])):
                raise ValueError(f"{name}/{entry}: wrong reference or native result")
            entries.append({"entry": entry, "revision": revision, "stdout": native["stdout"],
                            "reference_value": reference["value"], "native_exit": native["exit_code"],
                            "tests": named_tests(nex, project, entry, "native", tests, build_dir, runtime_cache)})
    return entries


def check_examples(baseline_nex: Path, candidate_nex: Path, examples: Path, root: Path) -> dict:
    """Check original installed project bytes in independent copies for each SDK."""
    examples, root = Path(examples).resolve(strict=True), Path(root).resolve()
    if root.is_relative_to(examples):
        raise ValueError("example work directory must be outside the supplied examples tree")
    root.mkdir(parents=True, exist_ok=True)
    roles = {"baseline": Path(baseline_nex).absolute(), "candidate": Path(candidate_nex).absolute()}
    projects, other_languages = [], {}
    for manifest in sorted(examples.rglob("nex.json")):
        if ".nex" in manifest.relative_to(examples).parts:
            continue
        spec = json.loads(manifest.read_bytes())
        language = spec.get("language", "compiler-default")
        if language != "0.30":
            other_languages[language] = other_languages.get(language, 0) + 1
            continue
        src = manifest.parent
        name = src.relative_to(examples).as_posix()
        data = {"name": name, "manifest_entry": spec["entry"], "manifest_sha256": digest(manifest.read_bytes())}
        projects.append(data)
        inputs = {p.relative_to(src).as_posix(): digest(p.read_bytes()) for p in sorted(src.rglob("*"))
                  if p.is_file() and (p.suffix in (".json", ".nex") or p.name.endswith(".nex.in"))
                  and ".nex" not in p.relative_to(src).parts}
        if name == "ffi/project":
            inputs["../source.nex.in"] = digest((examples / "ffi/source.nex.in").read_bytes())
        data["inputs_sha256"] = inputs
        entries = TEST_PROJECTS.get(name, PROGRAMS.get(name, ()))
        if (spec["entry"] not in entries and SERVER_PROJECTS.get(name) != spec["entry"]
                and SOURCE_PROJECTS.get(name) != spec["entry"]):
            data.update(ok=False, reason="published 0.30 project has no reviewed executable entry plan")
            continue
        lock_sha = inputs.get("nex.lock.json")
        if name in LOCKED_PROJECTS and lock_sha is None:
            data.update(ok=False, reason="published example is missing its dependency lock")
            continue
        observed, errors, locks = {}, {}, {}
        build_dirs = {}
        # A manifest and its nested example manifests are independent projects.
        # Keep the leaf name for lock checks, but never reuse a parent's copy.
        workspace = Path(str(len(projects))) / src.name
        for role, nex in roles.items():
            build_dirs[role] = root / "build" / role / workspace
            runtime_cache = root / "build" / "runtime-cache" / role
            work = root / role / workspace
            shutil.copytree(src, work, ignore=shutil.ignore_patterns(".nex", "node_modules", ".build"))
            try:
                observed[role] = observe(nex, work, name, build_dirs[role], runtime_cache, examples)
                if lock_sha is not None:
                    locks[role] = check_lock(nex, work, spec["entry"], lock_sha,
                                             root / "dependency-locks" / role / workspace)
            except ValueError as error:
                errors[role] = str(error)
            except subprocess.TimeoutExpired as error:
                errors[role] = f"{error.cmd[1]} exceeded {error.timeout} seconds"
        if errors:
            data.update(ok=False, observed=observed, errors=errors)
            continue
        if locks:
            data["dependency_locks"] = locks
        # A compiler's new bundled stdlib can change a physical program's hash.
        # Preserve both identities and compare its observed behavior.
        def behavior(rows):
            return [{k: v for k, v in row.items() if k != "revision"} for row in rows]
        data.update(observed=observed, ok=behavior(observed["candidate"]) == behavior(observed["baseline"]))
        if data["ok"]:
            for build_dir in build_dirs.values():
                if build_dir.is_dir():
                    shutil.rmtree(build_dir)
    missing = sorted(PUBLISHED_02801 - {p["name"] for p in projects})
    return {"schema": "nex.sdk-compat-examples/1", "ok": not missing and all(p["ok"] for p in projects),
            "language": "0.30", "projects": projects, "other_manifest_counts": other_languages,
            "missing_published_02801_projects": missing,
            "scope": "Published projects explicitly selecting 0.30: source checks including generated FFI declarations, reference/native Release mains, "
                     "named reference/native tests, native HTTP file server assembly on Linux and macOS, the "
                     "unsupported target diagnostic on Windows and generated TypeScript client tests.",
            "outside_scope": ["Examples without an explicit 0.30 manifest", "Browser interaction and deployed HTTP traffic",
                              "External C++ hosts, separate library linkage, debugger and profiler sessions",
                              "Device and mobile execution"]}
