"""Install and verify exact, content-addressed NEX source and native packages."""
import argparse
import base64
import binascii
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import stat
import sys
import tempfile
from urllib.parse import quote, urlsplit
from urllib.request import HTTPRedirectHandler, Request, build_opener

NAME = re.compile(r"[A-Za-z_][A-Za-z_0-9]{0,63}\Z")
CORE = r"(?:0|[1-9][0-9]*)"
VERSION = re.compile(rf"{CORE}\.{CORE}\.{CORE}(?:-[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*)?(?:\+[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*)?\Z")
DIGEST = re.compile(r"[0-9a-f]{64}\Z")
FILE = re.compile(r"[A-Za-z0-9_][A-Za-z0-9_.-]{0,95}\Z")
MAX_FILES = 1024
MAX_BYTES = 32 * 1024 * 1024
MAX_MANIFEST = 262144
MAX_TRANSFER = 4 * (MAX_BYTES + MAX_MANIFEST + 2) // 3 + MAX_FILES * 256


def require(condition, message):
    if not condition:
        raise ValueError(message)


def object_pairs(pairs):
    fields = {}
    for key, value in pairs:
        require(key not in fields, f"duplicate JSON field {key!r}")
        fields[key] = value
    return fields


def read_regular(path, limit):
    require(stat.S_ISREG(path.lstat().st_mode), f"expected regular file: {path}")
    with path.open("rb") as source:
        data = source.read(limit + 1)
    require(len(data) <= limit, f"file exceeds byte budget: {path}")
    return data


def document(data):
    value = json.loads(data.decode("utf8"), object_pairs_hook=object_pairs)
    require(isinstance(value, dict), "expected a JSON object")
    return value


def metadata(value):
    dependencies = value.get("dependencies", {})
    require(isinstance(dependencies, dict) and len(dependencies) <= 128, "invalid package dependencies")
    for name, version in dependencies.items():
        identity(name, version)
    return dependencies


def identity(name, version):
    require(isinstance(name, str) and NAME.fullmatch(name) and name.lower() != "std", f"invalid package name: {name!r}")
    require(isinstance(version, str) and len(version) <= 96 and VERSION.fullmatch(version), f"expected exact version: {version!r}")
    prerelease = version.split("+", 1)[0].partition("-")[2]
    require(all(not (part.isdigit() and len(part) > 1 and part[0] == "0")
                for part in prerelease.split(".")), f"invalid prerelease: {version!r}")


def portable_name(name):
    reserved = {"CON", "PRN", "AUX", "NUL", *(f"COM{i}" for i in range(1, 10)),
                *(f"LPT{i}" for i in range(1, 10))}
    return FILE.fullmatch(name) and not name.endswith(".") and name.split(".")[0].upper() not in reserved


def checked_metadata(meta, name, version):
    require(meta.get("schema") == "nex.package/1" and meta.get("name") == name and
            meta.get("version") == version, f"manifest identity differs from {name}@{version}")
    return metadata(meta)


def host_platform():
    system = {"Darwin": "macos", "Linux": "linux", "Windows": "windows"}.get(platform.system())
    arch = platform.machine().lower()
    arch = {"aarch64": "arm64", "amd64": "x86_64"}.get(arch, arch)
    require(system and arch in ("arm64", "x86_64"), "unsupported native package platform")
    return f"{system}-{arch}"


