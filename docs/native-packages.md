# NEX SDK 2.1 • Libraries and generated clients

[По-русски](native-packages.ru.md) · [Dependency pins](stdlib-application.md) · [Native ABI](ffi-design.md)

SDK 2.1 development builds use language 0.30. A package maintainer builds a native adapter once per host target. Applications import ordinary NEX declarations. A consumer with a matching prebuilt package can skip Clang and the library's development headers. The host supplies system libraries. Package authors can include private runtime libraries in the release.

## Use an existing library

From a project containing `nex.json`, run `nex find "download S3 range" --limit 1`. For an additional registry, pass `--registry DIR` or `--registry https://HOST/registry`. The default search stays offline. HTTPS discovery sends no task text. It downloads the index and verifies matching releases and their dependencies against its digests. Search inspects the project, exact installed pins, local registry releases, and the SDK catalog. It uses the selected compiler's `nex doc` for signatures. It can find installed packages before the first import. It runs no package code and writes no files into the project.

Try the project's [source registry](../registry/index.json) with `nex find "opencv" --registry https://raw.githubusercontent.com/sae-ru/NEX/main/registry --limit 1`. A match identifies a wrapper and its requirements. The packages in Git contain source. Build native releases separately for each platform. An operator can regenerate the static index with `python3 tools/nex_registry.py --index --output registry`. Publish releases together with the index. Keep the digest from the returned `install_argv` when installing from a mutable URL.

For example, given a registry containing the zlib adapter, run the following in a fresh project. Set `REGISTRY` to the directory containing `nex_zlib/`. Replace `demo.nex` only in a scratch project.

```sh
nex find "crc32" --registry "$REGISTRY" --limit 1 --json
nex dep add nex_zlib@1.0.0 --registry "$REGISTRY"
nex dep verify --json
```

```nex
module demo;
import "nex_zlib/bindings.nex" as z;

server test fn checksum() -> unit !{ffi} {
  assert(z::crc32(0, utf8_bytes("123456789")) == 3421780262);
}
```

Review the package origin, digest, dependencies, notice and exports before granting native execution. Loading a module gives it the process's native privileges. The digest checks the bytes and cannot establish who published them. For an approved package, run the following.

```sh
HOST=$(nex dep host nex_zlib)
nex foreign "$HOST" --json
nex test demo.nex --foreign "$HOST"
```

The operator can select several packages with `nex dep host nex_zlib,nex_png`. The command verifies installed pins offline and grants the exports of only those modules. It prints a content-addressed file under `.nex/`. In JSON mode the path is `host.file`. A standalone executable accepts `--nex-foreign "$HOST"`. The CLI and generated HTTP servers accept `--foreign "$HOST"`.

For agents, `results[0].package` includes `id`, `kind`, `sha256` and, for a new install, `install_argv`. Native results include `platform` and `host_argv`. After granting a single package, use the example's `source` and `argv`. If using a combined host, substitute its path. Build-time checks type-check the example. The catalog search itself never runs it.

Keep `nex.json`, `nex.lock.json` when present, and your application sources in version control. Store the exact vendor files or keep immutable releases for `nex dep restore --registry DIR`. Regenerate local grants on deployment. Restoring code cannot confer execution permission. A complete `vendor/` supports offline restore and verification.

## Build a native release

A package author needs Clang with C++20 support and the relevant headers and link libraries. Only use trusted local build inputs. Run from a checkout with `build/nex` on PATH, or from the SDK's `share/nex` directory with its `bin` on PATH.

```sh
nex bindgen examples/native-packages/zlib/bind.json --directory ./catalog --output ./zlib-adapter.cpp --json
nex bindgen examples/native-packages/geometry/bind.json --directory ./catalog --json
nex find "geometry::bindings::distance" --registry ./catalog --limit 1
```

The optional `--output` writes a new file for adapter review. The consumable release is `catalog/NAME/VERSION.json`. It contains the NEX module, binary, export signatures, inventory, and notice. The same envelope can be served over HTTPS with `nex dep add`. A different payload cannot overwrite an existing version. Use separate registry roots for platform builds. The current lock selects one target and digest. It does not switch OS or architecture automatically.

