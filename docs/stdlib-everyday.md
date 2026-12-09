# Standard libraries for applications

Use the regular NEX imports below. View the installed module inventory with
`nex describe --field standard_library.modules --json`. All additions use
ordinary source syntax and retain the previous dependencies of existing modules.

See [CLI, files, packages and SQL](stdlib-application.md) for the application APIs.

## Dates and time

```nex
import "std/time.nex" as time;
import "std/time_zone.nex" as zones;

server fn example() -> unit !{io} {
  let start: time::Tick = time::monotonic();
  let instant: time::Instant = unwrap(time::parse_iso8601("2026-12-07T14:30:00+03:00"));
  print(unwrap(time::format_utc(instant)));
  print(unwrap(zones::format_iana("America/New_York", instant)));
  print(unwrap(time::elapsed(start, time::monotonic())));
}
```

- `Instant(seconds, nanoseconds)` stores Unix seconds and a nonnegative
  fractional nanosecond. `now_utc()` samples the wall clock in milliseconds
  and returns an `Instant`. Wall time can jump when the system clock changes.
- `monotonic()` and `elapsed(start, finish)` measure time in nanoseconds,
  with the resolution of the host timer. Compare ticks from the same process or
  browser context. These clocks require the `io` effect.
- `parse_date` and `format_date` use four-digit Gregorian dates. Timestamp
  parsing accepts the extended Internet profile with seconds, an explicit `Z`
  or `±HH:MM` offset and an optional 1–9 digit fraction. Leap seconds,
  offsetless timestamps, week dates and ordinal dates are outside this API.
  `format_utc` emits canonical UTC, with trailing fractional zeros removed.
  Use `time_format::normalize_iso8601_utc` from `std/time_format.nex` when
  the output must preserve the original fractional width, such as `.1200`.
- `iana_offset`, `iana_local` and `format_iana` use the host's ICU time zone
  data, including IANA daylight-saving rules. Unknown zone IDs return a result
  error. For a fixed offset or explicitly supplied zone data, use
  `fixed_offset` or `parse_tzif`. The deterministic TZif reader uses the
  stored transitions. With a recurring footer it reports `E_TZIF_RANGE`
  past the last recorded transition. Use `iana_*` for recurring future rules.
  `load_tzif` reads a deployment-provided file through the normal file grant.

## Application modules

| Import | Operations |
| --- | --- |
| `std/path.nex` | Lexical slash-separated paths, including on Windows. Normalize, join, detect absolute paths, get basename, parent and extension. |
| `std/glob.nex` | Match paths with `*`, one Unicode scalar with `?` and whole-directory segments with `**`. |
| `std/fs.nex` | Metadata via `stat`, bounded directory listing and traversal, and filesystem globbing. |
| `std/regex.nex` | ICU full match and search with numbered capture spans in Unicode scalar indices. |
| `std/unicode.nex` | NFC, NFD, NFKC, NFKD and collation using an explicit BCP 47 tag. |
| `std/bigint.nex` | Signed decimal parse and format, comparison, addition, subtraction, multiplication and quotient/remainder with truncation toward zero. |
| `std/fixed_decimal.nex` | Exact decimal coefficients and explicit scale. Arithmetic, comparison and division with a requested scale and rounding mode. |
| `std/archive.nex` | Pack and unpack regular files as ZIP or tar, and compress or decompress gzip into bounded byte buffers. |
| `std/xml.nex` | Parse UTF-8 XML into start, attribute, text and end events. DTDs are outside this interface. |
| `std/toml.nex` | Parse TOML 1.0 and decode a document into a caller-provided typed record. |
| `std/random.nex`, `std/uuid.nex` | OS random bytes, bounded unbiased integers and UUIDv4. |
| `std/log.nex` | Build structured events and emit one UTC-stamped JSON object per line to stdout. |
| `std/process.nex` | Run an explicitly configured executable with literal arguments on macOS/Linux/Windows, or [stream stdin, stdout and stderr](streaming-process.md) on macOS and Linux. |

Directory functions require the same `fs` effect and pinned root as ordinary
file operations. `.` denotes the root. Paths returned by a listing are relative
to that root and sorted by UTF-8 bytes. A symlink or reparse point has a metadata
kind of `symlink` and traversal does not enter it. Metadata fields include the
size of regular files and UTC modification time in Unix seconds. The maximum
depth is 32 and a scan returns at most 4096 entries. `walk(path, 0, limit)`
lists immediate children.

Regex returns an empty list when no match exists. The first span is the full
match and the remaining spans are numbered captures. An unmatched capture is
`(-1, -1)`. The matcher has pattern, input, stack and step limits. Collation,
ICU regex and IANA conversions depend on the ICU data on the deployment host.
The native adapters use system ICU on macOS, packaged shared ICU 60 or later
on Linux, and the Windows ICU C API when available. Missing functions return
`E_ICU_UNAVAILABLE`.

Big integers allow up to 4096 digits. Decimals retain up to 1024 fractional
digits. Decimal division supports `TowardZero`, `HalfEven`, and `HalfAway`,
where `HalfAway` resolves ties away from zero. Use a declared scale and rounding
mode when calculating money. `std/decimal.nex` retains its existing
`parse_i64` contract and dependency pin.

Archive operations require system libarchive and XML uses system Expat.
Archive APIs operate on data in memory and return names and bytes. Use an
explicit `output_limit` up to 32 MiB. TOML uses toml++ and represents integers
as decimal strings in the intermediate JSON, matching NEX's typed JSON
contract. TOML date and time values become strings.

To authorize a child process on macOS or Linux, set an operator-owned environment variable
such as `NEX_PROCESS_TOOL_ECHO=/bin/echo` and call
`process::run("ECHO", ["literal argument"], 3000, 65536)` from a native CLI
entry. Child arguments pass directly to the configured executable and the
child receives an empty environment and closed input. The call limits elapsed
time and total captured bytes. HTTP request execution cannot use this grant.
On Windows the grant is an absolute executable path and the process runs in a Windows job. System randomness and UUIDs use
independent OS providers.

Calendar arithmetic, clock sampling, lexical paths, glob matching, exact
numbers and log formatting work in both the native and TypeScript backends.
Host filesystem, process, ICU, XML, TOML and archive adapters are server APIs.