def native_bundle(meta, files):
    """Validate offline, even when publishing for a different target. Never load a module."""
    native = meta["native"]
    require(isinstance(native, dict) and set(native) == {"schema", "platform", "manifest_sha256"}
            and native["schema"] == "nex.native-package/1" and isinstance(native["platform"], str)
            and re.fullmatch(r"(macos|linux|windows)-(arm64|x86_64)", native["platform"]),
            "invalid native package target")
    raw = files.get("bundle/manifest.json", b"")
    require(raw and len(raw) <= MAX_MANIFEST and hashlib.sha256(raw).hexdigest() == native["manifest_sha256"],
            "native manifest digest differs")
    bundle = document(raw)
    require(set(bundle) == {"schema", "platform", "entry", "exports", "files", "notices"}
            and bundle["schema"] == "nex.foreign-bundle/1" and bundle["platform"] == native["platform"],
            "invalid native bundle or platform")
    exports = bundle["exports"]
    require(isinstance(exports, dict) and 1 <= len(exports) <= 1024
            and all(NAME.fullmatch(name) and isinstance(pin, str) and DIGEST.fullmatch(pin)
                    for name, pin in exports.items()), "invalid native exports")
    inventory = bundle["files"]
    require(isinstance(inventory, list) and 1 <= len(inventory) <= 128, "invalid native file list")
    members = set()
    for item in inventory:
        require(isinstance(item, dict) and set(item) == {"path", "sha256"} and isinstance(item["path"], str),
                "invalid native file record")
        path = item["path"]
        data = files.get("bundle/" + path)
        require(path not in members and path != "manifest.json" and data is not None
                and hashlib.sha256(data).hexdigest() == item["sha256"], f"invalid native member: {path}")
        members.add(path)
    notices = bundle["notices"]
    require(isinstance(bundle["entry"], str) and bundle["entry"] in members
            and isinstance(notices, list) and notices and all(isinstance(p, str) and p in members for p in notices)
            and len(set(notices)) == len(notices) and bundle["entry"] not in notices, "invalid native entry or notices")
    require({p[7:] for p in files if p.startswith("bundle/")} == members | {"manifest.json"},
            "unexpected native bundle member")
    return bundle


def content_package(meta, dependencies, files):
    if "native" in meta:
        native_bundle(meta, files)
    require(any(key.endswith(".nex") for key in files), "package contains no .nex sources")
    canonical = json.dumps(meta, sort_keys=True, ensure_ascii=False, separators=(",", ":")).encode("utf8")
    files["nex-package.json"] = canonical + b"\n"
    digest = hashlib.sha256()
    for key, data in sorted(files.items()):
        digest.update(f"{len(key)}:{key}{len(data)}:".encode("ascii"))
        digest.update(data)
    return digest.hexdigest(), dependencies, files


def package(path, name, version):
    require(stat.S_ISDIR(path.lstat().st_mode), f"expected package directory: {path}")
    meta = document(read_regular(path / "nex-package.json", MAX_MANIFEST))
    dependencies = checked_metadata(meta, name, version)
    files = {}
    portable_keys = set()
    total = 0
    pending = [path]
    while pending:
        directory = pending.pop()
        for entry in sorted(directory.iterdir()):
            if entry == path / "nex-package.json":
                continue
            key = entry.relative_to(path).as_posix()
            require(portable_name(entry.name) and len(key) <= 240, f"nonportable package entry: {key}")
            require(key.lower() not in portable_keys and len(portable_keys) < MAX_FILES,
                    f"duplicate path or package exceeds {MAX_FILES} entries: {key}")
            portable_keys.add(key.lower())
            mode = entry.lstat().st_mode
            if stat.S_ISDIR(mode):
                pending.append(entry)
                continue
            data = read_regular(entry, MAX_BYTES - total)
            files[key] = data
            total += len(data)
    return content_package(meta, dependencies, files)


