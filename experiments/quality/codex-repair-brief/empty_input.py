"""Bike-dock occupancy panel with intermittent telemetry."""

README = """# Dock board

The station display replays packets of occupancy readings in arrival order.
A packet's newest sample in the range 0 through 100 is its observation.
Out-of-range readings are ignored. A packet with no usable samples counts
as one missed poll, including when it contains no samples at all.

An observation replaces the previous displayed percentage and clears the
consecutive miss counter. The board holds the previous display for two
consecutive missed polls. Starting at the third miss it shows the station's
configured fallback. The miss count saturates at three. An empty replay
does not advance time. A board resumed between polls must behave exactly as
if the two batches of packets had been delivered together.
"""

SOURCES = {
    "model.nex": """module dock::model;

pub struct Display { percent: i64; misses: i64; }
pub struct Observation { found: bool; percent: i64; }
""",
    "decode.nex": """module dock::decode;
import "./model.nex" as model;

pub fn latest(packet: list<i64>) -> model::Observation {
  var sample: model::Observation = model::Observation(false, 0);
  var cursor: i64 = 0;
  while cursor < len(packet) {
    let value: i64 = packet[cursor];
    if value >= 0 && value <= 100 {
      sample = model::Observation(true, value);
    }
    cursor = cursor + 1;
  }
  return sample;
}
""",
    "retention.nex": """module dock::retention;
import "./model.nex" as model;

pub fn advance(prior: model::Display, sample: model::Observation, fallback: i64) -> model::Display {
  if sample.found { return model::Display(sample.percent, 0); }
  let missed: i64 = prior.misses + 1;
  if missed >= 3 { return model::Display(fallback, 3); }
  return model::Display(prior.percent, prior.misses);
}
""",
    "replay.nex": """module dock::replay;
import "./model.nex" as model;
import "./decode.nex" as decode;
import "./retention.nex" as retention;

pub fn resume(prior: model::Display, packets: list<list<i64>>, fallback: i64) -> model::Display {
  var state: model::Display = prior;
  var index: i64 = 0;
  while index < len(packets) {
    state = retention::advance(state, decode::latest(packets[index]), fallback);
    index = index + 1;
  }
  return state;
}
""",
    "panel.nex": """module dock::panel;
import "./model.nex" as model;
import "./replay.nex" as replay;

pub fn occupancy_percent(previous: i64, missed: i64, packets: list<list<i64>>, fallback: i64) -> i64 {
  let current: model::Display = replay::resume(model::Display(previous, missed), packets, fallback);
  return current.percent;
}
""",
}

VISIBLE = """module dock::entry;
import "./panel.nex" as panel;

fn main() -> unit {}

test fn regression() -> unit {
  let packets: list<list<i64>> = [[], []];
  assert(panel::occupancy_percent(68, 1, packets, 12) == 12);
}
"""

FIXED = {"retention.nex": SOURCES["retention.nex"].replace(
    "model::Display(prior.percent, prior.misses)", "model::Display(prior.percent, missed)")}

# Each row is (prior display, prior missed polls, packet stream, fallback).
_CASES = (
    (43, 1, [], 10), (88, 0, [[]], 7), (55, 1, [[101, -2]], 28),
    (55, 2, [[101, -2]], 28), (77, 0, [[], [], []], 18),
    (50, 0, [[], [-1], [110], []], 40), (9, 3, [[0]], 9),
    (42, 1, [[-1, 82, 0, 145]], 22), (8, 0, [[75, -1, 100, 200], [], []], 35),
    (72, 2, [[], [32, 89], []], 0), (64, 2, [[77], [], [], []], 9),
    (44, 0, [[], [], [21]], 11), (5, 3, [[], [-1], [39, -5], []], 5),
)
HELD_OUT = len(_CASES)


def _oracle(previous, missed, packets, fallback):
    # Locate the final valid reading and count packets after it independently
    # of the production state machine.
    seen = [(index, v) for index, packet in enumerate(packets) for v in packet if 0 <= v <= 100]
    if seen:
        index, value = seen[-1]
        age = len(packets) - index - 1
    else:
        value, age = previous, missed + len(packets)
    return (fallback if age >= 3 else value, min(3, age))


def _acceptance():
    lines = ['module dock::hidden;', 'import "./panel.nex" as panel;', 'import "./model.nex" as m;',
             'import "./replay.nex" as replay;', 'fn main() -> unit {}', 'test fn acceptance() -> unit {']
    for index, (previous, missed, packets, fallback) in enumerate(_CASES):
        value, age = _oracle(previous, missed, packets, fallback)
        name = f"packets_{index}"
        lines.extend([
            f"  let {name}: list<list<i64>> = {packets};",
            f"  assert(panel::occupancy_percent({previous}, {missed}, {name}, {fallback}) == {value});",
            f"  assert(replay::resume(m::Display({previous}, {missed}), {name}, {fallback}) == m::Display({value}, {age}));",
        ])
    return "\n".join([*lines, "}", ""])


HIDDEN = _acceptance()
