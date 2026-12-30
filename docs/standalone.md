# Ship one executable

Use `nex help build` to check that your compiler supports `--standalone`.
Use [SDK 2.5.0, standalone build 1](https://github.com/sae-ru/NEX/releases/tag/v2.5.0%2Bstandalone.1)
or a later SDK that lists the flag. Both the original 2.5.0 archive and this
build report language 0.30. Only the newer build supports this option.

```sh
mkdir -p dist
nex build main.nex --target server --standalone -o dist/backend
```

For a command-line program use `nex build main.nex --standalone -o dist/tool`.
On Windows give the output a `.exe` name. Build separately for each OS and CPU.
Run the exported program directly. The destination needs no NEX compiler,
project graph, source tree or SDK runtime directory.

The flag selects the release profile. Use an empty destination directory.
`-o` names a file. Existing unrelated files and previous notice sidecars are
left untouched. Without `-o` the executable stays in the build cache.
Never deploy the entire `.nex/build` directory. It retains source snapshots,
IR and local diagnostics. Keep the JSON build receipt outside the distribution
if you need to match the executable SHA-256 to the graph revision later.

## What travels with the executable

- The native runtime, reachable SQLite and HTTP/TLS libraries link statically.
  The compiler checks the final image before exporting it. A Linux executable
  has no dynamic loader or dynamic section. macOS uses Apple system libraries.
  Windows uses Windows system DLLs including the Universal CRT.
- The standalone link strips debug information and omits SDK search paths.
  The image check rejects known build paths, including paths left by dependency
  builds. It does not rewrite string literals in application data.
- License text normally written beside the program is embedded between
  `BEGIN NEX THIRD PARTY NOTICES` and `END NEX THIRD PARTY NOTICES`.
  The JSON receipt reports `standalone: true`, `notices_embedded: true`
  and an empty `notices` path.
- Deployment inputs remain separate. Supply runtime settings, credentials,
  TLS certificate and private key, database location and web assets as needed.
  A writable database belongs on persistent storage. Browser assets have
  their own [web build](web.md). Optional external services, devices and
  operator-enabled media conversion still need their runtime environment.

Use an ordinary build or [application packaging](packaging.md) for foreign
libraries and dynamically loaded providers. The standalone compiler rejects
reachable foreign calls, process execution, PostgreSQL, generic SQL sessions
and cursors that can select PostgreSQL, ICU, libarchive and Expat operations.
Native SQLite calls and the server key-value store are supported.
Debug, profiling, library, Web and Wasm builds use their own modes.

## Preparing the SDK

This section applies to the **build machine**. A supported portable SDK can
ship the static inputs in its own tree. For a source build, supply target
archives beside the configured native libraries (`libsqlite3.a`, `libssl.a`,
`libcrypto.a`) or select matching headers and archives with
[`--toolchain`](incremental.md). Linux also needs static C/C++ runtime archives.
The Windows GNU/UCRT toolchain already selects static vendor libraries.
A missing archive or unsupported dependency fails the build.

Some Homebrew OpenSSL archives include absolute Cellar and configuration paths.
Use a clean OpenSSL source distribution and a private prefix. For example,
from a fresh OpenSSL 3 source directory on Apple Silicon run

```sh
prefix="$PWD/stage"
./Configure darwin64-arm64-cc --prefix=/usr --openssldir=/etc/ssl no-shared no-tests no-module no-engine no-dso
make -j4 build_libs
make install_dev DESTDIR="$prefix"
export NEX_STANDALONE_OPENSSL_ROOT="$prefix/usr"
```

From the NEX source tree configure the compiler with that prefix

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DNEX_STANDALONE_OPENSSL_ROOT="$NEX_STANDALONE_OPENSSL_ROOT"
cmake --build build --target nex -j 4
ctest --test-dir build -R '^native_standalone' --output-on-failure
```

The environment variable can override the source build's default prefix.
An explicit toolchain file takes precedence. Portable SDKs resolve the prefix
relative to their own installation. When packaging, include the original
static library paths and matching licenses in the SDK notice inventory.
The SDK bundler copies the portable OpenSSL headers and archives together.
Its host SQLite location must also provide the matching static archive.

Run `python3 -B tests/standalone.py /path/to/nex --server` to exercise
a relocated executable, cache separation, invalid combinations and an HTTPS
write followed by a SQLite read after restart. The test harness needs Python
and the OpenSSL command-line tool to generate temporary test credentials.
