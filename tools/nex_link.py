"""Collect private native runtime libraries without executing the linked module."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

from nex_dep import MAX_BYTES, portable_name, require


def command(*args):
    process = subprocess.run(args, capture_output=True, text=True, encoding="utf8",
                             errors="replace", timeout=60, env=dict(os.environ, LC_ALL="C"))
    require(process.returncode == 0, (process.stderr or process.stdout)[:1200])
    return process.stdout


def dependencies(path):
    if sys.platform == "darwin":
        names = [line.strip().split(" (compatibility version")[0]
                 for line in command("otool", "-L", path).splitlines()[1:]]
        ids = set(command("otool", "-D", path).splitlines()[1:])
        return [n for n in names if n not in ids and not n.startswith(("/usr/lib/", "/System/Library/"))]
    if os.name == "nt":
        imports = command("llvm-readobj", "--coff-imports", path)
        return re.findall(r"^\s*Name:\s*([^\r\n]+\.dll)\s*$", imports, re.M | re.I)
    out = command("readelf", "-d", path)
    return re.findall(r"\(NEEDED\).*?\[([^\]]+)\]", out)


def system_library(name):
    if os.name == "nt":
        return (name.casefold().startswith(("api-ms-win-", "ext-ms-win-")) or
                (Path(os.environ["SystemRoot"]) / "System32" / name).is_file())
    return bool(re.fullmatch(r"lib(c|m|pthread|dl|rt|resolv|util|gcc_s|stdc\+\+|atomic|unwind)\.so(\.\d+)*"
                             r"|ld-linux[-\w.]+\.so\.\d+", name))


def bundle_libraries(bundle, entry, roots):
    """Follow only runtime imports found under explicitly selected distribution roots."""
    roots = [root.resolve(strict=True) for root in roots]
    require(all(root.is_dir() for root in roots), "bundle_dirs must contain directories")
    pending = [entry]
    collected = {}
    total = (bundle / entry).stat().st_size
    while pending:
        filename = pending.pop()
        binary = bundle / filename
        edits = []
        imports = dependencies(binary)
        for import_path in imports:
            name = Path(import_path).name
            if system_library(name):
                continue
            require(portable_name(name) and name.casefold() not in {entry.casefold(), "notice", "manifest.json"},
                    f"unsupported native import: {name}")
            matches = {(root / name).resolve() for root in roots if (root / name).is_file()}
            require(len(matches) == 1, f"missing or ambiguous {name} in bundle_dirs")
            source = matches.pop()
            require(any(source.is_relative_to(root) for root in roots), f"library escapes distribution roots: {name}")
            if sys.platform == "darwin" and Path(import_path).is_absolute():
                require(Path(import_path).resolve() == source, f"linked library differs from selected {name}")
            if sys.platform.startswith("linux"):
                require(import_path == name, f"ELF dependency {name} requires a SONAME")
            if name not in collected:
                require(name.casefold() not in {n.casefold() for n in collected}, f"case conflict: {name}")
                total += source.stat().st_size
                require(total <= MAX_BYTES and len(collected) < 126, "native dependency closure exceeds budget")
                collected[name] = source
                shutil.copyfile(source, bundle / name)
                pending.append(name)
            if sys.platform == "darwin":
                edits.extend(["-change", import_path, "@loader_path/" + name])
        if sys.platform == "darwin":
            if filename != entry:
                edits.extend(["-id", "@loader_path/" + filename])
            if edits:
                command("install_name_tool", *edits, binary)
                command("codesign", "--force", "--sign", "-", binary)
        elif sys.platform.startswith("linux") and filename != entry:
            if any(not system_library(n) for n in imports):
                command("patchelf", "--set-rpath", "$ORIGIN", binary)
    return sorted(collected)
