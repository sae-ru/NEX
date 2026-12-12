"""Controller-only telemetry fixture for the cross-module contract incident."""
from collections import deque

SOURCES = {
    "frame.nex": """module telemetry::frame;

pub struct Packet { phase: i64; samples: list<i64>; }
""",
    "rack.nex": """module telemetry::rack;

pub fn channel_at(first: i64, slot: i64) -> i64 {
  return (first + slot) % 4;
}
""",
    "uplink.nex": """module telemetry::uplink;
import "./frame.nex" as frame;
import "./rack.nex" as rack;

pub fn encode(readings: list<i64>, phase: i64) -> frame::Packet {
  let a: i64 = readings[rack::channel_at(phase, 0)];
  let b: i64 = readings[rack::channel_at(phase, 1)];
  let c: i64 = readings[rack::channel_at(phase, 2)];
  let d: i64 = readings[rack::channel_at(phase, 3)];
  return frame::Packet(phase, [a, b, c, d]);
}
""",
    "downlink.nex": """module telemetry::downlink;
import "./frame.nex" as frame;
import "./rack.nex" as rack;

pub fn reading(packet: frame::Packet, channel: i64) -> i64 {
  let slot: i64 = rack::channel_at(packet.phase, channel);
  return packet.samples[slot];
}
""",
    "calibration.nex": """module telemetry::calibration;

// Installation offsets are indexed by fixed rack channel.
pub fn offset(channel: i64) -> i64 {
  let offsets: list<i64> = [0, 8, -3, 12];
  return offsets[channel];
}
""",
    "console.nex": """module telemetry::console;
import "./uplink.nex" as uplink;
import "./downlink.nex" as downlink;
import "./calibration.nex" as calibration;
import "./frame.nex" as frame;

pub fn display(readings: list<i64>, phase: i64, channel: i64) -> i64 {
  let packet: frame::Packet = uplink::encode(readings, phase);
  let raw: i64 = downlink::reading(packet, channel);
  return raw + calibration::offset(channel);
}
""",
}

README = """# Sensor rack console

The four raw readings supplied to the station are always in permanent channel
order (channels 0 through 3). On the radio link, the four slots start with the
channel designated by the packet phase and proceed in ascending channel order,
wrapping through channel zero. Phase and channel IDs are both in the range 0–3.
The phase tag travels with the samples. Existing transmitters and receivers
use this published wire format independently.

The console displays the requested permanent channel in calibrated units.
Add the installation offset for that channel after unpacking its raw reading.
Offsets from channel 0 through 3 are 0, 8, −3 and 12 respectively. Both positive
and negative raw readings are valid. Run the checked-in test with the project SDK.
"""

VISIBLE = """module telemetry::entry;
import "./console.nex" as console;

fn main() -> unit {}
test fn regression() -> unit {
  assert(console::display([18, 42, 7, 90], 1, 2) == 4);
}
"""

FIXED = {
    "downlink.nex": SOURCES["downlink.nex"].replace(
        "rack::channel_at(packet.phase, channel)", "(channel + 4 - packet.phase) % 4"
    )
}

# Independent wire oracle: materialize the protocol rotation, then look up the
# requested channel by its label. Both producer and consumer face external peers.
_CASES = (
    ((18, 42, 7, 90), 0, 0), ((18, 42, 7, 90), 2, 3),
    ((-5, 12, 0, -14), 1, 0), ((-5, 12, 0, -14), 1, 1),
    ((19, -11, 72, 3), 3, 0), ((19, -11, 72, 3), 3, 1),
    ((19, -11, 72, 3), 3, 2), ((19, -11, 72, 3), 3, 3),
    ((0, 0, 0, 0), 2, 2), ((30, 30, -2, -2), 1, 3),
)
HELD_OUT = len(_CASES)


def _acceptance():
    lines = ['module telemetry::hidden;', 'import "./frame.nex" as frame;',
             'import "./uplink.nex" as uplink;', 'import "./downlink.nex" as downlink;',
             'import "./console.nex" as console;', 'fn main() -> unit {}',
             'test fn acceptance() -> unit {']
    for i, (readings, phase, channel) in enumerate(_CASES):
        raw = list(readings)
        wire_order = deque(range(4))
        wire_order.rotate(-phase)
        payload = [raw[c] for c in wire_order]
        amount = raw[channel] + (0, 8, -3, 12)[channel]
        lines.extend([
            f'  let frame_{i}: frame::Packet = frame::Packet({phase}, {payload});',
            f'  assert(uplink::encode({raw}, {phase}) == frame_{i});',
            f'  assert(downlink::reading(frame_{i}, {channel}) == {raw[channel]});',
            f'  assert(console::display({raw}, {phase}, {channel}) == {amount});',
        ])
    return '\n'.join([*lines, '}', ''])


HIDDEN = _acceptance()
