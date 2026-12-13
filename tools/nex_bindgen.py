"""Generate checked NEX server bindings and an immutable host-native registry release."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from nex_dep import (MAX_MANIFEST, NAME, document, host_platform, identity,
                     native_sample, read_regular, require)
from nex_registry import export_release
from nex_link import bundle_libraries

RUNTIME = Path(__file__).resolve().parents[1] / "runtime"
INTEGERS = {"signed char", "unsigned char", "short", "unsigned short", "int", "unsigned int",
            "long", "unsigned long", "long long", "unsigned long long"}
SCALARS = {**dict.fromkeys(INTEGERS, "i64"), "bool": "bool", "float": "f64", "double": "f64"}
CARRIER = {"i64": "int64_t", "f64": "double", "bool": "uint32_t"}
OPTIONS = {"schema", "name", "version", "language", "header", "include_dirs", "libraries",
           "sources", "archives", "notice", "functions", "keywords", "library_dirs", "frameworks", "bundle_dirs"}
SYMBOL = re.compile(r"[a-zA-Z_]\w*(?:::[a-zA-Z_]\w*)*", re.ASCII)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def canonical(data):
    return json.dumps(data, ensure_ascii=False, separators=(",", ":"), sort_keys=True).encode("utf8")


def run(args, cwd, stdin=None):
    result = subprocess.run(args, cwd=cwd, input=stdin, capture_output=True, encoding="utf8",
                            errors="replace", timeout=120)
    if result.returncode:
        raise ValueError((result.stderr or result.stdout).strip()[:1800])
    return result.stdout


def options(config):
    require(config.get("schema") == "nex.bindgen/1" and not (set(config) - OPTIONS),
            "expected nex.bindgen/1 and known options")
    identity(config.get("name"), config.get("version"))
    require(config.get("language") in ("c", "c++"), "language must be c or c++")
    require(isinstance(config.get("notice"), str) and config["notice"], "a notice file is required")
    header = config.get("header")
    require(isinstance(header, str) and re.fullmatch(r"[A-Za-z0-9_./+-]+", header),
            "expected header path, without include delimiters")
    for field in ("include_dirs", "libraries", "sources", "archives", "keywords", "library_dirs", "frameworks", "bundle_dirs"):
        items = config.get(field, [])
        require(isinstance(items, list) and len(items) <= 64 and
                all(isinstance(s, str) and 0 < len(s) <= 512 for s in items), f"invalid {field}")
    require(all(re.fullmatch(r"[A-Za-z0-9_][A-Za-z0-9_.+-]*", lib) for lib in config.get("libraries", [])),
            "libraries must be linker names")
    require(all(NAME.fullmatch(f) for f in config.get("frameworks", []))
            and (sys.platform == "darwin" or not config.get("frameworks")), "expected Apple framework names")
    functions = config.get("functions")
    require(isinstance(functions, dict) and 1 <= len(functions) <= 128, "select 1..128 named functions")
    for name, item in functions.items():
        require(NAME.fullmatch(name) and isinstance(item, dict) and not set(item) - {"symbol", "bytes", "description", "example", "returns"},
                f"invalid function entry {name}")
        symbol = item.get("symbol", name)
        require(isinstance(symbol, str) and SYMBOL.fullmatch(symbol)
                and (config["language"] == "c++" or "::" not in symbol), f"invalid native symbol for {name}")
        desc = item.get("description", "")
        require(isinstance(desc, str) and len(desc) <= 360 and all(c.isprintable() for c in desc),
                f"expected one line of documentation for {name}")
        pairs = item.get("bytes", [])
        require(isinstance(pairs, list) and all(type(i) is int and i >= 0 for i in pairs)
                and len(set(pairs)) == len(pairs), f"invalid bytes parameter indices for {name}")
    return sorted((key, value.get("symbol", key), value) for key, value in functions.items())


def unwrap(node):
    while node["kind"] in ("ElaboratedType", "TypedefType", "ParenType", "UsingType",
                          "SubstTemplateTypeParmType", "AttributedType", "QualType"):
        children = node.get("inner", [])
        require(children, "unresolved alias in function signature")
        node = children[-1]
    return node


def scalar(node):
    node = unwrap(node)
    spelling = node["type"]["qualType"]
    require(node["kind"] == "BuiltinType" and spelling in SCALARS,
            f"unsupported native type {spelling!r}, use an explicit scalar adapter")
    return spelling


def cpp_value(node, result=False):
    spelling = node["type"]["qualType"]
    if not result and spelling.startswith("const ") and spelling.endswith(" &"):
        spelling = spelling[6:-2]
    spelling = spelling.replace("std::__1::", "std::").replace("std::uint8_t", "uint8_t")
    spelling = spelling.replace("unsigned char", "uint8_t")
    if spelling == "std::string" or (not result and spelling == "std::string_view"):
        return "str", spelling
    if spelling == "std::vector<uint8_t>" or (not result and spelling == "std::span<const uint8_t>"):
        return "bytes", spelling
    fixed = re.fullmatch(r"std::array<uint8_t,\s*(\d+)>", spelling)
    if fixed:
        require(1 <= int(fixed[1]) <= 16384, "fixed byte arrays require 1..16384 elements")
        return "bytes", f"std::array<uint8_t, {fixed[1]}>"
    return None


def prototype(alias, byte_pairs, owned):
    # Clang resolves overloads and typedefs. Only the filtered decltype probes are dumped,
    # even for large third-party headers. No declaration is inferred from header text.
    pointer = unwrap(alias["inner"][0]["inner"][-1])
    require(pointer["kind"] == "PointerType", "expected a free function")
    fn = unwrap(pointer["inner"][0])
    require(fn["kind"] == "FunctionProtoType" and not fn.get("variadic") and fn.get("cc") == "cdecl",
            "expected a non-variadic free function with the default C calling convention")
    result, *params = fn["inner"]
    args = []
    index = 0
    while index < len(params):
        if index in byte_pairs:
            ptr = unwrap(params[index])
            require(index + 1 < len(params) and ptr["kind"] == "PointerType",
                    "bytes requires a pointer followed by an integer length")
            target = ptr["inner"][0]
            require(target["kind"] == "QualType" and target.get("qualifiers") == "const"
                    and scalar(target) == "unsigned char", "bytes requires const unsigned char*")
            length = scalar(params[index + 1])
            require(length in INTEGERS, "bytes requires an integer length")
            args.append(("bytes", length))
            index += 2
        else:
            value = cpp_value(params[index])
            if value:
                args.append(value)
            else:
                param = scalar(params[index])
                args.append((SCALARS[param], param))
            index += 1
    require(len(byte_pairs) == sum(k == "bytes" and t in INTEGERS for k, t in args), "unused or overlapping bytes index")
    if owned is not None:
        require(owned in ("str", "bytes"), "only str or bytes can be explicit owned results")
        # The generated static_assert checks the exact by-value C++ type, including aliases.
        return args, owned
    value = cpp_value(result, result=True)
    return args, value[1] if value else scalar(result)


def signatures(cxx, cwd, flags, header, functions):
    probes = [f"using nex_probe_{i} = decltype(&::{symbol});"
              for i, (_, symbol, _) in enumerate(functions)]
    output = run([cxx, *flags, "-x", "c++", "-fsyntax-only", "-Xclang", "-ast-dump=json",
                  "-Xclang", "-ast-dump-filter=nex_probe_", "-"], cwd, header + "\n".join(probes))
    decoder = json.JSONDecoder()
    aliases = {}
    while output.strip():
        output = output.lstrip()
        node, offset = decoder.raw_decode(output)
        output = output[offset:]
        if node.get("kind") == "TypeAliasDecl":
            aliases[node["name"]] = node
    for index, (name, symbol, item) in enumerate(functions):
        key = f"nex_probe_{index}"
        require(key in aliases, f"Clang did not resolve {symbol}")
        try:
            args, result = prototype(aliases[key], item.get("bytes", []), item.get("returns"))
        except (ValueError, KeyError, IndexError) as error:
            raise ValueError(f"{symbol}: {error}") from error
        yield name, symbol, args, result, item.get("description", "")


def nex_type(native):
    if native.startswith("std::"):
        return "str" if native == "std::string" else "bytes"
    return SCALARS.get(native, native)


def declarations(package, specs, pin):
    lines = [f"module {package}::bindings;"]
    for name, _, args, result, description in specs:
        if description:
            lines.append("/// " + description)
        params = ", ".join(f"arg{i}: {kind}" for i, (kind, _) in enumerate(args))
        lines.append(f'pub server extern fn {name}({params}) -> {nex_type(result)} !{{ffi}} =')
        lines.append(f'  foreign("{package}", "{name}", "{pin}");')
    return "\n".join(lines) + "\n"


def callback(name, symbol, args, result):
    lines = [f"static nex_ffi_status wrap_{name}(const nex_ffi_api_v1* api, nex_ffi_call call,",
             "    const nex_ffi_ref* argv, uint64_t argc, nex_ffi_ref* out, void*) noexcept {",
             f"  if (argc != {len(args)}) return NEX_FFI_ARGUMENT;",
             "  if (auto status = api->poll(call)) return status;"]
    lines.append("  try {")
    values = []
    for i, (kind, native) in enumerate(args):
        if kind == "str":
            lines += [f"  uint64_t size{i}, copied{i};",
                      f"  if (auto status = api->byte_size(call, argv[{i}], &size{i})) return status;",
                      f"  if (size{i} > 1048576) return NEX_FFI_LIMIT;",
                      f"  std::string arg{i}(size{i}, char(0));",
                      f"  if (auto status = api->copy_bytes(call, argv[{i}], 0, reinterpret_cast<uint8_t*>(arg{i}.data()), size{i}, &copied{i})) return status;",
                      f"  if (copied{i} != size{i}) return NEX_FFI_INTERNAL;"]
            values.append(f"{native}(arg{i})" if native == "std::string_view" else f"arg{i}")
        elif kind == "bytes":
            length = native if native in INTEGERS else "size_t"
            lines += [f"  uint64_t size{i};",
                      f"  if (auto status = api->byte_size(call, argv[{i}], &size{i})) return status;",
                      f"  if (!std::in_range<{length}>(size{i})) return NEX_FFI_RANGE;",
                      f"  const uint8_t* arg{i} = nullptr;",
                      f"  if (auto status = api->borrow_bytes(call, argv[{i}], 0, size{i}, &arg{i})) return status;",
                      f"  static const uint8_t empty{i} = 0;"]
            start = f"(size{i} ? arg{i} : &empty{i})"
            if native.startswith("std::array"):
                lines += [f"  {native} array{i};",
                          f"  if (size{i} != array{i}.size()) return NEX_FFI_RANGE;",
                          f"  std::copy_n(arg{i}, size{i}, array{i}.begin());"]
                values.append(f"array{i}")
            elif native.startswith("std::span"):
                values.append(f"{native}({start}, size{i})")
            elif native.startswith("std::vector"):
                lines.append(f"  if (size{i} > 1048576) return NEX_FFI_LIMIT;")
                values.append(f"{native}({start}, {start} + size{i})")
            else:
                values += [start, f"static_cast<{native}>(size{i})"]
        else:
            lines.append(f"  {CARRIER[kind]} arg{i};")
            lines.append(f"  if (auto status = api->get_{kind}(call, argv[{i}], &arg{i})) return status;")
            if kind == "i64":
                lines.append(f"  if (!std::in_range<{native}>(arg{i})) return NEX_FFI_RANGE;")
            if native == "float":
                lines.append(f"  if (std::abs(arg{i}) > std::numeric_limits<float>::max()) return NEX_FFI_RANGE;")
            values.append(f"static_cast<{native}>(arg{i})")
    kind = nex_type(result)
    expression = f"(::{symbol})({', '.join(values)})"
    if kind in ("bytes", "str"):
        owned = result if result.startswith("std::") else ("std::vector<uint8_t>" if kind == "bytes" else "std::string")
        lines.append(f"  static_assert(std::is_same_v<decltype({expression}), {owned}>);")
    lines.append(f"    const auto value = {expression};")
    if kind == "i64":
        lines.append("    if (!std::in_range<int64_t>(value)) return NEX_FFI_RANGE;")
    if kind in ("bytes", "str"):
        make = "make_bytes" if kind == "bytes" else "make_string"
        lines.append(f"    return api->{make}(call, reinterpret_cast<const uint8_t*>(value.data()), value.size(), out);")
    else:
        lines.append(f"    return api->make_{kind}(call, static_cast<{CARRIER[kind]}>(value), out);")
    lines += ["  } catch (const std::invalid_argument&) { return NEX_FFI_ARGUMENT; }",
              "    catch (const std::length_error&) { return NEX_FFI_LIMIT; }",
              "    catch (...) { return NEX_FFI_INTERNAL; }", "}"]
    return "\n".join(lines)


def adapter(header, specs, hashes):
    code = ['#include "nex_ffi_module.h"', "#include <cmath>", "#include <limits>", "#include <utility>",
            "#include <algorithm>", "#include <array>", "#include <span>", "#include <string_view>",
            "#include <type_traits>", "#include <stdexcept>", "#include <string>", "#include <vector>", header]
    code.extend(callback(*spec[:4]) for spec in specs)
    code += ['extern "C" NEX_FFI_MODULE_EXPORT const nex_ffi_module_v1* nex_ffi_module_entry(',
             "    uint32_t abi, uint32_t size) {", "  static const nex_ffi_export_v1 exports[] = {"]
    for name, digest in hashes.items():
        code.append(f'    {{sizeof(nex_ffi_export_v1), 0, "{name}", "{digest}", wrap_{name}, nullptr}},')
    code += ["  };", "  static const nex_ffi_module_v1 module = {NEX_FFI_MODULE_ABI_V1,",
             f"    sizeof(nex_ffi_module_v1), {len(specs)}, sizeof(nex_ffi_export_v1), exports}};",
             "  return abi == NEX_FFI_MODULE_ABI_V1 && size >= sizeof(nex_ffi_api_v1) ? &module : nullptr;", "}"]
    return "\n".join(code) + "\n"


def build(args, temp):
    config = document(read_regular(args.config, MAX_MANIFEST))
    functions = options(config)
    root = args.config.resolve().parent
    name, version = config["name"], config["version"]
    notice = read_regular(root / config["notice"], 1048576)
    require(notice.strip(), "empty notice")
    platform = host_platform()
    cxx = os.environ.get("NEX_CLANGXX", "clang++")
    includes = ["-I" + str(root / item) for item in [".", *config.get("include_dirs", [])]]
    flags = ["-std=c++20", *includes]
    header = '#include <' + config["header"] + '>\n'
    if config["language"] == "c":
        header = 'extern "C" {\n' + header + '}\n'
    specs = list(signatures(cxx, temp, flags, header, functions))
    (temp / "nex.json").write_bytes(canonical({"schema": "nex.project/1", "entry": "bindings.nex", "language": "0.30"}))
    (temp / "bindings.nex").write_bytes(declarations(name, specs, "0" * 64).encode())
    hashes = {}
    for function, *_ in specs:
        signature = json.loads(run([args.nex, "ffi", "--symbol", function, "--json"], temp))
        hashes[function] = sha(canonical(signature))
    examples = {fn: info["example"] for fn, _, info in functions if "example" in info}
    if examples:
        project = {"schema": "nex.project/1", "language": "0.30", "entry": "demo.nex",
                   "libraries": {name: "vendor/" + name}}
        vendor = temp / "vendor" / name
        vendor.mkdir(parents=True)
        (vendor / "bindings.nex").write_bytes((temp / "bindings.nex").read_bytes())
        (temp / "nex.json").write_bytes(canonical(project))
        for fn, sample in examples.items():
            (temp / "demo.nex").write_bytes(native_sample(name, fn, sample).encode())
            run([args.nex, "check"], temp)
    source = adapter(header, specs, hashes)
    (temp / "adapter.cpp").write_bytes(source.encode())
    if args.output:
        with args.output.open("xb") as output:
            output.write(source.encode())
    package = temp / "package"
    bundle = package / "bundle"
    bundle.mkdir(parents=True)
    entry = "module.dll" if os.name == "nt" else "module"
    common = [] if os.name == "nt" else ["-fPIC", "-fvisibility=hidden"]
    objects = []
    for i, path in enumerate(config.get("sources", [])):
        file = (root / path).resolve(strict=True)
        require(file.suffix in (".c", ".cc", ".cpp", ".cxx"), f"unsupported source {file.name}")
        obj = temp / f"part{i}.o"
        compiler = [os.environ.get("NEX_BINDGEN_CC", "clang"), "-x", "c", "-std=c11", *includes] if file.suffix == ".c" else [cxx, *flags]
        run([*compiler, "-O2", *common, "-c", file, "-o", obj], temp)
        objects.append(obj)
    for path in config.get("archives", []):
        archive = (root / path).resolve(strict=True)
        require(archive.suffix in (".a", ".lib"), "expected static archives")
        objects.append(archive)
    private = [root / p for p in config.get("bundle_dirs", [])]
    link = ["-Wl,-z,defs"] if sys.platform.startswith("linux") else []
    if private and sys.platform.startswith("linux"):
        link.append("-Wl,-rpath,$ORIGIN")
    if os.name == "nt":
        link.append("-static")
    if private and sys.platform == "darwin":
        link.append("-Wl,-headerpad_max_install_names")
    if sys.platform == "darwin":
        # A random staging path in LC_ID_DYLIB would change every release digest.
        link.append(f"-Wl,-install_name,@rpath/nex-{name}.dylib")
    run([cxx, "-I" + str(RUNTIME), *flags, "-O2", *common, "-shared", *link, "adapter.cpp", *objects,
         *["-L" + str(root / p) for p in config.get("library_dirs", [])],
         *["-l" + lib for lib in config.get("libraries", [])],
         *[arg for f in config.get("frameworks", []) for arg in ("-framework", f)],
         "-o", bundle / entry], temp)
    dependencies = bundle_libraries(bundle, entry, private) if private else []
    (bundle / "NOTICE").write_bytes(notice)
    manifest = {"schema": "nex.foreign-bundle/1", "platform": platform, "entry": entry,
                "files": [{"path": p, "sha256": sha((bundle / p).read_bytes())} for p in (entry, "NOTICE", *dependencies)],
                "exports": hashes, "notices": ["NOTICE"]}
    blob = canonical(manifest) + b"\n"
    (bundle / "manifest.json").write_bytes(blob)
    native = {"schema": "nex.native-package/1", "platform": platform, "manifest_sha256": sha(blob)}
    meta = {"schema": "nex.package/1", "name": name, "version": version, "native": native,
            "keywords": config.get("keywords", []), "examples": examples}
    (package / "nex-package.json").write_bytes(canonical(meta))
    (package / "bindings.nex").write_bytes(declarations(name, specs, sha(blob)).encode())
    target = export_release(package, args.directory, name, version)
    return {"schema": "nex.bindgen-result/1", "ok": True, "package": f"{name}@{version}",
            "release": str(target), "platform": platform, "exports": hashes, "manifest_sha256": sha(blob),
            "bundled_libraries": dependencies,
            "sha256": document(target.read_bytes())["sha256"], "import": f"{name}/bindings.nex"}


def main():
    parser = argparse.ArgumentParser(prog="nex bindgen")
    parser.add_argument("config", type=Path)
    parser.add_argument("--directory", type=Path, required=True)
    parser.add_argument("--nex", required=True)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        with tempfile.TemporaryDirectory(prefix="nex-bindgen-") as scratch:
            report = build(args, Path(scratch).resolve())
        print(json.dumps(report, sort_keys=True) if args.json else report["release"])
        return 0
    except (OSError, ValueError, RecursionError, subprocess.TimeoutExpired) as error:
        if args.json:
            print(json.dumps({"ok": False, "code": "E_BINDGEN", "message": str(error)}))
        else:
            print(f"E_BINDGEN: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
