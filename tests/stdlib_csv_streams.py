"""Observable contracts for the installed streaming CSV and byte writer."""
import json
import os
import subprocess
import unittest

import support as h


ROUNDTRIP = """module records;
import "std/csv.nex" as csv;
server fn main() -> unit !{fs,state,io} {
  let reader: csv::Reader = unwrap(csv::open("input"));
  let alias: csv::Reader = reader;
  let output: file = unwrap(file_open_write("output"));
  var count: i64 = 0;
  var row: result<list<str>> = csv::next_row(alias);
  while is_ok(row) && len(unwrap(row)) > 0 {
    count = count + unwrap(csv::write_row(output, unwrap(row)));
    row = csv::next_row(reader);
  }
  if is_ok(row) {
    assert(len(unwrap(csv::next_row(alias))) == 0);
    assert(csv::close(reader));
    print(count);
  } else { print(error_code(row)); }
  assert(error_code(csv::next_row(alias)) == "E_CSV_CLOSED");
  assert(file_close(output));
}
"""


class Streams(h.ToolchainCase):
    def setUp(self):
        super().setUp()
        (self.root / "nex.json").write_text(json.dumps({
            "schema": "nex.project/1", "language": "0.30", "entry": "main.nex"}))
        self.env = {"NEX_FILES_ROOT": str(self.root), "NEX_FILES_WRITE": "1"}

    def test_streaming_rows(self):
        self.file.write_text(ROUNDTRIP)
        executable = self.root / ("rows.exe" if os.name == "nt" else "rows")
        self.cli("build", "-o", executable, timeout=180)
        # Only the native large fixtures use many parser steps. Small fixtures
        # also execute the reference implementation with the same byte oracle.
        quoted = '"α,β","before\r\nafter","say ""hi"""'.encode()
        small = [
            (b"", b"", None),
            (b"\r\n\r\n,\rA, ", b"\n\n,\nA, \n", None),
            (quoted + b"\r\nX,\x00,", quoted + b"\nX,\x00,\n", None),
            (b'"x\ry","t\nu"\r', b'"x\ry","t\nu"\n', None),
            (b'ok\nx"z,z\n', b"ok\n", "E_CSV"),
            (b'"x"x,z', b"", "E_CSV"),
            (b'"unterminated', b"", "E_CSV"),
            (b'one\nf,\xff', b"one\n", "E_UTF8"),
        ]
        size = 65536
        euro = "€".encode()
        split_quote = b'"' + b'q' * (size - 2) + b'""end"'
        # One first row ends with CR in the final byte of a block; other
        # fixtures independently split a scalar, an escaped quote and a field.
        large_field = b"x" * (1024 * 1024 + 29)
        large = [
            (b"a" * (size - 1) + b"\r\nb", b"a" * (size - 1) + b"\nb\n", None),
            (b"a" * (size - 1) + euro, b"a" * (size - 1) + euro + b"\n", None),
            (split_quote + b",z", split_quote + b",z\n", None),
            (large_field + b",x\nlast,", large_field + b",x\nlast,\n", None),
            (b"x" * (size - 1) + b"\xe2\x82", b"", "E_UTF8"),
        ]
        for reference, cases in ((True, small), (False, small + large)):
            for index, (data, output, error) in enumerate(cases):
                with self.subTest(reference=reference, case=index):
                    (self.root / "input").write_bytes(data)
                    (self.root / "output").unlink(missing_ok=True)
                    if reference:
                        stdout = self.cli("eval", env=self.env)["stdout"]
                    else:
                        stdout = subprocess.run([executable], cwd=self.root, env={**os.environ, **self.env},
                                                capture_output=True, check=True, text=True, timeout=90).stdout
                    self.assertEqual(stdout, (error or str(len(output))) + "\n")
                    self.assertEqual((self.root / "output").read_bytes(), output)

    def test_short_writes(self):
        self.file.write_text('module writes;\nimport "std/file_io.nex" as stream;\nfn main()->unit {}\n')
        checked = self.cli("test", "--symbol", "std::file_io::short_writes", timeout=160)
        self.assertEqual(checked["tests"], [{"name": "std::file_io::short_writes", "native": True,
                                             "ok": True, "web": False}])


if __name__ == "__main__":
    unittest.main(verbosity=2)
