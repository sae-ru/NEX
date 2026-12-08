#!/usr/bin/env python3
"""Exercise the public provider API with PTYs and an isolated session bus."""
import argparse
import contextlib
import json
import os
from pathlib import Path
import pty
import select
import signal
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
PREFIX = 'module verify_devices;\nimport "./linux_devices.nex" as dev;\n'

NORMAL = PREFIX + """
server fn await_file(name: str) -> unit !{task,fs} {
  while !is_ok(file_read_text(name)) { task_yield(); }
}

server fn main() -> unit !{task,ffi,fs,io} {
  assert(is_ok(dev::discover("serial", 2000)));
  assert(is_ok(dev::discover("hid", 2000)));
  assert(is_ok(dev::discover("usb", 2000)));
  let event: result<dev::DeviceEvent> = dev::wait_change("hid", 40);
  assert(is_ok(event) || error_code(event) == "E_DEVICE_TIMEOUT");
  assert(error_code(dev::connect("unconfigured", 20)) == "E_DEVICE_GRANT");
  assert(error_code(dev::connect("bad-hid", 100)) == "E_DEVICE_IO");
  assert(error_code(dev::connect("missing-usb", 100)) == "E_DEVICE_TIMEOUT");
  assert(unwrap(dev::connect("serial", 1000)));
  assert(unwrap(dev::write("serial", utf8_bytes("send"), 1000)) == 4);
  assert(unwrap(dev::read("serial", 16, 2000)) == utf8_bytes("reply"));
  assert(error_code(dev::read("serial", 16, 80)) == "E_DEVICE_TIMEOUT");

  assert(unwrap(file_write_text("disconnect", "ready")));
  await_file("disconnected");
  assert(error_code(dev::read("serial", 16, 1000)) == "E_DEVICE_DISCONNECTED");
  assert(error_code(dev::connect("serial", 80)) == "E_DEVICE_TIMEOUT");

  assert(unwrap(file_write_text("reconnect", "ready")));
  assert(unwrap(dev::connect("serial", 2000)));
  assert(unwrap(dev::write("serial", utf8_bytes("again"), 1000)) == 5);
  assert(unwrap(dev::read("serial", 16, 2000)) == utf8_bytes("restored"));
  assert(unwrap(dev::close("serial", 1000)));
  assert(!unwrap(dev::close("serial", 1000)));
  assert(unwrap(dev::connect("serial", 1000)));
  assert(unwrap(dev::close("serial", 1000)));

  print(unwrap(dev::dbus_call("names", [], 1000)));
  print(unwrap(dev::dbus_call("credentials", ["org.freedesktop.DBus"], 1000)));
  assert(error_code(dev::dbus_call("credentials", ["com.example.Absent"], 1000)) == "E_DBUS_REMOTE");
  assert(error_code(dev::dbus_call("credentials", [], 1000)) == "E_DBUS_ARGUMENT");
  assert(error_code(dev::dbus_call("unconfigured", [], 1000)) == "E_DEVICE_GRANT");
  print("LINUX_DEVICES_OK");
}
"""

CANCEL = PREFIX + """
server fn main() -> unit !{task,ffi,fs,throw} {
  assert(unwrap(dev::connect("serial", 1000)));
  with_tasks(1, server fn(scope: task_scope) -> unit !{task,ffi,fs,throw} {
    let child: task<result<bytes>> = task_spawn(scope, server fn() -> result<bytes> !{task,ffi,fs} {
      assert(unwrap(file_write_text("reading", "ready")));
      return dev::read("serial", 16, 30000);
    });
    while !is_ok(file_read_text("reading")) { task_yield(); }
    var observed: bool = false;
    while !observed {
      let probe: result<bool> = dev::connect("serial", 40);
      observed = !is_ok(probe) && error_code(probe) == "E_DEVICE_TIMEOUT";
      task_yield();
    }
    assert(unwrap(file_write_text("blocked", "ready")));
    while !is_ok(file_read_text("cancel")) { task_yield(); }
    assert(task_cancel(child));
    task_wait(child);
  });
}
"""


def run(args, **kwargs):
    result = subprocess.run(args, capture_output=True, text=True, timeout=180, **kwargs)
    if result.returncode:
        raise RuntimeError((args, result.returncode, result.stdout[-4000:], result.stderr[-4000:]))
    return result.stdout


def method(name, signature=""):
    return {"bus": "session", "destination": "org.freedesktop.DBus",
            "path": "/org/freedesktop/DBus", "interface": "org.freedesktop.DBus",
            "member": name, "input": signature}


def wait_until(predicate, process, timeout=90):
    end = time.monotonic() + timeout
    while not predicate():
        if process.poll() is not None:
            raise RuntimeError(process.communicate())
        if time.monotonic() >= end:
            raise TimeoutError("fixture did not reach the next stage")
        time.sleep(0.01)


def expect(master, value, process):
    received = b""
    while len(received) < len(value):
        wait_until(lambda: bool(select.select([master], [], [], 0)[0]), process)
        received += os.read(master, len(value) - len(received))
        if not received:
            raise RuntimeError("PTY closed prematurely")
    assert received == value, (received, value)


