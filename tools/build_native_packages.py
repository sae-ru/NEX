"""Build selected, trusted SDK recipes and exercise the complete local registry."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

EXAMPLES = Path(__file__).resolve().parents[1] / "examples/native-packages"


def one_page_pdf():
    text = "%PDF-1.4\n"
    offsets = []
    for body in ["/Type /Catalog /Pages 2 0 R", "/Type /Pages /Count 1 /Kids [3 0 R]",
                 "/Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Resources << >>"]:
        offsets.append(len(text))
        text += f"{len(offsets)} 0 obj\n<< {body} >>\nendobj\n"
    xref = len(text)
    text += "xref\n0 4\n0000000000 65535 f \n"
    text += "".join(f"{offset:010d} 00000 n \n" for offset in offsets)
    return text + f"trailer\n<< /Size 4 /Root 1 0 R >>\nstartxref\n{xref}\n%%EOF\n"


CHECKS = {
    "zlib": 'assert(zlib::crc32(0, utf8_bytes("123456789")) == 3421780262);',
    "zstd": 'assert(zstd::decompress(zstd::compress(utf8_bytes("zip"), 3)) == utf8_bytes("zip"));',
    "lz4": 'assert(lz4::decompress_block(lz4::compress_block(utf8_bytes("block")), 5) == utf8_bytes("block"));',
    "png": 'assert(png::decode_rgba(png::encode_rgba(utf8_bytes("RGBA"), 1, 1)) == utf8_bytes("RGBA"));',
    "webp": 'assert(webp::decode_rgba(webp::encode_rgba(utf8_bytes("RGBA"), 1, 1)) == utf8_bytes("RGBA"));',
    "jpeg": 'assert(jpeg::decode_rgb(jpeg::encode_rgb(utf8_bytes("aaa"), 1, 1, 100)) == utf8_bytes("aaa"));',
    "curl": 'assert(curl::url_escape(utf8_bytes("a/b c")) == "a%2Fb%20c");\n'
            '  assert(curl::url_unescape(utf8_bytes("a%2Fb%20c")) == utf8_bytes("a/b c"));',
    "crypto": 'assert(crypto::sha256_hex(utf8_bytes("abc")) == '
              '"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");',
    "pdf": 'assert(pdf::page_count(utf8_bytes(' + json.dumps(one_page_pdf()) + ')) == 1);',
    "podofo": 'assert(podofo::page_count(podofo::append_pages(utf8_bytes(' + json.dumps(one_page_pdf()) +
              '), podofo::blank_a4())) == 2);',
    "tensor": 'assert(tensor::rgb_to_nchw(unwrap(bytes([255,0,0,0,255,0])), 2, 1) == '
              'unwrap(bytes([0,0,128,63,0,0,0,0,0,0,0,0,0,0,128,63,0,0,0,0,0,0,0,0])));',
}


def invoke(args, cwd, env=None):
    result = subprocess.run(args, cwd=cwd, env=env, capture_output=True, encoding="utf8",
                            errors="replace", timeout=600)
    if result.returncode:
        raise ValueError(f"{args[1]}: {(result.stderr or result.stdout).strip()[:1200]}")
    return result.stdout


def exercise(nex, registry, names, app):
    def cli(*args):
        return json.loads(invoke([nex, *args, "--json"], app))

    (app / "nex.json").write_text(json.dumps({"schema": "nex.project/1", "entry": "main.nex",
                                              "language": "0.30"}), encoding="utf8")
    main = app / "main.nex"
    main.write_text("module demo;\n", encoding="utf8")
    imports, checks, ids = [], [], []
    for name in names:
        package = "nex_" + name
        release = registry / package / "1.0.0.json"
        if not release.is_file() or release.is_symlink():
            raise ValueError("missing selected registry release for " + name)
        card = cli("find", package, "--registry", registry, "--limit", "1")["results"][0]
        metadata = card["package"]
        if (metadata["id"] != package + "@1.0.0" or metadata["kind"] != "native"
                or Path(metadata["install_argv"][-1]) != registry):
            raise ValueError("unexpected discovery result for " + name)
        installed = cli(*metadata["install_argv"][1:])["packages"][package]
        if installed["sha256"] != metadata["sha256"]:
            raise ValueError("installed digest differs from search result")
        if card["example"]:
            main.write_text(card["example"]["source"], encoding="utf8")
            grant = cli(*metadata["host_argv"][1:])["host"]["file"]
            if grant != card["example"]["argv"][-1]:
                raise ValueError("discovery returned a different host grant for " + package)
            cli("test", "--interpreter-only", "--foreign", grant)
        imports.append(f'import "{package}/bindings.nex" as {name};')
        ids.append(package)
        checks.append(CHECKS[name])
    if "pdf" in names and "podofo" in names:
        # Read the merged file with an independent implementation on macOS.
        checks.append("assert(pdf::page_count(podofo::append_pages(podofo::blank_a4(), "
                      "podofo::blank_a4())) == 2);")
    if "png" in names:
        for request, expected in (("создать PNG", "encode_rgba"), ("прочитать PNG", "decode_rgba")):
            match = cli("find", request, "--registry", registry, "--limit", "1")["results"][0]
            if match["declarations"][0]["symbol"] != "nex_png::bindings::" + expected:
                raise ValueError("unexpected operation for " + request)
    main.write_text("module demo;\n" + "\n".join(imports) +
                    "\nserver fn main() -> unit !{ffi, io} {\n  " + "\n  ".join(checks) +
                    '\n  print("PASS");\n}\nserver test fn packages() -> unit !{ffi, io} { main(); }\n', encoding="utf8")
    pins = cli("dep", "verify")["packages"]
    host = cli("dep", "host", ",".join(ids))["host"]["file"]
    cli("foreign", host)
    cli("test", "--interpreter-only", "--foreign", host)
    executable = app / ("checks.exe" if os.name == "nt" else "checks")
    receipt = cli("build", "--profile", "release", "-o", executable)
    digest = hashlib.sha256(executable.read_bytes()).hexdigest()
    if receipt["binary_sha256"] != digest or invoke([executable, "--nex-foreign", host], app).strip() != "PASS":
        raise ValueError("release executable differs from receipt or failed checks")
    return {"packages": pins, "binary_sha256": digest, "build_key": receipt["build_key"], "ok": True}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nex", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True, help="Local registry to populate")
    parser.add_argument("--prefix", type=Path, help="Optional native dependency prefix with include/ and lib/")
    parser.add_argument("--bundle-dir", type=Path, action="append", default=[], help="Additional trusted runtime library directory")
    parser.add_argument("--bundle-deps", action="store_true", help="Collect private libraries under --prefix")
    parser.add_argument("--only", nargs="+", choices=sorted(CHECKS),
                        help="Build selected adapters, including optional podofo when explicitly listed")
    parser.add_argument("--verify-only", action="store_true", help="Use the supplied prebuilt registry")
    options = parser.parse_args()
    if options.bundle_dir and not options.bundle_deps:
        parser.error("--bundle-dir requires --bundle-deps")
    if options.bundle_deps and (not options.prefix or options.verify_only):
        parser.error("use --bundle-deps only when building with --prefix")
    nex = options.nex.resolve(strict=True)
    registry = options.directory.resolve()
    # PoDoFo is opt-in. Keep the standard kit usable on machines without its headers.
    default = set(CHECKS) - {"podofo"}
    if sys.platform != "darwin":
        default.discard("pdf")
    names = sorted(set(options.only or default))
    env = os.environ.copy()
    if options.prefix:
        prefix = options.prefix.resolve(strict=True)
        for key, part in (("CPLUS_INCLUDE_PATH", "include"), ("LIBRARY_PATH", "lib")):
            env[key] = str(prefix / part) + (os.pathsep + env[key] if key in env else "")
    try:
        with tempfile.TemporaryDirectory(prefix="nex-native-kit-") as temp:
            root = Path(temp).resolve()
            if not options.verify_only:
                for name in names:
                    config = EXAMPLES / name / "bind.json"
                    if options.bundle_deps:
                        spec = json.loads(config.read_bytes())
                        spec["include_dirs"] = [str(config.parent)]
                        spec["notice"] = str(config.parent / "NOTICE")
                        spec["bundle_dirs"] = [str(prefix / ("bin" if os.name == "nt" else "lib")),
                                               *(str(p.resolve(strict=True)) for p in options.bundle_dir)]
                        config = root / (name + ".json")
                        config.write_text(json.dumps(spec), encoding="utf8")
                    invoke([nex, "bindgen", config, "--directory", registry], root, env)
            print(json.dumps(exercise(nex, registry, names, root), sort_keys=True))
        return 0
    except (OSError, ValueError, KeyError, IndexError, subprocess.TimeoutExpired) as error:
        parser.exit(1, f"Native packages: {error}\n")


if __name__ == "__main__":
    sys.exit(main())
