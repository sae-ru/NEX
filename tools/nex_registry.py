#!/usr/bin/env python3
"""Export validated NEX releases and a search index for a static HTTPS registry."""
import argparse
import base64
import json
from pathlib import Path
import re
import tempfile

from nex_dep import MAX_TRANSFER, VERSION, identity, package, read_regular, require, transport_package

INDEX_LIMIT = 2 * 1024 * 1024


def make_index(registry):
    """Publish search hints only. Clients check the selected release before showing its API."""
    rows = []
    for file in sorted(registry.glob("*/*.json")):
        name, version = file.parent.name, file.stem
        if not VERSION.fullmatch(version):
            continue
        identity(name, version)
        digest, _, files = transport_package(read_regular(file, MAX_TRANSFER), name, version)
        meta = json.loads(files["nex-package.json"])
        functions = set()
        for path, data in files.items():
            if path.endswith(".nex"):
                functions.update(re.findall(r"\bpub\s+(?:(?:shared|client|server|extern)\s+)*fn\s+(\w+)",
                                            data.decode("utf8")))
        rows.append({"name": name, "version": version, "sha256": digest,
                     "platform": meta.get("native", {}).get("platform"),
                     "keywords": meta.get("keywords", []), "symbols": sorted(functions)})
    raw = (json.dumps({"schema": "nex.registry-index/1", "releases": rows},
                      ensure_ascii=False, sort_keys=True, indent=2) + "\n").encode()
    require(len(rows) <= 4096 and len(raw) <= INDEX_LIMIT, "registry index exceeds budget")
    return raw


def write_index(root):
    raw = make_index(root)
    target = root / "index.json"
    with tempfile.TemporaryDirectory(dir=root) as work:
        temp = Path(work) / "index.json"
        temp.write_bytes(raw)
        temp.replace(target)
    return target


def export_release(source, registry, name, version):
    identity(name, version)
    digest, _, files = package(source, name, version)
    manifest = json.loads(files.pop("nex-package.json"))
    envelope = {"schema": "nex.registry-release/1", "sha256": digest, "manifest": manifest,
                "files": {path: base64.b64encode(data).decode("ascii") for path, data in sorted(files.items())}}
    payload = (json.dumps(envelope, ensure_ascii=False, sort_keys=True, separators=(",", ":")) + "\n").encode("utf8")
    transport_package(payload, name, version)
    target = registry / name / (version + ".json")
    target.parent.mkdir(parents=True, exist_ok=True)
    if target.exists():
        require(target.read_bytes() == payload, f"{name}@{version} has already been published with different contents")
    else:
        with target.open("xb") as out:
            out.write(payload)
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", nargs="?", help="NAME@VERSION")
    parser.add_argument("--source", type=Path)
    parser.add_argument("--index", action="store_true")
    parser.add_argument("--output", type=Path, required=True)
    options = parser.parse_args()
    try:
        if options.index:
            require(not options.package and not options.source, "--index only needs --output")
            print(write_index(options.output))
            return
        require(options.package and options.source, "supply NAME@VERSION and --source")
        name, _, version = options.package.partition("@")
        print(export_release(options.source.resolve(strict=True), options.output, name, version))
    except (OSError, ValueError) as error:
        parser.exit(1, f"E_PACKAGE_DEPENDENCY: {error}\n")


if __name__ == "__main__":
    main()
