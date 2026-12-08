#!/usr/bin/env python3
"""Build and pin a Linux device provider for an explicit local application policy."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shlex
import shutil
import stat
import subprocess

HERE = Path(__file__).resolve().parent
EXPORTS = ("discover", "wait", "connect", "close", "read", "write", "bus")
BAUD = {1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def json_file(path, value):
    path.write_text(json.dumps(value, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def unique(items):
    result = {}
    for key, value in items:
        if key in result:
            raise ValueError(f"duplicate policy field {key}")
        result[key] = value
    return result


def text(value, pattern, label):
    if not isinstance(value, str) or not re.fullmatch(pattern, value, flags=re.ASCII):
        raise ValueError(f"invalid {label}")
    return value


def integer(value, minimum, maximum, label):
    if type(value) is not int or not minimum <= value <= maximum:
        raise ValueError(f"invalid {label}")
    return value


def fields(value, required, optional=()):
    if not isinstance(value, dict) or not set(required) <= value.keys() <= set(required) | set(optional):
        raise ValueError("unexpected or missing policy fields")


def device(alias, row):
    if not isinstance(row, dict):
        raise ValueError(f"device {alias} must be an object")
    kind = row.get("kind")
    if kind in ("serial", "hid"):
        fields(row, ("kind", "path"), ("baud", "data_bits", "stop_bits", "parity", "rtscts") if kind == "serial" else ())
        path = text(row["path"], r"/dev/[A-Za-z0-9_.:+/-]{1,240}", "device path")
        if any(part in ("", ".", "..") for part in path[5:].split("/")):
            raise ValueError("device path must be canonical within /dev")
        baud = integer(row.get("baud", 9600), 1200, 921600, "serial speed")
        bits = integer(row.get("data_bits", 8), 7, 8, "serial data bits")
        stop = integer(row.get("stop_bits", 1), 1, 2, "serial stop bits")
        parity = text(row.get("parity", "n"), r"[neo]", "serial parity")
        flow = row.get("rtscts", False)
        if baud not in BAUD or type(flow) is not bool:
            raise ValueError("unsupported baud rate or flow-control flag")
        return [alias, kind, path, baud, bits, stop, parity, flow, 0, 0, 0, 0, 0, "", "", False]
    if kind != "usb":
        raise ValueError(f"unsupported kind for {alias}")
    fields(row, ("kind", "vendor", "product", "interface"),
           ("serial", "port", "read_endpoint", "write_endpoint", "transfer"))
    serial = text(row.get("serial", ""), r"[ -~]{0,128}", "USB serial")
    port = text(row.get("port", ""), r"(?:[0-9]{1,3}-[0-9]{1,3}(?:\.[0-9]{1,3}){0,7})?", "USB port")
    if not serial and not port:
        raise ValueError("USB identity requires a serial number or a physical port")
    read_endpoint = integer(row.get("read_endpoint", 0), 0, 255, "USB read endpoint")
    write_endpoint = integer(row.get("write_endpoint", 0), 0, 255, "USB write endpoint")
    if (read_endpoint and not 129 <= read_endpoint <= 143 or
            write_endpoint and not 1 <= write_endpoint <= 15 or not (read_endpoint or write_endpoint)):
        raise ValueError("grant at least one USB endpoint with the matching direction")
    transfer = text(row.get("transfer", "bulk"), r"bulk|interrupt", "USB transfer type")
    return [alias, kind, "", 0, 0, 0, "n", False,
            integer(row["vendor"], 1, 65535, "USB vendor"),
            integer(row["product"], 0, 65535, "USB product"),
            integer(row["interface"], 0, 255, "USB interface"),
            read_endpoint, write_endpoint, serial, port, transfer == "interrupt"]


def bus(alias, row):
    fields(row, ("bus", "destination", "path", "interface", "member"), ("input",))
    bus = text(row["bus"], r"system|session", "D-Bus selection")
    return [alias, bus == "session",
            text(row["destination"], r"[A-Za-z_-][A-Za-z0-9_-]*(?:\.[A-Za-z_-][A-Za-z0-9_-]*){1,16}", "D-Bus service"),
            text(row["path"], r"/(?:[A-Za-z0-9_]+(?:/[A-Za-z0-9_]+){0,32})?", "D-Bus path"),
            text(row["interface"], r"[A-Za-z_][A-Za-z0-9_]*(?:\.[A-Za-z_][A-Za-z0-9_]*){1,16}", "D-Bus interface"),
            text(row["member"], r"[A-Za-z_][A-Za-z0-9_]{0,254}", "D-Bus member"),
            text(row.get("input", ""), r"[sogbynqiuxtd]{0,16}", "D-Bus input signature")]


def policy(path):
    descriptor = os.open(path, os.O_RDONLY | os.O_CLOEXEC | os.O_NOFOLLOW | os.O_NONBLOCK)
    with os.fdopen(descriptor, "rb") as source:
        if not stat.S_ISREG(os.fstat(source.fileno()).st_mode):
            raise ValueError("expected a regular device policy file")
        data = source.read(65537)
    if len(data) > 65536:
        raise ValueError("policy exceeds 65536 bytes")
    value = json.loads(data, object_pairs_hook=unique)
    fields(value, ("schema",), ("devices", "methods"))
    if value["schema"] != "nex.linux-devices/1":
        raise ValueError("unsupported policy schema")
    prepared = []
    for key, parse in (("devices", device), ("methods", bus)):
        rows = value.get(key, {})
        if not isinstance(rows, dict) or len(rows) > 32:
            raise ValueError(f"{key} must contain 0..32 aliases")
        prepared.append([parse(text(alias, r"[a-zA-Z0-9_.-]{1,64}", "policy alias"), row)
                         for alias, row in sorted(rows.items())])
    return value, *prepared


def header(signatures, devices, methods):
    lines = ["#pragma once", "#include <array>"]
    for name, sha in signatures.items():
        lines.append(f'#define PIN_{name.upper()} "{sha}"')
    lines.append(f"inline constexpr std::array<nexlinux::DeviceSpec, {len(devices)}> operatorDevices{{{{")
    for alias, kind, path, baud, bits, stop, parity, flow, vid, pid, interface, read, write, serial, port, interrupt in devices:
        data = [json.dumps(alias), "nexlinux::Kind::" + kind.title(), json.dumps(path), str(baud), str(bits),
                str(stop), "'" + parity + "'", json.dumps(flow), str(vid), str(pid), str(interface),
                str(read), str(write), json.dumps(serial), json.dumps(port), json.dumps(interrupt)]
        lines.append("  {" + ", ".join(data) + "},")
    lines.append("}};")
    lines.append(f"inline constexpr std::array<nexlinux::BusSpec, {len(methods)}> operatorBus{{{{")
    for row in methods:
        lines.append("  {" + ", ".join(json.dumps(value) for value in row) + "},")
    lines.append("}};")
    return "\n".join(lines) + "\n"


def prepare(args):
    machine = platform.machine()
    if platform.system() != "Linux" or machine not in ("aarch64", "x86_64"):
        raise ValueError("Linux device provider requires Linux ARM64 or x86-64")
    value, devices, methods = policy(args.policy)
    sdk = args.sdk.resolve(strict=True)
    compiler = sdk / "bin/nex"
    resources = sdk / "share/nex"
    out = args.output.absolute()
    out.mkdir()
    evidence = out / "evidence"
    evidence.mkdir()
    environment = {**os.environ, "NEX_RESOURCE_DIR": str(resources)}

    def run(label, *argv):
        command = list(map(str, argv))
        result = subprocess.run(command, cwd=out, env=environment,
                                capture_output=True, text=True, timeout=180)
        (evidence / (label + ".stdout")).write_text(result.stdout)
        (evidence / (label + ".stderr")).write_text(result.stderr)
        if result.returncode:
            raise RuntimeError(f"{label} exited {result.returncode}: {result.stderr[-4000:] or result.stdout[-4000:]}")
        return result.stdout

    doctor = json.loads(run("doctor", compiler, "doctor", "--json"))
    if doctor.get("language") != "0.30":
        raise ValueError("Linux device provider requires a NEX language 0.30 SDK")
    json_file(out / "nex.json", {"schema": "nex.project/1", "language": "0.30", "entry": "main.nex"})
    template = (HERE / "linux_devices.nex.in").read_text()
    bindings = out / "linux_devices.nex"
    bindings.write_text(template.replace("@PIN@", "0" * 64))
    (out / "main.nex").write_bytes((HERE / "main.nex").read_bytes())
    run("check-template", compiler, "check", "--json")
    signatures = {}
    for name in EXPORTS:
        signature = json.loads(run("signature-" + name, compiler, "ffi", "--symbol", "linux_devices::" + name + "_raw", "--json"))
        normalized = json.dumps(signature, ensure_ascii=False, sort_keys=True, separators=(",", ":"))
        signatures[name] = hashlib.sha256(normalized.encode()).hexdigest()
    (out / "operator_devices.h").write_text(header(signatures, devices, methods))

    cxx = args.cxx or doctor["native_compiler"]
    packages = ("libudev", "libusb-1.0", "libsystemd")
    includes = shlex.split(run("pkg-cflags", "pkg-config", "--cflags", *packages))
    libraries = shlex.split(run("pkg-libs", "pkg-config", "--libs", *packages))
    bundle = out / "bundle"
    bundle.mkdir()
    module = bundle / "module.so"
    run("compile-module", cxx, "-std=c++20", "-O2", "-Wall", "-Wextra", "-pthread", "-shared", "-fPIC",
        "-fvisibility=hidden", "-Wl,-z,defs", "-I" + str(resources / "runtime"), "-I" + str(out), *includes,
        *(HERE / name for name in ("module.cpp", "devices.cpp", "dbus.cpp")), "-o", module, *libraries)
    (bundle / "NOTICE").write_text(
        "NEX Linux device provider (MIT). Links to system libudev, libsystemd and libusb.\n"
        "Those shared libraries are installed and licensed separately by the Linux distribution.\n")
    shutil.copyfile(resources / "LICENSE", bundle / "LICENSE")
    json_file(bundle / "policy.json", value)
    manifest = bundle / "manifest.json"
    json_file(manifest, {"schema": "nex.foreign-bundle/1",
                         "platform": "linux-arm64" if machine == "aarch64" else "linux-x86_64",
                         "entry": module.name, "exports": signatures, "notices": ["NOTICE", "LICENSE"],
                         "files": [{"path": name, "sha256": digest(bundle / name)}
                                   for name in (module.name, "NOTICE", "LICENSE", "policy.json")]})
    pin = digest(manifest)
    bindings.write_text(template.replace("@PIN@", pin))
    json_file(out / "foreign.json", {"schema": "nex.foreign-host/1", "module_limit": 1,
                                    "libraries": {"linux_devices": {"directory": "./bundle", "manifest_sha256": pin,
                                                                    "exports": list(EXPORTS)}}})
    run("check-pinned", compiler, "check", "--json")
    catalogue = json.loads(run("catalogue", compiler, "foreign", out / "foreign.json", "--json"))
    if catalogue.get("module_initialization") is not False:
        raise RuntimeError("catalogue check unexpectedly initialized the native provider")
    json_file(evidence / "report.json", {"schema": "nex.linux-devices-preparation/1", "ok": True,
                                         "compiler_sha256": digest(compiler), "manifest_sha256": pin,
                                         "module_sha256": digest(module), "module_initialized": False})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", type=Path, required=True)
    parser.add_argument("--policy", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--cxx")
    args = parser.parse_args()
    try:
        prepare(args)
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
