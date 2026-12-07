"""Consume the new SDK modules through ordinary import, test and build commands."""
import gzip
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest
import zipfile

COMPILER = Path(sys.argv.pop(1)).resolve()

SOURCE = r'''
module everyday;
import "std/time.nex" as time;
import "std/time_format.nex" as time_format;
import "std/time_zone.nex" as zones;
import "std/path.nex" as path;
import "std/glob.nex" as glob;
import "std/fs.nex" as fs;
import "std/regex.nex" as regex;
import "std/unicode.nex" as unicode;
import "std/bigint.nex" as big;
import "std/fixed_decimal.nex" as decimal;
import "std/archive.nex" as archive;
import "std/toml.nex" as toml;
import "std/xml.nex" as xml;
import "std/random.nex" as random;
import "std/uuid.nex" as uuid;
import "std/process.nex" as process;
import "std/log.nex" as log;

test fn portable() -> unit !{io} {
  let instant: time::Instant = unwrap(time::parse_iso8601("2024-02-29T23:59:59.123456789-03:30"));
  assert(unwrap(time::format_utc(instant)) == "2024-03-01T03:29:59.123456789Z");
  assert(unwrap(time::format_utc(unwrap(time::parse_iso8601("9999-12-31T23:59:59Z")))) == "9999-12-31T23:59:59Z");
  assert(unwrap(time::format_utc(unwrap(time::parse_iso8601("0000-01-01T00:00:00Z")))) == "0000-01-01T00:00:00Z");
  assert(unwrap(time::parse_iso8601("1969-12-31T23:59:59Z")).seconds == -1);
  assert(unwrap(time_format::normalize_iso8601_utc("2026-01-01T00:10:00.1200+01:00")) == "2025-12-31T23:10:00.1200Z");
  assert(unwrap(time_format::normalize_iso8601_utc("2024-02-29t23:59:59.000000000z")) == "2024-02-29T23:59:59.000000000Z");
  assert(unwrap(time_format::normalize_iso8601_utc("2024-02-29T23:59:59-03:30")) == "2024-03-01T03:29:59Z");
  assert(error_code(time_format::normalize_iso8601_utc("2024-01-01T12:00:00.1234567890Z")) == "E_ISO8601");
  assert(error_code(time_format::normalize_iso8601_utc("1900-02-29T00:00:00.1200Z")) == "E_DATE");
  assert(error_code(time::parse_iso8601("1900-02-29T00:00:00Z")) == "E_DATE");
  assert(error_code(time::parse_iso8601("2024-01-01T12:00:00.1234567890Z")) == "E_ISO8601");
  assert(error_code(time::parse_iso8601("2024-01-01T12:00:00")) == "E_ISO8601");
  assert(time::now_utc().seconds > 1700000000);
  let start: time::Tick = time::monotonic();
  assert(unwrap(time::elapsed(start, time::monotonic())) >= 0);
  assert(unwrap(time::elapsed(time::Tick(41), time::Tick(100))) == 59);
  assert(unwrap(path::normalize("/one//two/../three")) == "/one/three");
  assert(unwrap(path::join("one", "../файл.txt")) == "файл.txt");
  assert(unwrap(path::dirname("/one")) == "/" && unwrap(path::extension("one/.profile")) == "");
  assert(unwrap(glob::matches("**/?.txt", "one/two/🦊.txt")));
  assert(!unwrap(glob::matches("*.txt", "one/two.txt")));
  let a: big::Int = unwrap(big::parse("123456789012345678901234567890"));
  let b: big::Int = unwrap(big::parse("-9987"));
  let product: big::Int = unwrap(big::multiply(a,b));
  assert(unwrap(big::divide(product,b)).quotient == a);
  assert(unwrap(big::format(unwrap(big::divide(unwrap(big::parse("-123")),b)).remainder)) == "-123");
  let tenth: decimal::Decimal = unwrap(decimal::parse("0.10"));
  assert(unwrap(decimal::format(unwrap(decimal::add(tenth, unwrap(decimal::parse("0.2")))))) == "0.30");
  let eight: decimal::Decimal = unwrap(decimal::parse("8"));
  assert(unwrap(decimal::format(unwrap(decimal::divide(unwrap(decimal::parse("1")), eight, 2, decimal::Rounding::HalfEven())))) == "0.12");
  assert(unwrap(decimal::format(unwrap(decimal::divide(unwrap(decimal::parse("-1")), eight, 2, decimal::Rounding::HalfAway())))) == "-0.13");
  let nil: bytes = unwrap(bytes([0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0]));
  assert(unwrap(uuid::v4_from_bytes(nil)) == "00000000-0000-4000-8000-000000000000");
  let event: log::Event = unwrap(log::event(instant, log::Level::Info(), "done", [log::Field("task", "build")]));
  assert(contains(log::json(event), "2024-03-01T03:29:59.123456789Z"));
}

server test fn files_and_text() -> unit !{fs} {
  let entries: list<fs::Entry> = unwrap(fs::walk("tree", 1, 10));
  assert(len(entries) == 3 && entries[0].path == "tree/a" && entries[1].path == "tree/a/b.txt");
  assert(entries[0].kind == "directory" && entries[1].size == 5);
  assert(unwrap(fs::stat("tree/c.txt")).size == 1);
  assert(len(unwrap(fs::glob("tree/**/?.txt", 3, 50))) == 2);
  assert(error_code(fs::walk("tree", 1, 1)) == "E_DIRECTORY_LIMIT");
  let data: bytes = unwrap(file_read_bytes("test-zone"));
  let zone: zones::Zone = unwrap(zones::parse_tzif("Test/Zone", data));
  assert(unwrap(zones::offset_at(zone, time::Instant(0, 0))) == 3600);
  assert(!is_ok(zones::parse_tzif("Test/Zone", utf8_bytes("TZif"))));
  let winter: time::Instant = unwrap(time::parse_iso8601("2026-01-05T12:00:00Z"));
  let summer: time::Instant = unwrap(time::parse_iso8601("2040-07-05T12:00:00Z"));
  assert(unwrap(zones::iana_offset("America/New_York", winter)) == -18000);
  assert(unwrap(zones::format_iana("America/New_York", summer)) == "2040-07-05T08:00:00-04:00");
  assert(error_code(zones::iana_offset("Invalids/Nowhere", winter)) == "E_TIME_ZONE");
  let found: list<regex::Span> = unwrap(regex::search("(🦊)([0-9]+)", "a🦊42z"));
  assert(found == [regex::Span(1, 4), regex::Span(1, 2), regex::Span(2, 4)]);
  assert(unwrap(regex::fullmatch("[a-z]+", "ok")));
  assert(!unwrap(regex::fullmatch("[a-z]+", "ok!")));
  assert(error_code(regex::search("[", "x")) == "E_REGEX");
  assert(unwrap(unicode::normalize("é", "NFC")) == "é");
  assert(unwrap(unicode::compare("a", "ä", "sv-SE")) < 0);
}

struct Settings { port: i64; debug: bool; }

server test fn formats() -> unit !{fs} {
  let binary: bytes = unwrap(bytes([0, 1, 255]));
  let files: list<archive::File> = [archive::File("folder/data.bin", binary)];
  let tar: bytes = unwrap(archive::pack("tar", files, 32768));
  let zip: bytes = unwrap(archive::pack("zip", files, 32768));
  assert(unwrap(archive::unpack("tar", tar, 128)) == files);
  assert(unwrap(archive::unpack("zip", zip, 128)) == files);
  assert(unwrap(archive::gunzip(unwrap(archive::gzip(binary, 1024)), 128)) == binary);
  assert(unwrap(archive::gunzip(unwrap(archive::gzip(utf8_bytes(""), 1024)), 128)) == utf8_bytes(""));
  assert(unwrap(archive::unpack("tar", unwrap(file_read_bytes("external.tar")), 128)) == files);
  assert(unwrap(archive::unpack("zip", unwrap(file_read_bytes("external.zip")), 128)) == files);
  assert(unwrap(archive::gunzip(unwrap(file_read_bytes("external.gz")), 128)) == binary);
  assert(error_code(archive::unpack("zip", zip, 1)) == "E_ARCHIVE_LIMIT");
  let config: Settings = unwrap(toml::decode<Settings>("port = 8080\ndebug = true\n"));
  assert(config == Settings(8080, true));
  assert(error_code(toml::to_json("port = 1\nport = 2")) == "E_TOML");
  let events: list<xml::Event> = unwrap(xml::parse("<a b='c'>x&amp;é</a>", 8));
  assert(events == [xml::Event("start", "a", ""), xml::Event("attribute", "b", "c"),
                    xml::Event("text", "", "x&é"), xml::Event("end", "a", "")]);
}

server test fn system_utilities() -> unit !{io} {
  assert(len(unwrap(random::system_bytes(33))) == 33);
  assert(unwrap(random::below(1)) == 0);
  assert(slice(unwrap(uuid::v4()), 14, 1) == "4");
  assert(error_code(process::run("UNCONFIGURED", [], 100, 100)) == "CAPABILITY");
  let child: process::Output = unwrap(process::run("SMOKE_PYTHON", ["-I", "-c", "import sys; sys.stdout.buffer.write(sys.argv[1].encode('utf-8'))", "literal $PATH \"🦊\""], 5000, 400));
  assert(child.exit_code == 0 && unwrap(decode_utf8(child.stdout)) == "literal $PATH \"🦊\"");
  assert(error_code(process::run("SMOKE_PYTHON", ["-I", "-c", "print('more than one byte')"], 5000, 1)) == "E_PROCESS_OUTPUT");
  assert(error_code(process::run("SMOKE_PYTHON", ["-I", "-c", "import time; time.sleep(2)"], 40, 100)) == "E_PROCESS_TIMEOUT");
}
'''