def transport_package(data, name, version):
    envelope = document(data)
    meta, encoded = envelope.get("manifest"), envelope.get("files")
    require(envelope.get("schema") == "nex.registry-release/1" and isinstance(meta, dict)
            and isinstance(encoded, dict) and len(encoded) <= MAX_FILES,
            "invalid HTTPS registry release")
    require(len(json.dumps(meta, ensure_ascii=False).encode("utf8")) <= MAX_MANIFEST,
            "registry manifest exceeds byte budget")
    dependencies = checked_metadata(meta, name, version)
    files, paths = {}, {"nex-package.json": ("nex-package.json", False)}
    remaining = MAX_BYTES
    for key, value in encoded.items():
        parts = key.split("/")
        require(len(key) <= 240 and all(portable_name(name) for name in parts), f"nonportable package entry: {key}")
        for index in range(1, len(parts) + 1):
            prefix = "/".join(parts[:index])
            previous = paths.get(prefix.lower())
            directory = index != len(parts)
            require(previous is None or directory and previous == (prefix, True), f"duplicate package path: {prefix}")
            paths[prefix.lower()] = (prefix, directory)
        require(len(paths) - 1 <= MAX_FILES and isinstance(value, str) and len(value) <= 4 * ((remaining + 2) // 3),
                "registry source set exceeds package budget")
        try:
            files[key] = base64.b64decode(value, validate=True)
        except (ValueError, binascii.Error) as error:
            raise ValueError(f"invalid encoding for package entry: {key}") from error
        remaining -= len(files[key])
        require(remaining >= 0, "registry source set exceeds package budget")
    release = content_package(meta, dependencies, files)
    require(release[0] == envelope.get("sha256"), f"registry digest differs for {name}@{version}")
    return release


class RegistryRedirect(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        # A registry root selects where dependencies are obtained. Keep redirects
        # within that HTTPS origin and let urllib enforce its redirect budget.
        before, after = urlsplit(req.full_url), urlsplit(newurl)
        require(after.scheme == "https" and after.netloc == before.netloc,
                "registry redirect changes the HTTPS origin")
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def registry_root(value):
    if not value:
        return None
    if "://" not in value and not value.startswith("https:"):
        return Path(value).resolve()
    parsed = urlsplit(value)
    require(parsed.scheme == "https" and parsed.hostname and parsed.username is None and parsed.password is None
            and not parsed.query and not parsed.fragment and not any(ord(c) <= 32 for c in value),
            "registry URL must be HTTPS without credentials, query or fragment")
    return value.rstrip("/")


def registry_fetch(url, limit):
    request = Request(url, headers={"Accept": "application/json"})
    with build_opener(RegistryRedirect()).open(request, timeout=15) as response:
        data = response.read(limit + 1)
    require(len(data) <= limit, "registry response exceeds byte budget")
    return data


def https_package(registry, name, version):
    url = f"{registry.rstrip('/')}/{quote(name, safe='')}/{quote(version, safe='')}.json"
    return transport_package(registry_fetch(url, MAX_TRANSFER), name, version)


def registry_package(registry, name, version):
    require(registry is not None, f"{name}@{version} is missing; supply --registry")
    if isinstance(registry, str):
        return https_package(registry, name, version)
    root = registry / name
    require(stat.S_ISDIR(root.lstat().st_mode), f"expected registry package directory: {root}")
    source = root / version
    try:
        source.lstat()
    except FileNotFoundError:
        release = root / (version + ".json")
        return transport_package(read_regular(release, MAX_TRANSFER), name, version)
    return package(source, name, version)


def publish(location, files, name, version, digest):
    if location.exists():
        require(package(location, name, version)[0] == digest, f"vendored package changed: {name}@{version}")
        return
    location.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".nex-dep-", dir=location.parent) as scratch:
        stage = Path(scratch) / "source"
        stage.mkdir()
        for key, data in files.items():
            file = stage / key
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(data)
        stage.rename(location)


@contextmanager
def edit_project(project):
    state = project / ".nex"
    state.mkdir(exist_ok=True)
    require(stat.S_ISDIR(state.lstat().st_mode), ".nex must be a real directory")
    lock = state / "dependencies.lock"
    descriptor = os.open(lock, os.O_RDWR | os.O_CREAT | getattr(os, "O_NOFOLLOW", 0), 0o600)
    try:
        require(stat.S_ISREG(os.fstat(descriptor).st_mode), "invalid dependency lock file")
        try:
            if os.name == "nt":
                import msvcrt
                msvcrt.locking(descriptor, msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(descriptor, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as error:
            raise ValueError("another dependency operation holds the project lock") from error
        yield
    finally:
        os.close(descriptor)


def native_sample(name, function, sample):
    """Render literal inputs only. Never execute package code during discovery."""
    def literal(value, depth=0):
        require(depth <= 2, "native sample expression is too deeply nested")
        if isinstance(value, dict) and set(value) == {"text"}:
            text = value["text"]
            require(isinstance(text, str) and len(text) <= 256 and all(c.isprintable() for c in text),
                    "invalid text sample")
            return json.dumps(text, ensure_ascii=False)
        if isinstance(value, dict) and set(value) == {"bytes"}:
            octets = value["bytes"]
            require(isinstance(octets, list) and 1 <= len(octets) <= 64 and
                    all(type(b) is int and 0 <= b <= 255 for b in octets), "invalid byte sample")
            return "unwrap(bytes(" + json.dumps(octets) + "))"
        if isinstance(value, dict) and set(value) == {"call", "args"}:
            fn, inputs = value["call"], value["args"]
            require(isinstance(fn, str) and NAME.fullmatch(fn) and isinstance(inputs, list)
                    and len(inputs) <= 32, "invalid native example call")
            return "library::" + fn + "(" + ", ".join(literal(arg, depth + 1) for arg in inputs) + ")"
        if isinstance(value, str):
            require(len(value) <= 256 and all(c.isprintable() for c in value), "invalid UTF-8 byte sample")
            return "utf8_bytes(" + json.dumps(value, ensure_ascii=False) + ")"
        require(type(value) in (int, bool, float), "expected a scalar sample")
        return json.dumps(value, allow_nan=False)
    require(NAME.fullmatch(function), "invalid sample function")
    if isinstance(sample, list):
        require(1 <= len(sample) <= 33, "expected arguments followed by a result")
        expression = literal({"call": function, "args": sample[:-1]})
        expected = literal(sample[-1])
    else:
        require(isinstance(sample, dict) and set(sample) == {"expression", "equals"}, "invalid sample")
        expression = literal(sample["expression"])
        expected = literal(sample["equals"])
        require(f"library::{function}(" in expression, "sample must call the documented function")
    require(len(expression) + len(expected) <= 2048, "sample exceeds size limit")
    return (f'module demo;\nimport "{name}/bindings.nex" as library;\n\n'
            'server test fn example() -> unit !{ffi} {\n'
            f'  assert({expression} == {expected});\n'
            '}\n')


def native_grant(name, digest, metadata, exports):
    return {"directory": f"../vendor/{name}-{digest}/bundle",
            "manifest_sha256": metadata["native"]["manifest_sha256"], "exports": sorted(exports)}


def host_catalogue(grants):
    host = {"schema": "nex.foreign-host/1", "module_limit": len(grants), "libraries": grants}
    raw = (json.dumps(host, sort_keys=True, indent=2) + "\n").encode("utf8")
    return ".nex/foreign-" + hashlib.sha256(raw).hexdigest() + ".json", raw


def grant_host(project, spec, resolved):
    """Materialize only the requested grants, in a fresh content-addressed file."""
    names = spec.split(",")
    require(names and len(set(names)) == len(names) and all(NAME.fullmatch(n) for n in names),
            "host requires distinct package names separated by commas")
    grants = {}
    for name in names:
        require(name in resolved, f"package is not installed: {name}")
        _, digest, _, files = resolved[name]
        meta = document(files["nex-package.json"])
        require("native" in meta, f"package is not native: {name}")
        grants[name] = native_grant(name, digest, meta, document(files["bundle/manifest.json"])["exports"])
    filename, raw = host_catalogue(grants)
    target = project / filename
    if target.exists():
        require(read_regular(target, len(raw)) == raw, "existing foreign host catalogue changed")
    else:
        with target.open("xb") as handle:
            handle.write(raw)
    return {"file": target.relative_to(project).as_posix(), "libraries": grants}


def apply(options):
    project = options.directory.resolve()
    manifest = project / "nex.json"
    registry = registry_root(options.registry)
    if options.sha256 is not None:
        require(options.operation == "add" and DIGEST.fullmatch(options.sha256),
                "--sha256 requires dep add and a lowercase SHA-256")
    with edit_project(project):
        before = read_regular(manifest, 1048576)
        state = document(before)
        libraries = state.setdefault("libraries", {})
        pinned = state.setdefault("packages", {})
        require(isinstance(libraries, dict) and isinstance(pinned, dict) and len(pinned) <= 128,
                "invalid project libraries/packages")
        resolved = {}
        visiting = set()
        remaining = MAX_BYTES * 4
        vendor = project / "vendor"
        if vendor.exists():
            require(stat.S_ISDIR(vendor.lstat().st_mode), "vendor must be a real directory")

        def resolve(name, version):
            nonlocal remaining
            identity(name, version)
            require(name not in visiting, f"cyclic package dependency at {name}")
            if name in resolved:
                require(resolved[name][0] == version, f"conflicting versions of {name}")
                return
            require(len(resolved) + len(visiting) < 128, "package graph exceeds 128 packages")
            prior = pinned.get(name)
            if prior is not None:
                require(isinstance(prior, dict) and prior.get("version") == version and
                        isinstance(prior.get("sha256"), str) and DIGEST.fullmatch(prior["sha256"]),
                        f"invalid pin or conflicting version for {name}")
                digest = prior["sha256"]
                target = vendor / f"{name}-{digest}"
                require(libraries.get(name) == target.relative_to(project).as_posix(), f"inconsistent library path for {name}")
            else:
                require(options.operation == "add" and name not in libraries,
                        f"package name conflicts with a local library or is unpinned: {name}")
                target = None
            if target is not None and target.exists():
                release = package(target, name, version)
            else:
                require(options.operation in ("add", "restore"), f"vendored source missing for {name}@{version}")
                release = registry_package(registry, name, version)
            actual, dependencies, files = release
            if prior is not None:
                require(actual == digest, f"content digest changed for {name}@{version}")
            meta = document(files["nex-package.json"])
            if "native" in meta:
                platform_id = meta["native"]["platform"]
                require(platform_id == host_platform(),
                        f"{name}@{version} targets {platform_id}, host is {host_platform()}")
            remaining -= sum(map(len, files.values()))
            require(remaining >= 0, "dependency source set exceeds 128 MiB")
            visiting.add(name)
            for dependency, required in sorted(dependencies.items()):
                resolve(dependency, required)
            visiting.remove(name)
            resolved[name] = (version, actual, vendor / f"{name}-{actual}", files)

        for name, record in sorted(pinned.items()):
            require(isinstance(record, dict), f"invalid pin for {name}")
            resolve(name, record.get("version"))
        if options.operation == "add":
            name, separator, version = options.spec.partition("@")
            require(separator, "add requires NAME@VERSION")
            resolve(name, version)
            if options.sha256 is not None:
                require(resolved[name][1] == options.sha256, f"requested SHA-256 differs for {name}@{version}")
        if options.operation == "host":
            return pinned, grant_host(project, options.spec, resolved)
        for name, (version, digest, target, files) in resolved.items():
            if options.operation != "verify":
                publish(target, files, name, version, digest)
            if options.operation == "add":
                libraries[name] = target.relative_to(project).as_posix()
                pinned[name] = {"version": version, "sha256": digest}
        if options.operation == "add":
            require(read_regular(manifest, 1048576) == before, "nex.json changed during installation")
            temporary = None
            try:
                with tempfile.NamedTemporaryFile("w", encoding="utf8", newline="\n", dir=project, delete=False) as out:
                    temporary = Path(out.name)
                    json.dump(state, out, ensure_ascii=False, indent=2)
                    out.write("\n")
                    out.flush()
                    os.fsync(out.fileno())
                temporary.chmod(stat.S_IMODE(manifest.stat().st_mode))
                temporary.replace(manifest)
            finally:
                if temporary is not None:
                    temporary.unlink(missing_ok=True)
        return pinned, None


def main():
    parser = argparse.ArgumentParser(prog="nex dep")
    parser.add_argument("--kind", dest="operation", choices=("add", "restore", "verify", "host"), required=True)
    parser.add_argument("--registry")
    parser.add_argument("--sha256")
    parser.add_argument("--directory", type=Path, default=Path("."))
    parser.add_argument("--json", action="store_true")
    parser.add_argument("spec", nargs="?", default="")
    options = parser.parse_args()
    try:
        require(bool(options.spec) == (options.operation in ("add", "host")), "add takes NAME@VERSION, host takes NAME[,NAME...]")
        require(not (options.operation == "host" and options.registry), "host uses only installed packages")
        pinned, host = apply(options)
    except (OSError, ValueError, RecursionError) as error:
        if options.json:
            print(json.dumps({"ok": False, "error": {"code": "E_PACKAGE_DEPENDENCY", "message": str(error)}}))
        else:
            print(f"E_PACKAGE_DEPENDENCY: {error}", file=sys.stderr)
        return 1
    if options.json:
        report = {"schema": "nex.dependencies/1", "ok": True, "packages": pinned}
        if host:
            report["host"] = host
        print(json.dumps(report, sort_keys=True))
    elif host:
        print(host["file"])
    else:
        for name, record in sorted(pinned.items()):
            print(f"{name}@{record['version']} {record['sha256']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