See [the C configuration](../examples/native-packages/zlib/bind.json) and [namespaced C++ example](../examples/native-packages/geometry/bind.json). Paths are relative to the configuration file. `sources` accepts C11 and C++20 translation units. `archives` accepts explicit static libraries, `libraries` accepts linker names, and `include_dirs` and `library_dirs` supply search roots. Apple builds also accept `frameworks`. Set `NEX_CLANGXX` and `NEX_BINDGEN_CC` to select compiler executables.

For each selected function, Clang resolves its declaration and aliases. The generator asks `nex ffi` for the canonical signature and pins the final manifest in the generated source. The following mappings are supported.

| Native contract | NEX |
| --- | --- |
| Signed or unsigned standard integer of at most 64 bits | `i64` with checked range conversions |
| `float`, `double` and `bool` | `f64` and `bool` |
| Borrowed `const unsigned char*` and adjacent integer length | `bytes`. Set `"bytes":[1]` if the pointer is the second native argument, numbering from zero. The callee must finish using the buffer before returning. |
| C++ input `std::string` or `std::string_view` | `str` |
| C++ input `std::span<const uint8_t>` or `std::vector<uint8_t>` | `bytes` |
| C++ input or owned result `std::array<uint8_t, N>` | `bytes` with exact size, 1 to 16,384 elements |
| Owned result `std::vector<uint8_t>` or `std::string` | `bytes` or `str` |

These C++ inputs accept values and const references. Borrowed views expire at return. The generator infers supported result types. Explicit `"returns":"bytes"` and `"returns":"str"` remain available for checked adapter functions.

C headers must also parse in C++ mode under C linkage. Use a small adapter for opaque resources, callbacks, overloaded functions, complex types, mutating pointers or ownership transfers. Native exceptions cannot cross the ABI. Arbitrary native calls cannot be preempted by the generator. The runtime checks the host grants, manifest, member hashes and export signatures on the existing FFI path.

## Build the optional local package set

```sh
python3 tools/build_native_packages.py --nex /path/to/nex --directory ./catalog --only zlib tensor
python3 tools/build_native_packages.py --nex /path/to/nex --directory ./catalog --verify-only --only zlib tensor
```

Omit `--only` for the standard platform set. PoDoFo is optional and needs an explicit `--only podofo`. Pass `--prefix /path/to/dependencies` for a non-default `include` and `lib` directory. To prepare a local SDK with prebuilt packages, use a fresh SDK staging directory and select its `share/nex/registry` as the output. Use `--verify-only` only with packages you trust. The script installs them in a fresh application, runs examples and interpreter checks, builds a release executable, verifies its SHA-256 against the build receipt and executes it. A failed staging directory should never be published.

To include private dynamic dependencies, set `bundle_dirs` in the binding configuration or pass `--bundle-deps --prefix DIR` to the script. Each extra `--bundle-dir DIR` adds a trusted directory. Use an isolated distribution prefix. The packaging tool follows linked imports, requires a unique match for each private library and records hashes. macOS uses `otool`, `install_name_tool` and ad hoc signing. Linux uses `readelf` and may need `patchelf` for nested dependencies. Windows uses `llvm-readobj`. System libraries and runtime plugins loaded by name need separate deployment planning. Check redistribution terms and include appropriate notices before publishing. See [platform checks](sdk-2.1-checks.md).

