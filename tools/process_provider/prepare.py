#!/usr/bin/env python3
"""Prepare a pinned streaming process provider for Linux or macOS."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
SYMBOLS = {"launch": "launch", "read": "read_stream", "read_output": "read_output_stream",
           "write": "write_stream",
           "close_input": "finish_input", "wait": "wait_exit"}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def save(path, value):
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def prepare(compiler, resources, policy, output):
    host = {"Linux": "linux", "Darwin": "macos"}.get(platform.system())
    machine = {"aarch64": "arm64", "arm64": "arm64", "x86_64": "x86_64"}.get(platform.machine())
    if not host or not machine:
        raise ValueError("streaming process provider requires Linux or macOS")
    if not policy.is_file() or policy.stat().st_size > 65536:
        raise ValueError("process policy must be a regular file of up to 65536 bytes")

    def unique(pairs):
        result = {}
        for name, value in pairs:
            if name in result:
                raise ValueError("duplicate process policy field")
            result[name] = value
        return result

    config = json.loads(policy.read_text(), object_pairs_hook=unique)
    if not isinstance(config, dict) or set(config) != {"schema", "tools"} or config["schema"] != "nex.process-tools/1":
        raise ValueError("expected nex.process-tools/1 with a tools object")
    tools = config["tools"]
    if not isinstance(tools, dict) or not 1 <= len(tools) <= 32:
        raise ValueError("process policy requires 1..32 granted executables")
    resolved = {}
    for alias, name in tools.items():
        if not re.fullmatch(r"[A-Z0-9_]{1,48}", alias) or not isinstance(name, str):
            raise ValueError("invalid process alias or path")
        path = Path(name)
        if not path.is_absolute():
            raise ValueError("process executable requires an absolute path")
        path = path.resolve(strict=True)
        if not path.is_file() or not os.access(path, os.X_OK):
            raise ValueError("process executable is not an executable regular file")
        resolved[alias] = str(path)
    output.mkdir()
    compiler = compiler.resolve(strict=True)
    resources = resources.resolve(strict=True)
    env = {**os.environ, "NEX_RESOURCE_DIR": str(resources)}

    def run(*args):
        return subprocess.check_output(list(map(str, args)), cwd=output, env=env, timeout=180, text=True)

    doctor = json.loads(run(compiler, "doctor", "--json"))
    save(output / "nex.json", {"schema": "nex.project/1", "language": "0.30", "entry": "process_bindings.nex"})
    bindings = output / "process_bindings.nex"
    template = (HERE / "process_bindings.nex.in").read_text()
    bindings.write_text(template.replace("@PIN@", "0" * 64))
    run(compiler, "check", "--json")
    signatures = {}
    for name, symbol in SYMBOLS.items():
        contract = json.loads(run(compiler, "ffi", "--symbol", "process_bindings::" + symbol, "--json"))
        signatures[name] = digest(json.dumps(contract, ensure_ascii=False, sort_keys=True,
                                            separators=(",", ":")).encode())
    header = ["#pragma once", "#include <array>", "#include <string_view>", "#include <utility>"]
    header.extend(f'#define PIN_{name.upper()} "{sha}"' for name, sha in signatures.items())
    header.append(f"inline constexpr std::array<std::pair<std::string_view,std::string_view>,{len(resolved)}> tools{{{{")
    # Emit terminating byte literals without relying on the compiler's source encoding.
    def cpp_text(value):
        return '"' + "".join(f"\\x{byte:02x}" for byte in value.encode("utf-8")) + '"'

    header.extend(f"  {{{cpp_text(name)}, {cpp_text(path)}}}," for name, path in sorted(resolved.items()))
    (output / "operator_tools.h").write_text("\n".join(header + ["}};", ""]))
    bundle = output / "bundle"
    bundle.mkdir()
    module = bundle / ("module.dylib" if host == "macos" else "module.so")
    platform_flags = ["-dynamiclib"] if host == "macos" else ["-shared", "-Wl,-z,defs"]
    run(doctor["native_compiler"], "-std=c++20", "-O2", "-fPIC", "-fvisibility=hidden",
        "-pthread", *platform_flags, "-I", resources / "runtime", "-I", output,
        HERE / "module.cpp", "-o", module)
    shutil.copyfile(resources / "LICENSE", bundle / "LICENSE")
    save(bundle / "tools.json", {"schema": config["schema"], "tools": resolved})
    manifest = bundle / "manifest.json"
    save(manifest, {"schema": "nex.foreign-bundle/1", "platform": host + "-" + machine,
                    "entry": module.name, "exports": signatures, "notices": ["LICENSE"],
                    "files": [{"path": path.name, "sha256": digest(path.read_bytes())}
                              for path in sorted(bundle.iterdir())]})
    pin = digest(manifest.read_bytes())
    bindings.write_text(template.replace("@PIN@", pin))
    save(output / "foreign.json", {"schema": "nex.foreign-host/1", "module_limit": 1,
        "resource_limit": 32, "resource_bytes": 1048576, "libraries": {
        "process_stream": {"directory": "./bundle", "manifest_sha256": pin, "exports": list(SYMBOLS)}
    }})
    run(compiler, "check", "--json")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--resources", required=True, type=Path)
    parser.add_argument("--policy", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    prepare(args.compiler, args.resources, args.policy, args.output.absolute())


if __name__ == "__main__":
    main()
