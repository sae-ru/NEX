---
status: current
applies_to: "language 0.30; Linux ARM64 and x86-64"
owner: repository
---

# Linux peripherals

The SDK ships an optional native provider in `share/nex/tools/linux_devices`.
It prepares a pinned library and NEX bindings for projects on Linux. Calls run
in the server realm with `!{task,ffi}`. The provider uses the existing foreign
bundle and SDK task boundary. Link and run it with a matching **language 0.30**
SDK and a C++20 toolchain. On Debian and Ubuntu the development packages are
`pkg-config libudev-dev libusb-1.0-0-dev libsystemd-dev`. Deployment needs the
distribution's matching shared libraries and its own device permissions.

## Prepare a provider

The operator supplies device aliases and permitted D-Bus methods. Start with
`{"schema":"nex.linux-devices/1"}` to run only the discovery example. A policy
for a particular machine can add entries like these:

```json
{
  "schema": "nex.linux-devices/1",
  "devices": {
    "acceptor": {
      "kind": "serial",
      "path": "/dev/serial/by-id/REPLACE_WITH_DEVICE_LINK",
      "baud": 9600,
      "data_bits": 8,
      "stop_bits": 1,
      "parity": "n",
      "rtscts": false
    },
    "scanner": {"kind": "hid", "path": "/dev/REPLACE_WITH_STABLE_HID_LINK"},
    "peripheral": {
      "kind": "usb", "vendor": 1234, "product": 5678, "port": "1-2.3",
      "interface": 0, "read_endpoint": 129, "write_endpoint": 1,
      "transfer": "bulk"
    }
  },
  "methods": {
    "network_state": {
      "bus": "system", "destination": "org.freedesktop.NetworkManager",
      "path": "/org/freedesktop/NetworkManager",
      "interface": "org.freedesktop.DBus.Properties", "member": "Get", "input": "ss"
    }
  }
}
```

Use the device's actual decimal USB vendor and product IDs. For USB give at
least one endpoint and identify the device by serial, physical port, or both.
The provider reports an ambiguous match. Use only an interface available for
userspace claims. It does not detach a kernel driver. For hidraw, the
application supplies the complete output report starting with its report ID
(zero for an unnumbered report). Use a read buffer large enough for one complete input report. Use a
stable operator-owned udev link for devices whose node number can change.

```sh
python3 "$SDK/share/nex/tools/linux_devices/prepare.py" \
  --sdk "$SDK" --policy ./policy.json --output ./terminal-io
cd terminal-io
"$SDK/bin/nex" run --foreign foreign.json --profile release
```

The preparer writes `linux_devices.nex`, the starter `main.nex`, the policy
inside the pinned bundle, the host grant `foreign.json` and build evidence.
It does not open devices or make D-Bus calls during preparation. Import
`"./linux_devices.nex"` from the application and keep the bundle and host
grant paired. Regenerate them when policy, SDK or platform changes.

## Source API

| Call | Result |
| --- | --- |
| `discover(kind, timeout_ms)` | `result<list<Device>>`. A udev snapshot for `"serial"`, `"hid"` or `"usb"`, with preferred device path, sysfs path, and any USB identity. Device inventory does not grant access. |
| `wait_change(kind, timeout_ms)` | `result<DeviceEvent>`. One udev event with action and device. This is a hint, not a durable event queue. Refresh inventory after a timeout or event. |
| `connect(alias, timeout_ms)` | `result<bool>`. Open the granted device and wait up to the deadline for it to appear. Call again to reconnect after removal. |
| `read(alias, maximum, timeout_ms)` | `result<bytes>`. Read up to 65,536 bytes. A serial read can return any available prefix. Its driver assembles protocol frames. |
| `write(alias, data, timeout_ms)` | `result<i64>`. Write 1–65,536 bytes. A partial HID/USB write fails without replay. Serial short writes retry only the same open connection's unwritten suffix. |
| `close(alias, timeout_ms)` | `result<bool>`. Release an open session. An already closed session returns `false`. |
| `dbus_call(alias, args, timeout_ms)` | `result<str>`. Invoke one granted D-Bus method, with primitive arguments encoded as strings and a JSON array of typed reply values. |

D-Bus calls take 0–16 arguments. The configured input signature admits
`s o g b y n q i u x t d`. Containers and variants in replies retain their
type, contained signature and values. Numeric reply values are decimal strings
to preserve their width, including unsigned 64-bit values. Unix FD passing and
D-Bus signal subscriptions are outside this provider. The caller can poll a
granted property, for example `dbus_call("network_state",
["org.freedesktop.NetworkManager", "State"], 1000)`.

The provider serializes operations on each alias. A timeout of 1–30,000 ms
also covers waiting for that alias's active operation. Structured task
cancellation interrupts a blocked read and preserves the parent diagnostic.
Read timeouts do not close a live connection. Removal invalidates it and reports
`E_DEVICE_DISCONNECTED`. A reconnect reopens the configured identity; it
does not repeat writes. For a timeout or cancellation during a write or
D-Bus method call, the remote outcome can be unknown. Reconcile it according
to the device or service protocol before retrying.

## Linux verification

Run `verify.py --sdk "$SDK"` from the provider directory with `dbus-run-session`
installed. It exercises the compiled API using two PTYs and a private session
bus. The optional CTest target is `task_linux_devices` when the Linux build
host has the development libraries and test bus. Real USB/HID payloads,
modem operations and physical hotplug events require the relevant hardware
and udev service. Chipset-specific protocols belong in application adapters.