| Package | Operations | Native dependency |
| --- | --- | --- |
| `nex_zlib` | CRC32 and Adler32 | zlib |
| `nex_zstd` | Compress and decompress one frame with declared size | Zstandard |
| `nex_lz4` | Block compression and exact-length decompression | LZ4 |
| `nex_png` | Encode and decode RGBA8 | libpng with simplified API |
| `nex_webp` | Lossless RGBA8 encoding and RGBA8 decoding | libwebp |
| `nex_jpeg` | Encode and decode RGB8 | libjpeg-turbo |
| `nex_crypto` | SHA-256 hex digest | OpenSSL libcrypto |
| `nex_curl` | Percent-encode and decode URL components | libcurl |
| `nex_tensor` | Convert packed RGB8 to normalized little-endian NCHW f32 planes | C++20 |
| `nex_pdf` | Count pages of unlocked PDF documents | Apple Core Graphics, macOS only |
| `nex_podofo` | Create a blank A4 PDF, count pages or append all pages of a second document | [PoDoFo 1.1.0](../examples/native-packages/podofo/bind.json), opt-in |

Build the optional PDF adapter with `python3 tools/build_native_packages.py --nex /path/to/nex --directory ./catalog --only podofo --prefix "$PODOFO"`. The prefix needs headers and a library resolvable at runtime. For a private build, append `--bundle-deps` and specify any additional library roots with `--bundle-dir`. On macOS with both packages present, use `--only pdf podofo --verify-only` to open the merged document with Core Graphics. The adapter works in memory, caps merged documents at 512 pages and output at 1 MiB, and supplies no password. Page concatenation does not preserve document signatures or merge all document metadata.

See [optional integrations](../tools/optional_packages/README.md) for OpenCV, PDFium, libsodium, FFmpeg, database and messaging clients, Qt and document readers. The [linear algebra example](../examples/native-packages/linalg/verify.py) uses C++ with Eigen and OpenBLAS.

These are focused adapters. Image decoders return packed pixels. The examples target small inputs and the default 1 MiB FFI copy budget. Large streams, portable multi-target locks and arbitrary npm or PyPI imports remain outside this first iteration. The registry transports at most 32 MiB per package. Offline discovery bounds its in-memory scan to 256 packages and 128 MiB.

## Call an optional PyPI or npm tool

For small CLI transformations, `nex dep add nex_json_tool@0.1.0 --registry DIR` installs a common NEX package. `call_json<I, O>` serializes one typed input to a JSON argument and decodes the sole JSON response. The operator selects a **dedicated single-operation executable** using `NEX_PROCESS_TOOL_ID`. Grant only the reviewed adapter. Do not grant a general interpreter. Use non-secret inputs because the JSON appears in the process argument list. The process receives an empty environment and closed stdin. The CLI enforces a 4,096-byte input cap, a timeout and an output limit. HTTP handlers cannot use this grant.

The [Python-Markdown and PostCSS checks](../examples/package-tools/checks.nex) use existing, separately managed runtimes and dependencies. These optional tests create private POSIX launchers, exercise both providers, and remove the launchers at exit. Supply an interpreter with Markdown 3.10.2 available in isolated mode, Node and a directory containing PostCSS 8.5.30. No package installer is invoked.

```sh
python3 examples/package-tools/verify.py --nex /path/to/nex \
  --python /path/to/python3 --node /path/to/node --node-modules /path/to/node_modules
```

## Generate an HTTP client

```sh
nex openapi examples/native-packages/catalog.json --name catalog --version 1.0.0 --directory ./catalog
nex find get_book --registry ./catalog --limit 1
```

Install `catalog@1.0.0` and import `"catalog/client.nex"`. The [test client](../examples/native-packages/catalog_check.nex) injects an HTTP transport and checks URL escaping, typed GET, and JSON POST. Applications supply their own `std/http_client` provider, authority, base URL without a trailing slash and timeout.

The initial OpenAPI 3.0/3.1 JSON profile supports named GET, POST, PUT, PATCH and DELETE operations with required string/integer path and query parameters, optional presence of a required JSON request body, and one declared 2xx JSON response. It supports fixed required record fields, arrays, local schema references, strings, booleans and floating-point numbers. NEX `i64` on the wire uses decimal strings. Ordinary JSON integer bodies are rejected to avoid changing their representation. Auth schemes, remote references, optional properties, unions and full JSON Schema validation require other adapters. The generator reads a local file and checks the generated module before export.
