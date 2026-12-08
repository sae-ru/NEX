#!/usr/bin/env python3
"""Export a validated NEX source release for a static HTTPS registry."""
import argparse
import base64
import json
from pathlib import Path

from nex_dep import identity, package, require, transport_package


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
    parser.add_argument("package", help="NAME@VERSION")
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    options = parser.parse_args()
    name, _, version = options.package.partition("@")
    try:
        print(export_release(options.source.resolve(strict=True), options.output, name, version))
    except (OSError, ValueError) as error:
        parser.exit(1, f"E_PACKAGE_DEPENDENCY: {error}\n")


if __name__ == "__main__":
    main()
