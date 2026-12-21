"""Offline, clean-project acceptance for bindgen, package discovery and OpenAPI."""
import argparse
import hashlib
import json
import os
import platform
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EXAMPLES = ROOT / "examples/native-packages"


def expect(ok, message):
    if not ok:
        raise AssertionError(message)


def write(path, data):
    path.write_text(json.dumps(data), encoding="utf8")


def project(path):
    path.mkdir()
    write(path / "nex.json", {"schema": "nex.project/1", "language": "0.30", "entry": "demo.nex"})
    (path / "demo.nex").write_text("module demo;\n", encoding="utf8")


def acceptance(nex, root):
    registry = root / "local registry"
    app = root / "app"
    project(app)

    def cli(*args, success=True, cwd=app):
        result = subprocess.run([nex, *args, "--json"], capture_output=True, cwd=cwd,
                                timeout=600 if platform.machine().lower() in ("aarch64", "arm64") else 150,
                                encoding="utf8", errors="replace")
        expect(success == (result.returncode == 0), (args, result.stdout[:650], result.stderr[:500]))
        report = json.loads(result.stdout)
        expect(report.get("ok", True) == success, report)
        return report

    def card(query, *flags):
        return cli("find", query, "--limit", "1", *flags)["results"][0]

    for query, name in (("скачать из S3", "nex_s3"), ("valkey put", "nex_valkey"),
                        ("publish queue", "nex_jetstream"), ("npm", "nex_json_tool")):
        result = card(query)
        expect(result.get("package", {}).get("id", "").startswith(name + "@"), (query, result))
        if name == "nex_jetstream":
            expect(result["title"] == "nex_jetstream::queue::publish", result)
    # A provider-specific search selects the native kit shipped since SDK 2.3.
    provider = card("jetstream publish")
    expect(provider["scope"] == "native provider" and provider["imports"] == ["./bindings.nex"]
           and provider["declarations"][0]["symbol"] == "jetstream_bindings::publish_headers_raw", provider)
    cli("find", "crc32", "--registry", "", success=False)
    cli("openapi", EXAMPLES / "catalog.json", "--directory", registry, success=False)
    expect(not (app / "vendor").exists() and not (app / ".nex").exists(), "find wrote into project")

    # A real private dependency must still work after its original path disappears.
    libs = root / "private"
    libs.mkdir()
    shared = "probe.dll" if os.name == "nt" else ("libprobe.dylib" if sys.platform == "darwin" else "libprobe.so")
    (root / "probe.c").write_text("#ifdef _WIN32\n__declspec(dllexport)\n#endif\n"
                                  "int offset(int n) { return n + 2; }\n", encoding="utf8")
    extra = []
    archives = []
    if os.name == "nt":
        extra = ["-Wl,--out-implib," + str(libs / "libprobe.dll.a")]
        archives = ["private/libprobe.dll.a"]
    elif sys.platform == "darwin":
        extra = ["-Wl,-install_name,@rpath/" + shared]
    else:
        extra = ["-Wl,-soname," + shared]
    subprocess.run([os.environ.get("NEX_BINDGEN_CC", "clang"), "-shared", *extra, root / "probe.c",
                    "-o", libs / shared], check=True, timeout=60)

    # Compile the C translation unit separately and include the C header in the C++ adapter.
    (root / "NOTICE").write_text("NEX test fixture, MIT\n", encoding="utf8")
    (root / "sample.h").write_text(
        "typedef unsigned char Octet;\n"
        "unsigned int sum_bytes(const Octet *data, unsigned short size);\n"
        "int small(unsigned char number);\n"
        "const char *opaque(void);\n", encoding="utf8")
    (root / "sample.c").write_text(
        '#include "sample.h"\n'
        "unsigned int sum_bytes(const Octet *data, unsigned short size) {\n"
        "  unsigned int sum = 0; for (int i = 0; i < size; ++i) sum += data[i]; return sum;\n}\n"
        "int offset(int);\n"
        "int small(unsigned char number) {return offset(number) - 2;}\n", encoding="utf8")
    config = {"schema": "nex.bindgen/1", "language": "c", "name": "octets", "version": "1.0.0",
              "bundle_dirs": ["private"], "library_dirs": ["private"], "archives": archives,
              "libraries": [] if archives else ["probe"],
              "header": "sample.h", "sources": ["sample.c"], "notice": "NOTICE", "keywords": ["octets"],
              "functions": {"sum_bytes": {"bytes": [0], "example": ["AB", 131]}, "small": {}}}
    write(root / "c.json", config)
    release = cli("bindgen", root / "c.json", "--directory", registry, "--output", root / "adapter.cpp")
    expect(shared in release["bundled_libraries"], release)
    (libs / shared).rename(root / ("moved-" + shared))
    expect("borrow_bytes" in (root / "adapter.cpp").read_text(), "expected borrowed input")
    expect(set(release["exports"]) == {"small", "sum_bytes"}, release)
    fixture = root / "geometry"
    shutil.copytree(EXAMPLES / "geometry", fixture)
    with (fixture / "geometry.hpp").open("a", encoding="utf8") as code:
        code.write("""
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>
inline std::string join(std::string_view a, const std::string& b) { return std::string(a) + b; }
inline std::array<uint8_t, 2> pair_bytes(std::span<const uint8_t> a, const std::vector<uint8_t>& b) {
    if (a.empty()) return {};
    return {a[0], b.at(0)};
}
inline int first(std::array<uint8_t, 2> data) { return data[0]; }
""")
    enhanced = json.loads((fixture / "bind.json").read_bytes())
    enhanced["functions"].update(join={}, pair_bytes={}, first={})
    write(fixture / "bind.json", enhanced)
    cli("bindgen", fixture / "bind.json", "--directory", registry)
    for invalid in ({"opaque": {}}, {"sum_bytes": {}}, {"sum_bytes": {"bytes": [1]}},
                    {"missing": {}}, {"small": {"example": ["wrong", 7]}}):
        write(root / "bad.json", dict(config, functions=invalid, name="bad"))
        expect(cli("bindgen", root / "bad.json", "--directory", registry, success=False)["code"] == "E_BINDGEN",
               invalid)
    expect(not (registry / "bad").exists(), "failed bindings were published")
    found = card("sum_bytes", "--registry", registry)
    package = found["package"]
    expect(package["sha256"] == release["sha256"] and package["kind"] == "native", found)
    expect("bytes" in found["declarations"][0]["signature"] and found["imports"] == ["octets/bindings.nex"], found)
    cli("dep", "add", package["id"], "--registry", registry, "--sha256", "0" * 64, success=False)
    expect(not (app / "vendor").exists(), "mismatched digest installed package")
    cli(*package["install_argv"][1:])
    expect(not list((app / ".nex").glob("foreign-*.json")), "install granted native authority")
    expect(card("sum_bytes")["package"]["installed"], "unimported installed package was not indexed")
    sample = found["example"]
    (app / "demo.nex").write_text(sample["source"], encoding="utf8")
    cli("test", "--interpreter-only", success=False)
    grant = cli(*package["host_argv"][1:])["host"]
    expect(grant["file"] == sample["argv"][-1], grant)
    cli(*sample["argv"][1:], "--interpreter-only")
    cli("dep", "add", "geometry@1.0.0", "--registry", registry)
    cli("dep", "host", "octets,missing", success=False)
    host = cli("dep", "host", "geometry,octets")["host"]
    expect(host == cli("dep", "host", "octets,geometry")["host"], "grant order changed")
    expect(set(host["libraries"]) == {"octets", "geometry"}, host)
    cli("foreign", host["file"])
    demo = app / "demo.nex"
    demo.write_text('''module demo;
import "octets/bindings.nex" as data;
import "geometry/bindings.nex" as geo;
server fn main() -> unit !{ffi,io} {
  assert(geo::distance(0.0, 0.0, 3.0, 4.0) == 5.0);
  assert(data::small(255) == 255);
  assert(geo::join("NЕ", "X") == "NЕX");
  let pair: bytes = geo::pair_bytes(utf8_bytes("A"), utf8_bytes("B"));
  assert(pair == utf8_bytes("AB") && geo::first(pair) == 65);
  assert(data::sum_bytes(utf8_bytes("")) == 0);
  print(data::sum_bytes(utf8_bytes("AB")));
}
server test fn both() -> unit !{ffi,io} { main(); }
''', encoding="utf8")
    cli("test", "--interpreter-only", "--foreign", grant["file"], success=False)
    cli("test", "--interpreter-only", "--foreign", host["file"])
    cli("dep", "verify")
    copy = root / "restored"
    copy.mkdir()
    for filename in ("demo.nex", "nex.json"):
        shutil.copyfile(app / filename, copy / filename)
    cli("dep", "restore", "--registry", registry, cwd=copy)
    cli("dep", "verify", cwd=copy)
    expect(cli("dep", "host", "geometry,octets", cwd=copy)["host"] == host, "restore changed grants")
    binary = copy / ("sample.exe" if os.name == "nt" else "sample")
    receipt = cli("build", "--profile", "release", "-o", binary, cwd=copy)
    expect(receipt["binary_sha256"] == hashlib.sha256(binary.read_bytes()).hexdigest(), receipt)
    result = subprocess.run([binary, "--nex-foreign", host["file"]], capture_output=True, cwd=copy, timeout=30)
    expect(result.returncode == 0 and result.stdout.strip() == b"131", (result.stdout, result.stderr))
    demo.write_text('''module demo;
import "octets/bindings.nex" as data;
server test fn outside() -> unit !{ffi} { assert(data::small(256) == 0); }
''', encoding="utf8")
    failure = cli("test", "--interpreter-only", "--foreign", host["file"], success=False)
    expect("FFI" in json.dumps(failure), "out-of-range input did not produce an FFI error")
    file = next((app / "vendor").glob("octets-*/bundle/NOTICE"))
    file.write_bytes(b"changed")
    for command in [("verify",), ("host", "octets"), ("restore", "--registry", registry)]:
        failure = cli("dep", *command, success=False)
        expect("invalid native member" in failure["error"]["message"], failure)
    payload = json.loads(Path(release["release"]).read_bytes())
    payload["manifest"]["native"]["platform"] = "linux-x86_64" if release["platform"] != "linux-x86_64" else "macos-arm64"
    write(Path(release["release"]), payload)
    other = root / "other"
    project(other)
    failure = cli("dep", "add", "octets@1.0.0", "--registry", registry, success=False, cwd=other)
    expect("platform" in failure["error"]["message"] and not (other / "vendor").exists(), failure)

    source_registry = root / "clients"
    args = ["--directory", source_registry, "--name", "catalog", "--version", "1.0.0"]
    api = cli("openapi", EXAMPLES / "catalog.json", *args, cwd=other)
    expect(api["operations"] == ["create_book", "get_book"], api)
    cli("dep", "add", "catalog@1.0.0", "--registry", source_registry, cwd=other)
    cli("dep", "host", "catalog", success=False, cwd=other)
    shutil.copyfile(EXAMPLES / "catalog_check.nex", other / "demo.nex")
    cli("test", "--interpreter-only", cwd=other)
    spec = json.loads((EXAMPLES / "catalog.json").read_bytes())
    spec["components"]["schemas"]["Book"] = {"type": "integer"}
    write(root / "bad-api.json", spec)
    failed = cli("openapi", root / "bad-api.json", *args, success=False, cwd=other)
    expect("JSON integer bodies" in failed["message"], failed)
    print(json.dumps({"ok": True, "platform": release["platform"], "binary_sha256": receipt["binary_sha256"]}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("nex", type=Path)
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="nex-native-package-") as work:
        acceptance(options.nex.resolve(strict=True), Path(work).resolve())
