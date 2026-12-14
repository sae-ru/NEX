# SDK 2.1.0 verification

**14 December 2026 · Language 0.30**
[Package commands](native-packages.md) · [По-русски](native-packages.ru.md) · [Codex measurement](../experiments/quality/codex-native-packages/README.md)

## Release archives

Use [the release files](https://github.com/sae-ru/NEX/releases/tag/v2.1.0) and check the archive against `SHA256SUMS`. [Qualification](https://github.com/sae-ru/NEX/releases/download/v2.1.0/qualification.json) records the compiler and archive identities for the four standard targets. [Compatibility](https://github.com/sae-ru/NEX/releases/download/v2.1.0/compatibility.json) compares the standard archives with SDK 1.4.0. [Older glibc](https://github.com/sae-ru/NEX/releases/download/v2.1.0/qualification-legacy-linux.json) records the native installation checks on Astra and Debian. The hardware and package experiments below have their own scope.

## Preliminary checks on five systems

All five built the compiler and ran the same three checks on a development snapshot. The SDK build favoured compilation time (`-O0` and `NDEBUG` for the test compiler where supported). The application under test used the release profile. These checks exercise functionality. The [2.0 performance measurements](nex-2.0.md) have a different scope.

1. [Binding and package tests](../tests/native_packages.py) generated C and C++ bindings, exercised string, byte span, vector and fixed array arguments, moved a private library out of its original location, restored exact dependencies and checked a native executable against its build receipt. The OpenAPI client used an injected transport.
2. [Discovery tests](../tests/api_find.py) checked 25 examples and executed 22. Three PostgreSQL examples only ran through the compiler because the test databases were absent.
3. [Native package checks](../tools/build_native_packages.py) installed `nex_zlib` and `nex_tensor` in a new application, built a release executable, verified its digest and ran it.

| Test platform | Binding, search and two-package checks | Executable SHA-256 from the package checks |
| --- | --- | --- |
| Fedora 45 x86-64 | Passed | `6c004b37bee74e44a22f958c53a2f2e0bb82bff21aa6754728ac8db39c39616c` |
| Astra Linux x86-64 | Passed, zlib headers provided in the test workspace | `b1e4ac3b6e149c64f62967c62be5b1e0195524210371d29aed7f5f0768f90e88` |
| Debian 12 ARM64 on CIX | Passed | `0c2e55fdfd7d22afc54256adec2de75e86a6ff87bab30b20c3a1eaf89aafb24c` |
| Linux ARM64 on RK3588 | Passed inside the board's existing LLVM 22 container | `da4331c2096c1d1d8219811d8352d2bdf8d3bf8773cbe5b47783467f49e22591` |
| Windows 11 x64 | Passed in a language 0.30 project | `a20dc34cfe8a47b33ba586bd8e4352fe55a33371d0e344712d4b909a2c9bb679` |

The transferred source archive had SHA-256 `c581e3325d428f98f8e4aead37ec3fab4f8882b6504bb7be5ed8bce45026a78b`. Two unrelated FFI example inputs needed for configuration came from existing checkouts. The Windows copy of a scoped-host example was older and was outside the targets run. The archive predates the final read-only discovery fix, compiler selection adjustments and optional adapters. The five systems have not repeated the complete final tree or full SDK release suite.

## Additional macOS ARM64 coverage

The development build passed 17 core groups and 10 targeted groups covering discovery, bindings, a local HTTPS registry, CLI, project versions, model sessions, standard application APIs and HTTP clients. The seven checked-in source releases and their index reproduced from package directories. After the first push, a clean project discovered `opencv_gray_png` over HTTPS in the GitHub registry, installed `nex_adapters` together with `nex_json_tool` and verified both pins offline.

| Area | Actual coverage | Limits |
| --- | --- | --- |
| In-process libraries | Ten package checks with private dependencies where needed. JPEG, PNG, WebP, zlib, Zstandard, LZ4, SHA-256 via OpenSSL, libcurl URL conversion, tensor preparation and Core Graphics PDF page count | The repository ships binding sources. A distributor builds binaries for its target. |
| PDF composition | The optional [PoDoFo 1.1.0 package](../examples/native-packages/podofo/bind.json) created and joined PDFs in memory. Core Graphics independently opened the merged output and counted two pages from a fresh installation. | macOS ARM64, 1 MiB output limit |
| CPU model sessions | The installed SDK ran the existing ONNX Runtime and LibTorch fixtures twice each in the interpreter and twice in native code. The trace recorded a cold call and a reused session in each process. | Existing local CPU model bundles, no inference performance claims |
| Linear algebra | [Eigen norm and OpenBLAS dot product](../examples/native-packages/linalg/checks.nex) in the interpreter and native code | Separate optional package |
| [CLI adapters](../tools/optional_packages/README.md) | OpenCV grayscale PNG, FFmpeg via PyAV, PDFium, libsodium, XLSX, DOCX, DuckDB, MySQL 8.4 in Docker, unary gRPC/Protobuf, MQTT, Kafka and Qt 6 | Requires a separate Python process. MQTT used a loopback test responder. Kafka used librdkafka's mock broker. Qt rendered a label offscreen. |
| Other ecosystems | [Python-Markdown and PostCSS](../examples/package-tools/verify.py) ran as dedicated CLI tools | Python, Node and their modules are installed separately. |
| Existing integrations | [libarchive](../lib/archive.nex), [HTTP providers](../lib/http_client.nex), [NATS JetStream](../packages/nex_jetstream), [model sessions](models.md) | No new broker deployment or full accelerator performance run in this package check. |

The PoDoFo test used a local source build with system libxml2. The initial XML library pulled in a separate ICU data library and exceeded the 32 MiB package budget. Using the OS library reduced the decoded files to 16,253,226 bytes. No change to the limit was required. The combined Core Graphics and PoDoFo release executable matched the build receipt SHA-256 `1fd40afe4a86a731423fd5c8df5aa4e5bb189c5a67106c94c912e683a2be9ce0`.

General-purpose Qt UI bindings, automatic imports of arbitrary Python or npm modules, and broad native bindings for all adapter operations are still open. The registry contains source packages. The native packages and the Python environment used here are local test builds.

## Reproduce the common checks

Configure with the [build guide](../README.md) and install Clang plus the platform library inspection tools listed in the [package guide](native-packages.md). Use a fresh output directory and a local zlib development package. The additional HTTPS test requires OpenSSL and loopback access.

```sh
cmake --build build -j 4
ctest --test-dir build --output-on-failure -R '^(api_find|native_packages|package_registry_https)$'
python3 -B tools/build_native_packages.py --nex build/nex --directory build/package-check --only zlib tensor
```