class EverydaySdk(unittest.TestCase):
    def test_standard_modules(self):
        with tempfile.TemporaryDirectory(prefix="nex-everyday-") as temporary:
            root = Path(temporary)
            data = root / "files"
            (data / "tree/a").mkdir(parents=True)
            (data / "tree/a/b.txt").write_bytes(b"hello")
            (data / "tree/c.txt").write_bytes(b"x")
            # TZif v1, one type, no transitions, UTC+01:00.
            fields = [0, 0, 0, 0, 1, 4]
            zone = b"TZif" + bytes(16) + b"".join(i.to_bytes(4, "big") for i in fields)
            (data / "test-zone").write_bytes(zone + (3600).to_bytes(4, "big") + b"\0\0TST\0")
            binary = bytes([0, 1, 255])
            with tarfile.open(data / "external.tar", "w") as writer:
                info = tarfile.TarInfo("folder/data.bin")
                info.size = len(binary)
                writer.addfile(info, io.BytesIO(binary))
            with zipfile.ZipFile(data / "external.zip", "w", zipfile.ZIP_DEFLATED) as writer:
                writer.writestr("folder/data.bin", binary)
            (data / "external.gz").write_bytes(gzip.compress(binary))
            (root / "nex.json").write_text('{"entry":"main.nex","language":"0.30"}', encoding="utf-8")
            (root / "main.nex").write_text(SOURCE, encoding="utf-8")
            env = dict(os.environ, NEX_FILES_ROOT=str(data), NEX_PROCESS_TOOL_SMOKE_PYTHON=sys._base_executable)
            env.pop("NEX_PROCESS_TOOL_UNCONFIGURED", None)

            def invoke(*args):
                result = subprocess.run([str(COMPILER), *args, "--json"], cwd=root, env=env,
                                        capture_output=True, text=True, encoding="utf-8", timeout=200)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                return json.loads(result.stdout)

            result = invoke("test", "--symbol", "everyday::portable")
            self.assertTrue(result["tests"][0]["native"])
            result = invoke("test", "--target", "web", "--symbol", "everyday::portable")
            self.assertTrue(result["tests"][0]["web"])
            names = ["system_utilities"]
            if os.name == "posix":
                names.extend(["files_and_text", "formats"])
            for name in names:
                with self.subTest(name=name):
                    result = invoke("test", "--symbol", f"everyday::{name}")
                    self.assertTrue(result["tests"][0]["native"])


if __name__ == "__main__":
    unittest.main()