def collect(process, name, expected_exit):
    stdout, stderr = process.communicate(timeout=90)
    if process.returncode != expected_exit:
        raise RuntimeError((name, process.returncode, stdout[-6000:], stderr[-6000:]))
    try:
        return json.loads(stdout)
    except json.JSONDecodeError as error:
        raise RuntimeError((name, stdout[-6000:], stderr[-6000:])) from error


def stop(process):
    if process.poll() is None:
        os.killpg(process.pid, signal.SIGKILL)
        process.communicate(timeout=10)


def terminal(stack):
    master, slave = pty.openpty()
    stack.callback(os.close, slave)
    return master, os.ttyname(slave)


def verify(args, root, aliases):
    if args.sdk:
        sdk = args.sdk.resolve()
    else:
        sdk = root / "sdk"
        (sdk / "bin").mkdir(parents=True)
        (sdk / "share").mkdir()
        (sdk / "bin/nex").symlink_to(args.compiler.resolve())
        (sdk / "share/nex").symlink_to(args.resources.resolve())

    project = root / "project"
    files = root / "files"
    files.mkdir()
    serial_link = aliases / "port"
    config = root / "policy.json"
    config.write_text(json.dumps({
        "schema": "nex.linux-devices/1",
        "devices": {
            "serial": {"kind": "serial", "path": str(serial_link), "baud": 115200},
            "bad-hid": {"kind": "hid", "path": "/dev/null"},
            "missing-usb": {"kind": "usb", "vendor": 65534, "product": 65534, "interface": 0,
                            "port": "255-255", "read_endpoint": 129},
        },
        "methods": {"names": method("ListNames"), "credentials": method("GetConnectionCredentials", "s")},
    }))
    command = [sys.executable, "-B", HERE / "prepare.py", "--sdk", sdk,
               "--policy", config, "--output", project]
    if args.cxx:
        command.extend(("--cxx", args.cxx))
    run(command)
    manifest = json.loads((project / "bundle/manifest.json").read_text())
    assert "LICENSE" in manifest["notices"]
    assert (project / "bundle/LICENSE").read_bytes() == (sdk / "share/nex/LICENSE").read_bytes()
    executable = sdk / "bin/nex"
    main_source = project / "main.nex"
    environment = {**os.environ, "NEX_FILES_ROOT": str(files), "NEX_FILES_WRITE": "1",
                   "NEX_RESOURCE_DIR": str(sdk / "share/nex")}
    native = [executable, "run", "--foreign", "foreign.json", "--profile", "release",
              "--task-workers", "1", "--task-steps", "50000000", "--task-timeout-ms", "12000", "--json"]
    with contextlib.ExitStack() as stack:
        first, path = terminal(stack)
        serial_link.symlink_to(path)
        first_open = True
        second = None
        main_source.write_text(NORMAL)
        process = subprocess.Popen(["dbus-run-session", "--", *native], cwd=project, env=environment,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, start_new_session=True)
        try:
            expect(first, b"send", process)
            os.write(first, b"reply")
            wait_until((files / "disconnect").exists, process)
            os.close(first)
            first_open = False
            serial_link.unlink()
            (files / "disconnected").touch()
            wait_until((files / "reconnect").exists, process)
            second, path = terminal(stack)
            serial_link.symlink_to(path)
            expect(second, b"again", process)
            os.write(second, b"restored")
            report = collect(process, "normal", 0)
            first_line, second_line, marker = report["stdout"].splitlines()
            names = json.loads(first_line)
            assert any(value["value"] == "org.freedesktop.DBus" for value in names[0]["value"]), names
            credentials = json.loads(second_line)
            assert credentials[0]["signature"] == "{sv}" and credentials[0]["value"], credentials
            assert marker == "LINUX_DEVICES_OK"
            print("PASS: discovery, serial I/O, timeout, disconnect, reconnect, D-Bus array and variant", flush=True)
        finally:
            stop(process)
            if first_open:
                os.close(first)
            if second is not None:
                os.close(second)

    with contextlib.ExitStack() as stack:
        serial_link.unlink()
        master, path = terminal(stack)
        stack.callback(os.close, master)
        serial_link.symlink_to(path)
        main_source.write_text(CANCEL)
        process = subprocess.Popen(native, cwd=project, env=environment, stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE, text=True)
        try:
            wait_until((files / "blocked").exists, process)
            start = time.monotonic()
            (files / "cancel").touch()
            report = collect(process, "cancel", 70)
            assert time.monotonic() - start < 3, report["task_execution"]
            diagnostics = report["native_diagnostics"]["diagnostics"]
            assert [item["report"]["code"] for item in diagnostics] == ["E_CANCELLED"], diagnostics
            print("PASS: structured task cancellation interrupted a blocked serial read", flush=True)
        finally:
            stop(process)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--sdk", type=Path)
    target.add_argument("--compiler", type=Path)
    parser.add_argument("--resources", type=Path)
    parser.add_argument("--cxx")
    args = parser.parse_args()
    if args.compiler and not args.resources:
        parser.error("--compiler requires --resources")
    with tempfile.TemporaryDirectory(prefix="nex-linux-devices-") as root, \
            tempfile.TemporaryDirectory(prefix="nex-pty-", dir="/dev/shm") as aliases:
        verify(args, Path(root), Path(aliases))


if __name__ == "__main__":
    main()
