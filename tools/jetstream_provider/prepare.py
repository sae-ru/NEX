#!/usr/bin/env python3
"""Build an operator-pinned JetStream provider with a static nats.c installation."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
from urllib.parse import urlsplit

HERE = Path(__file__).resolve().parent
SYMBOLS = ("publish", "pull", "body", "ack",
           "fetch", "count", "payload_at", "metadata", "header", "settle", "publish_headers", "consumer", "kv_create", "kv_write", "kv_revision", "kv_read")


def unique(pairs):
    parsed = {}
    for name, item in pairs:
        if name in parsed:
            raise ValueError("duplicate operator catalogue field")
        parsed[name] = item
    return parsed


def read_endpoints(path):
    data = path.read_bytes()
    if len(data) > 65536:
        raise ValueError("endpoint catalogue exceeds 64 KiB")
    value = json.loads(data, object_pairs_hook=unique)
    if not isinstance(value, dict) or set(value) != {"schema", "endpoints"} or value["schema"] != "nex.jetstream-endpoints/1":
        raise ValueError("expected nex.jetstream-endpoints/1")
    entries = value["endpoints"]
    if not isinstance(entries, dict) or not 1 <= len(entries) <= 16:
        raise ValueError("enter 1..16 named endpoints")
    for alias, entry in entries.items():
        if not re.fullmatch(r"[A-Za-z0-9_.-]{1,64}", alias) or not isinstance(entry, dict) or not (
            {"url"} <= set(entry) <= {"url", "ca", "credentials"}
        ):
            raise ValueError("each endpoint requires an alias and URL with optional CA and credentials paths")
        url = entry["url"]
        if not isinstance(url, str) or len(url) > 512 or any(not 33 <= ord(ch) <= 126 or ch == "," for ch in url):
            raise ValueError("invalid JetStream endpoint URL")
        target = urlsplit(url)
        if target.scheme not in {"nats", "tls"} or not target.hostname or not target.port or (
            target.username or target.password or target.path or target.query or target.fragment
        ):
            raise ValueError("expected a single nats:// or tls:// host:port without inline credentials")
        if target.scheme == "nats" and (target.hostname not in {"127.0.0.1", "::1"} or len(entry) != 1):
            raise ValueError("plaintext JetStream is for unauthenticated numeric loopback endpoints")
        if target.scheme == "tls" and not entry.get("ca"):
            raise ValueError("TLS endpoints require a CA file")
        for field in ("ca", "credentials"):
            if field in entry:
                value = entry[field]
                if not isinstance(value, str) or not value or not Path(value).is_absolute():
                    raise ValueError("CA and credentials require absolute operator-controlled paths")
                resolved = Path(value).resolve(strict=True)
                if not resolved.is_file():
                    raise ValueError("CA and credentials require regular files")
                entry[field] = str(resolved)
    return entries


def sha(data):
    return hashlib.sha256(data).hexdigest()


def write_json(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def cpp(value):
    return '"' + "".join(f"\\x{byte:02x}" for byte in value.encode("utf-8")) + '"'


def prepare(args):
    host = {"Linux": "linux", "Darwin": "macos"}.get(platform.system())
    machine = {"aarch64": "arm64", "arm64": "arm64", "x86_64": "x86_64"}.get(platform.machine())
    if not host or not machine:
        raise ValueError("the JetStream provider requires macOS or Linux on x86-64 or ARM64")
    endpoints = read_endpoints(args.endpoints)
    compiler = args.compiler.resolve(strict=True)
    resources = args.resources.resolve(strict=True)
    library = (args.nats / "lib/libnats_static.a").resolve(strict=True)
    output = args.output.absolute()
    output.mkdir()
    environment = {**os.environ, "NEX_RESOURCE_DIR": str(resources)}

    def run(*command):
        result = subprocess.run(list(map(str, command)), cwd=output, env=environment,
                                encoding="utf-8", capture_output=True, timeout=180)
        if result.returncode:
            raise RuntimeError(result.stderr + result.stdout)
        return result.stdout

    doctor = json.loads(run(compiler, "doctor", "--json"))
    write_json(output / "nex.json", {"schema": "nex.project/1", "language": "0.30", "entry": "bindings.nex"})
    run(compiler, "dep", "add", "nex_jetstream@0.1.0", "--registry", resources / "registry", "--json")
    bindings = output / "bindings.nex"
    template = (HERE / "bindings.nex.in").read_text()
    bindings.write_text(template.replace("@PIN@", "0" * 64))
    run(compiler, "check", "--json")
    signatures = {}
    for name in SYMBOLS:
        contract = json.loads(run(compiler, "ffi", "--symbol", "jetstream_bindings::" + name + "_raw", "--json"))
        signatures[name] = sha(json.dumps(contract, ensure_ascii=False, sort_keys=True,
                                          separators=(",", ":")).encode())
    header = ["#pragma once", "#include <array>", "#include <string_view>",
              "struct Endpoint { std::string_view alias; const char *url, *ca, *credentials; };"]
    header.extend(f'#define PIN_{name.upper()} "{digest}"' for name, digest in signatures.items())
    header.append(f"inline constexpr std::array<Endpoint,{len(endpoints)}> endpoints{{{{")
    for alias, row in sorted(endpoints.items()):
        values = (alias, row["url"], row.get("ca", ""), row.get("credentials", ""))
        header.append("  {" + ", ".join(map(cpp, values)) + "},")
    (output / "operator_endpoints.h").write_text("\n".join(header + ["}};", ""]))
    bundle = output / "bundle"
    bundle.mkdir()
    module = bundle / ("module.dylib" if host == "macos" else "module.so")
    platform_flags = ["-dynamiclib", "-Wl,-exported_symbol,_nex_ffi_module_entry"] if host == "macos" else [
        "-shared", "-Wl,-z,defs", "-Wl,--exclude-libs,ALL"]
    run(doctor["native_compiler"], "-std=c++20", "-O2", "-fPIC", "-fvisibility=hidden", "-pthread",
        *platform_flags, "-I", resources / "runtime", "-I", args.nats.resolve() / "include", "-I", output,
        HERE / "module.cpp", library, doctor["native_openssl_ssl"], doctor["native_openssl_crypto"], "-o", module)
    notices = ["NEX-LICENSE", "NATS-LICENSE"]
    shutil.copyfile(resources / "LICENSE", bundle / notices[0])
    shutil.copyfile(args.nats_license, bundle / notices[1])
    manifest = bundle / "manifest.json"
    write_json(manifest, {"schema": "nex.foreign-bundle/1", "platform": host + "-" + machine,
                         "entry": module.name, "exports": signatures, "notices": notices,
                         "files": [{"path": path.name, "sha256": sha(path.read_bytes())}
                                   for path in sorted(bundle.iterdir())]})
    pin = sha(manifest.read_bytes())
    bindings.write_text(template.replace("@PIN@", pin))
    write_json(output / "foreign.json", {"schema": "nex.foreign-host/1", "module_limit": 1,
        "resource_limit": 32, "resource_bytes": 67108864, "libraries": {
            "jetstream": {"directory": "./bundle", "manifest_sha256": pin, "exports": list(SYMBOLS)}}})
    run(compiler, "check", "--json")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("compiler", "resources", "nats", "nats-license", "endpoints", "output"):
        parser.add_argument("--" + option, type=Path, required=True)
    prepare(parser.parse_args())


if __name__ == "__main__":
    main()
