#!/usr/bin/env python3
"""Build reproducible plugin, Codex marketplace and standalone skill ZIPs."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import tempfile
import xml.etree.ElementTree as ET
import zipfile


ROOT = Path(__file__).resolve().parent.parent
PLUGIN = ROOT / "plugins" / "nex"
FILES = (
    "LICENSE", "PUBLISHING.md", "README.md", "README.ru.md",
    "assets/icon-dark.svg", "assets/icon.svg", "plugin.json",
    "skills/nex-programming/LICENSE",
    "skills/nex-programming/SKILL.md",
    "skills/nex-programming/scripts/api.py",
    "skills/nex-programming/scripts/prompt.py",
    "skills/nex-programming/agents/openai.yaml",
    "skills/nex-programming/assets/hello.nex",
    "skills/nex-programming/references/sdk-setup.md",
    "skills/nex-programming/references/workflows.md",
)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def validate():
    require(PLUGIN.is_dir() and not PLUGIN.is_symlink(), "Missing plugin directory")
    actual = set()
    for path in PLUGIN.rglob("*"):
        require(not path.is_symlink(), "Symlink in plugin: " + str(path))
        if path.is_file():
            actual.add(path.relative_to(PLUGIN).as_posix())
    require(actual == set(FILES), "Plugin inventory differs: " + repr(actual ^ set(FILES)))
    contents = {name: (PLUGIN / name).read_bytes() for name in FILES}
    for data in contents.values():
        data.decode("utf-8", errors="strict")
    manifest = json.loads(contents["plugin.json"])
    require(manifest["$schema"] == "https://agent-plugins.org/schemas/1.0.0/plugin.schema.json",
            "Unexpected manifest schema")
    require(manifest["name"] == "nex-developer-tools", "Unexpected plugin name")
    require(re.fullmatch(r"\d+\.\d+\.\d+", manifest["version"]), "Use a release version")
    require(manifest["license"] == "MIT", "Unexpected license")
    claude_catalogue = json.loads((ROOT / ".claude-plugin" / "marketplace.json").read_bytes())
    entries = [entry for entry in claude_catalogue["plugins"] if entry["name"] == manifest["name"]]
    require(len(entries) == 1 and entries[0]["source"] == "./plugins/nex",
            "Claude Code marketplace must use the shared plugin directory")
    require(entries[0]["version"] == manifest["version"],
            "Claude Code marketplace version differs from the shared plugin")
    require(contents["LICENSE"] == (ROOT / "LICENSE").read_bytes(), "Plugin license differs")
    require(contents["skills/nex-programming/LICENSE"] == contents["LICENSE"],
            "Standalone skill license differs")
    extension = manifest["extensions"]["com.openai"]
    require(extension["requires_local_executor"] is True, "Local executor must be declared")
    require(not {"apps", "hooks", "mcpServers"} & extension.keys(), "Expected skills-only package")
    interface = extension["interface"]
    for field, limit in (("displayName", 30), ("shortDescription", 30),
                         ("longDescription", 4000), ("developerName", 80)):
        require(isinstance(interface[field], str) and 0 < len(interface[field]) <= limit,
                "Invalid listing field: " + field)
    for field in ("composerIcon", "composerIconDark", "logo", "logoDark"):
        relative = interface[field]
        require(relative.startswith("./") and relative[2:] in contents, "Missing icon: " + field)
        svg = ET.fromstring(contents[relative[2:]])
        width, height = int(svg.attrib["width"]), int(svg.attrib["height"])
        require(width == height and 48 <= width <= 4096, "Invalid square icon dimensions")
    require(len(interface["defaultPrompt"]) <= 3, "Too many starter prompts")
    require(all(0 < len(value) <= 128 for value in interface["defaultPrompt"]),
            "Invalid starter prompt")
    return manifest, contents


def write_archive(archive, contents):
    # Fixed timestamp, permissions, ordering and storage avoid platform/zlib variance.
    with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_STORED) as bundle:
        for name in sorted(contents):
            entry = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
            entry.create_system = 3
            entry.external_attr = 0o100644 << 16
            bundle.writestr(entry, contents[name])
    with zipfile.ZipFile(archive) as bundle:
        require(bundle.testzip() is None, "Damaged ZIP")
        require(bundle.namelist() == sorted(contents), "ZIP inventory differs")
        require(all(bundle.read(name) == data for name, data in contents.items()), "ZIP data differs")
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    archive.with_suffix(".sha256").write_bytes((digest + "  " + archive.name + "\n").encode("ascii"))
    return {"archive": archive.name, "bytes": archive.stat().st_size, "sha256": digest}


def build_package(destination, manifest, contents):
    stem = manifest["name"] + "-" + manifest["version"]
    metadata = write_archive(destination / (stem + ".zip"), contents)
    inventory = {
        "schema": "nex.codex-plugin-package/1", "name": manifest["name"],
        "version": manifest["version"], **metadata,
        "files": [{"path": name, "bytes": len(contents[name]),
                   "sha256": hashlib.sha256(contents[name]).hexdigest()} for name in sorted(contents)],
        "directory_submitted": False, "directory_approved": False,
    }
    (destination / (stem + ".inventory.json")).write_bytes(
        (json.dumps(inventory, indent=2, ensure_ascii=False) + "\n").encode("utf-8"))
    return inventory


def build_codex_distribution(destination, manifest, contents):
    catalogue_name = ".agents/plugins/marketplace.json"
    catalogue = json.loads((ROOT / catalogue_name).read_bytes())
    entries = [entry for entry in catalogue["plugins"] if entry["name"] == manifest["name"]]
    require(len(entries) == 1, "Missing unique marketplace entry")
    require(entries[0]["source"] == {"source": "local", "path": "./plugins/nex"},
            "Marketplace points to a different package")
    catalogue["plugins"] = entries
    files = {"plugins/nex/" + path: data for path, data in contents.items()}
    files[catalogue_name] = (json.dumps(catalogue, indent=2, ensure_ascii=False) + "\n").encode("utf-8")
    stem = f"{manifest['name']}-{manifest['version']}-codex"
    # Keep published ZIPs reproducible when the website's installation guide changes.
    guide = ROOT / "plugins" / "releases" / (stem + ".README.md")
    if not guide.is_file():
        guide = ROOT / "docs" / "codex-plugin-install.md"
    files["README.md"] = guide.read_bytes()
    archive = destination / (stem + ".zip")
    return write_archive(archive, files)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--output", type=Path, help="Write the release ZIPs, checksums and plugin inventory")
    mode.add_argument("--check", action="store_true", help="Verify the versioned release archives and metadata")
    args = parser.parse_args()
    manifest, contents = validate()
    releases = ROOT / "plugins" / "releases"
    destination = releases if args.check else args.output.resolve()
    require(destination != PLUGIN and PLUGIN not in destination.parents,
            "Output must be outside the packaged plugin")
    if not args.check:
        destination.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=None if args.check else destination) as work:
        staged = Path(work)
        inventory = build_package(staged, manifest, contents)
        codex = build_codex_distribution(staged, manifest, contents)
        skill_files = {path.removeprefix("skills/"): data for path, data in contents.items()
                       if path.startswith("skills/nex-programming/")}
        skill = write_archive(staged / f"nex-programming-{manifest['version']}.zip", skill_files)
        for artifact in sorted(staged.iterdir()):
            target = destination / artifact.name
            # Published filenames stay immutable. A changed package gets a new version.
            if args.check or (destination == releases and target.exists()):
                require(target.is_file() and target.read_bytes() == artifact.read_bytes(),
                        "Release artifact differs from the plugin source: " + target.name)
        if not args.check:
            for artifact in sorted(staged.iterdir(), key=lambda path: path.suffix != ".zip"):
                target = destination / artifact.name
                if destination == releases:
                    try:
                        os.link(artifact, target)
                    except FileExistsError:
                        require(target.read_bytes() == artifact.read_bytes(),
                                "Versioned release file already exists with different contents: " + target.name)
                else:
                    os.replace(artifact, target)
    print(json.dumps({"archive": str(destination / inventory["archive"]), "files": len(contents),
                      "bytes": inventory["bytes"], "sha256": inventory["sha256"],
                      "standalone_skill": skill, "codex_distribution": {**codex, "archive": str(destination / codex["archive"])}}))


if __name__ == "__main__":
    main()
