"""Grey print-proof calculation for a translucent RGB swatch on coloured paper."""
from fractions import Fraction

README = """# Print proof

A print shop displays an 8-bit grey preview of a translucent RGB ink over
coloured paper. Swatch and paper are packed integers 0xRRGGBB (decimal inputs
are equivalent). Opacity is an integer: 0 shows paper, 255 shows ink. Values
outside that range saturate at the nearest endpoint.

The channels use straight alpha. For each channel, take the weighted average
of ink and paper at that opacity, then round to the nearest whole channel
level. Convert those three levels to grey with red, green and blue weights
299/1000, 587/1000 and 114/1000 and round once more. Ties are rounded up.
Retain the public function signatures and this two-stage rounding contract.
"""

SOURCES = {
    "packing.nex": """module press::packing;

pub struct Rgb { red: i64; green: i64; blue: i64; }

pub fn unpack(packed: i64) -> Rgb {
  return Rgb(packed / 65536 % 256, packed / 256 % 256, packed % 256);
}
""",
    "weights.nex": """module press::weights;

pub fn opacity(level: i64) -> i64 {
  if level < 0 { return 0; }
  if level > 255 { return 255; }
  return level;
}

pub fn nearest_channel(numerator: i64) -> i64 {
  return (numerator + 127) / 255;
}
""",
    "channel.nex": """module press::channel;
import "./weights.nex" as weights;

pub fn sample(ink: i64, paper: i64, coverage: i64) -> i64 {
  let front: i64 = ink * coverage;
  let back: i64 = paper * (255 - coverage);
  return weights::nearest_channel(front) + weights::nearest_channel(back);
}
""",
    "composite.nex": """module press::composite;
import "./packing.nex" as packing;
import "./weights.nex" as weights;
import "./channel.nex" as channel;

pub fn on_paper(ink: packing::Rgb, sheet: packing::Rgb, level: i64) -> packing::Rgb {
  let alpha: i64 = weights::opacity(level);
  return packing::Rgb(channel::sample(ink.red, sheet.red, alpha),
                      channel::sample(ink.green, sheet.green, alpha),
                      channel::sample(ink.blue, sheet.blue, alpha));
}
""",
    "perception.nex": """module press::perception;
import "./packing.nex" as packing;

pub fn grey(rgb: packing::Rgb) -> i64 {
  let scaled: i64 = rgb.red * 299 + rgb.green * 587 + rgb.blue * 114;
  return (scaled + 500) / 1000;
}
""",
    "preview.nex": """module press::preview;
import "./packing.nex" as packing;
import "./composite.nex" as composite;
import "./perception.nex" as perception;

pub fn grey_level(ink: i64, paper: i64, opacity: i64) -> i64 {
  let foreground: packing::Rgb = packing::unpack(ink);
  let background: packing::Rgb = packing::unpack(paper);
  let flat: packing::Rgb = composite::on_paper(foreground, background, opacity);
  return perception::grey(flat);
}
""",
}

FIXED = {"channel.nex": SOURCES["channel.nex"].replace(
    "weights::nearest_channel(front) + weights::nearest_channel(back)",
    "weights::nearest_channel(front + back)")}

VISIBLE = """module press::entry;
import "./preview.nex" as preview;

fn main() -> unit {}
test fn regression() -> unit {
  assert(preview::grey_level(12498118, 6379625, 77) == 121);
}
"""

# Packed RGB examples include opposite rounding errors, channel extremes,
# opacity saturation, and pure-channel grey conversion at a midpoint.
CASES = (
    (0x897800, 0xCE1FA7, 159), (0xD185B0, 0xDA175F, 46),
    (0, 0xFFFFFF, 128), (0xFFFFFF, 0, 127), (0x7F8081, 0x0080FF, 17),
    (0xABCDEF, 0x6C205D, -5), (0xABCDEF, 0x6C205D, 377),
    (0x00FF00, 0xFF0000, 0), (0x0000FA, 0x123456, 255),
    (0x0000FA, 0x0000FA, 77), (0x147F37, 0x7729F1, 193),
    (0x9FA0A1, 0x9F9E9D, 127), (0x224466, 0xAA9988, 128),
)
HELD_OUT = len(CASES)


def expected(ink, paper, opacity):
    alpha = Fraction(max(0, min(255, opacity)), 255)
    channels = []
    for shift in (16, 8, 0):
        foreground = (ink >> shift) & 255
        background = (paper >> shift) & 255
        channels.append(int(alpha * foreground + (1 - alpha) * background + Fraction(1, 2)))
    luma = sum(Fraction(weight, 1000) * value for weight, value in zip((299, 587, 114), channels))
    return int(luma + Fraction(1, 2))


HIDDEN = ('module press::hidden;\nimport "./preview.nex" as preview;\n\n'
          'fn main() -> unit {}\ntest fn acceptance() -> unit {\n' +
          ''.join(f'  assert(preview::grey_level({ink}, {paper}, {alpha}) == {expected(ink, paper, alpha)});\n'
                  for ink, paper, alpha in CASES) + '}\n')
