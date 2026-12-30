# Start with NEX

Download **SDK 2.5.0** for macOS ARM64, Windows x64, Linux x86-64 or Linux ARM64. New projects select language **0.30**.
The SDK uses 0.30 for ordinary projects and keeps older versions for graph inspection and migration.
Readable source, runtime contracts and explicit history-preserving migrations
are available through the ordinary CLI.

[Русский](getting-started.ru.md) · [Overview](overview.en.md)

Choose a published tag that lists both the SDK archive for your OS and processor
and a `SHA256SUMS` file under Assets. The release notes specify the host
requirements. [Latest GitHub release](https://github.com/sae-ru/NEX/releases/latest)

After installation run `nex doctor --json`. Expect `version` to be `2.5.0` and `language` to be `0.30`. In a new project try `nex find "opencv" --limit 1`. The [package guide](native-packages.md) lists the external requirements for each operation.

For [single-file builds](standalone.md), use tag `v2.5.0+standalone.1`. The original `v2.5.0` reports the same version. In the new build, `nex help build` lists `--standalone`.

## Install a Linux or Windows SDK from a release

Open an empty directory where you want to keep the SDK. Copy the release tag
and the **exact archive filename** from its Assets list when prompted. Keep the
extracted directory together. These commands set PATH for this terminal session.

**Linux (Bash).** Use `uname -m` to identify the architecture and
`getconf GNU_LIBC_VERSION` to check the installed glibc. SDK 2.5.0 offers these
Linux archives. For each one, use the matching entry in `SHA256SUMS`.

| Host | Archive |
| --- | --- |
| x86-64 with glibc 2.38 or later | [Standard x86-64](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-sdk-2.5.0-linux-x86_64.tar.gz) |
| ARM64 with glibc 2.38 or later | [Standard ARM64](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-sdk-2.5.0-linux-arm64.tar.gz) |
| Astra Linux x86-64, tested with glibc 2.28 | [Astra x86-64](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-sdk-2.5.0-linux-x86_64-glibc2.28.tar.gz) |
| Debian 12 ARM64, tested with glibc 2.36 | [Debian ARM64](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-sdk-2.5.0-linux-arm64-glibc2.36.tar.gz) |

The Astra archive includes the C/C++ development files for linking. The Debian
and standard Linux archives use the host GCC development headers and startup
objects. For `--standalone`, install the static C library for your target as well.
See the release notes and `share/nex/sdk-bundle.json` for the libraries
required by each archive. SDK helpers require Python 3.10 or later. [Astra and Debian installation results](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/qualification-legacy-linux.json)

```bash
read -r -p 'Release tag: ' tag
read -r -p 'Archive filename: ' archive
url_tag=$(printf '%s' "$tag" | sed 's/+/%2B/g')
url="https://github.com/sae-ru/NEX/releases/download/$url_tag"
curl -fL "$url/$archive" -o "$archive" &&
  curl -fL "$url/SHA256SUMS" -o SHA256SUMS &&
  awk -v name="$archive" '$2 == name {print; ++found} END {if (found != 1) exit 1}' SHA256SUMS > "$archive.sha256" &&
  sha256sum --check --strict "$archive.sha256" &&
  tar -xzf "$archive" &&
  sdk_bin="$(pwd -P)/${archive%.tar.gz}/bin" &&
  test -x "$sdk_bin/nex" &&
  export PATH="$sdk_bin:$PATH" &&
  nex doctor --json
```

**Windows x64 (PowerShell).** Select `nex-sdk-<version>-windows-x86_64.tar.gz`
and use the checksum for it from `SHA256SUMS`. Windows `tar.exe` extracts this archive.

Run these commands in native PowerShell. Install native Python 3.10+ for SDK
scripts. Browser projects also need Node.js 22.18+ and npm. Install native LLDB
and lldb-dap for live debugging.

```powershell
$tag = Read-Host 'Release tag'
$archive = Read-Host 'Archive filename'
$url = "https://github.com/sae-ru/NEX/releases/download/$([Uri]::EscapeDataString($tag))"
Invoke-WebRequest -UseBasicParsing -ErrorAction Stop -Uri "$url/$archive" -OutFile $archive
Invoke-WebRequest -UseBasicParsing -ErrorAction Stop -Uri "$url/SHA256SUMS" -OutFile SHA256SUMS
$entries = @(Get-Content -LiteralPath SHA256SUMS -ErrorAction Stop | Where-Object {
    $fields = $_.Trim() -split '\s+', 2
    $fields.Count -eq 2 -and $fields[1] -ceq $archive
})
if ($entries.Count -ne 1) { throw 'Expected exactly one checksum for the archive' }
$sum = ($entries[0].Trim() -split '\s+', 2)[0]
if ($sum -notmatch '^[0-9a-fA-F]{64}$' -or
    (Get-FileHash -Algorithm SHA256 -LiteralPath $archive -ErrorAction Stop).Hash -ine $sum) {
    throw 'Archive checksum or filename mismatch'
}
tar.exe -xzf $archive
if ($LASTEXITCODE -ne 0) { throw 'Archive extraction failed' }
$bin = (Resolve-Path -LiteralPath (Join-Path ($archive -replace '\.tar\.gz$', '') 'bin') -ErrorAction Stop).Path
if (!(Test-Path -LiteralPath (Join-Path $bin 'nex.exe') -PathType Leaf)) { throw 'Missing bin/nex.exe' }
$env:Path = "$bin;$env:Path"
nex.exe doctor --json
```

Then switch to your usual projects directory in the same terminal and
[create an application](#create-an-application). If the release has no SDK for
your host, use the [source build](#build-the-current-version).

## Install the macOS ARM64 SDK

The bundled compiler in SDK 2.5.0 uses
`xcrun --sdk macosx --show-sdk-path` for native macOS targets when `SDKROOT`
is unset. This also covers direct invocations from an editor or a generated
launcher. Explicit compiler and toolchain choices keep their own settings.

For the full SDK acceptance suite, run `export SDKROOT="$(xcrun --sdk macosx --show-sdk-path)"` in the same shell before starting `sdk_acceptance.py`. The C11 example calls Clang directly and needs the Apple headers. [Full instructions](sdk.md#relocatable-macos-development-bundle-027-under-validation)

[SDK 2.5.0](https://github.com/sae-ru/NEX/releases/tag/v2.5.0%2Bstandalone.1) requires macOS 27.2+ on ARM64, Apple command-line
tools with a macOS SDK and Python 3.10+. Web builds also require Node.js 22.18+
and npm. This portable development archive includes its selected compiler and
library dependencies. Keep its entire directory together.

In an empty directory, enter the release tag (for example, `v2.5.0+standalone.1`).
The archive stays in this directory. The extracted SDK goes under `~/.local/nex`.
Each tag gets its own directory, including separate builds with the same SDK version.

```sh
printf 'Release tag (e.g. v2.5.0+standalone.1): '
IFS= read -r tag
printf 'Archive filename (e.g. nex-sdk-2.5.0-macos-arm64.tar.gz): '
IFS= read -r archive
url_tag=$(printf '%s' "$tag" | sed 's/+/%2B/g')
url="https://github.com/sae-ru/NEX/releases/download/$url_tag"
sdk_dir="$HOME/.local/nex/$tag"
curl -fL "$url/$archive" -o "$archive" &&
  curl -fL "$url/SHA256SUMS" -o SHA256SUMS &&
  awk -v name="$archive" '$2 == name {print; ++found} END {if (found != 1) exit 1}' SHA256SUMS > "$archive.sha256" &&
  shasum -a 256 -c "$archive.sha256" &&
  mkdir -p "$sdk_dir" &&
  tar -xzf "$archive" -C "$sdk_dir" &&
  sdkroot_path="$(xcrun --sdk macosx --show-sdk-path)" &&
  export SDKROOT="$sdkroot_path" &&
  export PATH="$sdk_dir/${archive%.tar.gz}/bin:$PATH" &&
  nex doctor --json &&
  nex describe --kind index --json
```

The [release receipts](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/qualification.json) identify the
exact source, archive and moved/restored acceptance. Signatures are ad-hoc;
Developer ID signing and notarization remain separate work.

## Build the current version

Install C++20, CMake 3.25+, LLVM **and MLIR 22.1.x or 23.1.x**, SQLite 3.37+, OpenSSL **3 or4**,
Z3 development files and Python 3.10+. Web/TypeScript needs Node.js 22.18+ and npm.
Native execution needs the target platform's compiler/SDK; live debugging needs
compatible LLDB tools. Keep the repository's `web/package-lock.json`.

On Unix, the complete source suite also requires matching LLVM `ld.lld` and `llvm-ar`
for the [ELF library selection tests](native-runtime-search.md). If ELF LLD has a
separate prefix, add `-DNEX_ELF_TEST_LD=/absolute/path/to/ld.lld` to the CMake
configure command below. This option is independent of `NEX_WASM_LD`.

```sh
git clone --branch main https://github.com/sae-ru/NEX.git
cd NEX
git rev-parse HEAD
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
npm --prefix web ci --cache "$PWD/build/npm-cache" --ignore-scripts --no-audit --no-fund
NEX_TSC="$PWD/web/node_modules/typescript/bin/tsc" \
NEX_NPM_CACHE="$PWD/build/npm-cache" \
ctest --test-dir build --output-on-failure
cmake --install build --prefix /absolute/path/to/nex-sdk
export PATH="/absolute/path/to/nex-sdk/bin:$PATH"
nex doctor --json
nex describe --kind index --json
```

On Windows, a plain CMake installation built with LLVM-MinGW can depend on DLLs
in that toolchain's `clang64/bin`. Run the installed `nex.exe` in the build shell,
or add the exact toolchain bin directory used by CMake to your new PowerShell
session. The portable release archive includes its runtime DLLs alongside
`nex.exe`. [Portable Windows installation](#install-a-linux-or-windows-sdk-from-a-release)

```powershell
$llvmBin = (Resolve-Path -LiteralPath (Read-Host 'LLVM-MinGW bin directory used by the build') -ErrorAction Stop).Path
$env:Path = "$llvmBin;$env:Path"
$prefix = (Resolve-Path -LiteralPath (Read-Host 'CMake install prefix') -ErrorAction Stop).Path
& (Join-Path $prefix 'bin/nex.exe') doctor --json
```

The full source test suite includes TypeScript checks, even when your own
application has no browser client. `npm ci` installs the exact lock-file versions;
`NEX_TSC` and `NEX_NPM_CACHE` select that compiler and populated cache for tests.
Run the shell commands above from the repository root. For PowerShell, set these
variables before CTest:

```powershell
$env:NEX_TSC = (Resolve-Path web/node_modules/typescript/bin/tsc).Path
$env:NEX_NPM_CACHE = (Resolve-Path build/npm-cache).Path
ctest --test-dir build --output-on-failure
```

Set `LLVM_DIR`, `MLIR_DIR`, `OPENSSL_ROOT_DIR` and `NEX_Z3_ROOT` when CMake cannot
find the selected dependencies. Optional DNS/HTTP groups need the explicit
`NEX_CARES_PREFIX` / `NEX_HTTP_PREFIX`. Source package tests also need the actual
operator-selected `NEX_PACKAGE_NOTICES_FILE` where automatic ownership discovery
is unavailable. Test counts depend on configuration. See [SDK](sdk.md),
[Linux](linux.md) and [Windows](windows-handoff-current.md) for platform recipes.
Use a matching OpenSSL 3 or 4 installation; both ranges are accepted, with OpenSSL 4 qualified on Fedora 45.
SDK delivery is recorded per archive; see the [SDK guide](sdk.md) and
[current platform evidence](../README.md#development-status).

## Older SDK archives

Select a matching prebuilt archive from [GitHub Releases](https://github.com/sae-ru/NEX/releases)
and verify its published SHA256 before extracting it. Each release records its
source revision, supported host and acceptance scope.

The [qualified0.162 macOS ARM64 record](releases/0.162.0.json) identifies the exact
archive `nex-sdk-0.162.0-macos-arm64-development.tar.gz`, minimum macOS27.0:

```text
SHA256 c1393c94709d3e3290d39b1a60da7ad78e28705bfa6cea539e74ff7e40bc6208
```

This is a historical 0.162.0 archive. To use the current implementation, select
a matching published SDK or build the source revision above and verify its
actual `doctor` and `describe` output. Cloning `main` selects the published branch head; its version can differ
from an unpublished development checkout. The [0.159 release](https://github.com/sae-ru/NEX/releases/tag/v0.159.0)
also retains its separate historical scope.

Keep `bin/nex` and `share/nex` together. Select your actual OS/architecture;
macOS ARM64 binaries do not run on Windows. Ordinary CMake installation uses
local dependencies; portable bundles require separate closure/relocation checks.
The0.162 record qualifies actual Python3.10.22/3.14.9, source/dependency denial,
read-only moved/restored SDKs, browser builds and live debugging. Its resource
snapshot is pinned; use this current online guide for publication status.

Confirm toolchain, language, runtime and tool paths with `doctor` and `describe`.
For a GUI coding agent, run those commands in its terminal too.

## Create an application

```sh
nex init my-app --language-version 0.30
cd my-app
nex check --json
nex test --json
nex run --json
nex build --profile release --json
```

Edit `.nex` source and repeat check/test. Native output can run without NEX or an
LLM when its actual runtime/system dependencies are available. The build JSON
names the artifact. Examples in [examples/learn](../examples/learn) demonstrate
values, typed errors and CPU mapping.

`nex.json` selects source language, entry and libraries. `nex.build.json` adds
component architecture; `nex lock` pins dependencies. Older graph histories need
an explicit migration. Editing a version number is not a migration.

## Keep a project in Git

Track source, manifests, lock files, tests, reviewed task/contracts, required
assets and intentional build configuration. Exclude credentials, local grants,
keys, caches, binaries and `node_modules`. [Example application `.gitignore` and Git commands (Russian)](quickstart.md#3-что-хранить-в-git)

Before the first `git add`, put this line in the project's root `.gitattributes`
and commit that file.

```gitattributes
*.nex -text
```

NEX pins the exact bytes of each imported library source in `nex.lock.json`.
This Git rule preserves LF and CRLF source bytes across checkouts, including
Git for Windows with `core.autocrlf=true`. If a fresh clone reports `E_LOCK`,
run `git ls-files --eol -- '*.nex'` and compare the affected library with
the original working copy before updating its pin. Commit any vendored library
sources alongside the manifest and lock. Run `nex test --json` in the clone.

Source Git history does not by itself retain the semantic store's complete
revision/ID history. Preserve graph history with the maintained snapshot/export
workflow, separately from generated caches:

```sh
nex snapshot --directory ../my-app-snapshot --json
```

When redistributing NEX runtime code, retain its [MIT notice](../LICENSE) and
applicable third-party notices. Your application source can have its own license.

Read [snapshots](snapshots.md), [history](history.md) and the
[current-language migration guide](source-contract-migration.md)
before moving an existing store or upgrading language versions.

## Use an LLM

Install [NEX Developer Tools 0.1.22](https://github.com/sae-ru/NEX/releases/tag/codex-plugin-v0.1.22) separately. The [prebuilt SDK 2.5.0 archives](sdk-build.md#agent-tools-in-the-installed-sdk) include the matching skill.
Keep its `bin` directory first on PATH for this session. Check
`nex describe --field source_syntax --json` before using the new syntax.

Give it [BOOTSTRAP](../llm/BOOTSTRAP.md) and the [coding contract](../llm/SYSTEM_PROMPT.md).
Ask it to discover actual capabilities, retrieve bounded symbol context and
validate behavior. [LEARNING](../llm/LEARNING.md) provides the compact entry point.
The compiler and tests decide acceptance; a plausible generated answer does not.

To use Hermes or Codex, add the following instructions to `AGENTS.md` beside
`nex.json` and commit the file with your application.

```markdown
Keep the language in nex.json. Read `nex guide --kind prompt` once per SDK build.
For a failing test, check `nex help test` once per SDK. If it lists `--repair-context`, run `nex test ENTRY --repair-context --json` with the entry from nex.json. Otherwise use `python3 nex-repair-context.py` (Windows uses `py -3 nex-repair-context.py`). Start with the assertion and function excerpt.
After editing, run `nex test --symbol NAME --json` on the current source. Run `nex test --json` for the project.
```

With the prebuilt SDK 1.0 archives, download the Python driver next to
`nex.json`. From that directory run `python3 nex-repair-context.py`
(on Windows, `py -3 nex-repair-context.py`). The driver uses the project entry
and the `nex` executable on PATH. Give the agent the resulting JSON. If the
excerpt leaves a question open, use a command in `repair_context.inspect`
to read the relevant callee. [Download the driver](https://github.com/sae-ru/NEX/releases/download/v1.0.0/nex-repair-context.py) · [SHA256SUMS](https://github.com/sae-ru/NEX/releases/download/v1.0.0/SHA256SUMS)

### Hermes

Extract the [standalone skill 0.1.22](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-programming-0.1.22.zip) into `~/.hermes/skills/`. The file should be at `~/.hermes/skills/nex-programming/SKILL.md`. Invoke `/nex-programming` in Hermes. [Hermes skill documentation](https://hermesagent.com/docs/user-guide/features/skills)

Start `hermes` in the application directory. In Hermes, `/context` shows which
project instructions it loaded. If you use a project-specific `.hermes.md`,
add the NEX instructions there. Ask Hermes to run `nex doctor --json` in its
terminal and then `nex test --json`. For a Docker or SSH terminal, make the SDK
available on the command path inside that environment.

### Codex

Install NEX Developer Tools 0.1.22 and open the project directory. In a new Codex
chat, invoke `$nex-developer-tools:nex-programming`. [Download the Codex plugin](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-developer-tools-0.1.22-codex.zip) · [Installation instructions](codex-plugin-install.md#installation)

### Claude Code

Install NEX and check that `nex doctor` runs in the same environment as
Claude Code. Add the marketplace from a local NEX checkout:

```sh
claude plugin marketplace add /absolute/path/to/NEX
claude plugin install nex-developer-tools@nex-plugins
```

For an SDK built from this source, the marketplace directory is
`<sdk>/share/nex`. Once the marketplace is in the GitHub default branch, you can
fetch just the catalogue and plugin directories:

```sh
claude plugin marketplace add sae-ru/NEX --sparse .claude-plugin plugins/nex
```

In Claude Code, open your application and enter
`/nex-developer-tools:nex-programming Fix the failing test and rerun it.`
For a project-only skill, copy the entire `plugins/nex/skills/nex-programming`
directory into the application's `.claude/skills/` and invoke `/nex-programming`.
[Claude Code plugin installation](https://code.claude.com/docs/en/plugins/install)

### DeepSeek Harness

Download [nex-programming-0.1.22.zip](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-programming-0.1.22.zip) and extract it into `.agents/skills/` at the root of the application. Harness discovers `.agents/skills/nex-programming/SKILL.md` and loads its instructions on demand.

To get the skill from the current `main`, use Git in Bash or PowerShell.

```sh
git clone --depth 1 --filter=blob:none --sparse https://github.com/sae-ru/NEX.git nex-skill-src
git -C nex-skill-src sparse-checkout set plugins/nex/skills/nex-programming
```

Copy the entire `nex-skill-src/plugins/nex/skills/nex-programming` directory into `.agents/skills/` at the root of your NEX application. Commit it with the application to share it with collaborators. For all your projects, copy it into `~/.dsh/skills/` or the `skills/` directory under your configured DSH home.

Open the application in Harness and enter `/nex-programming Fix the failing test and run it again.` Make `nex` available on the agent terminal’s PATH or give it the full executable path. Harness Desktop 0.2.2-rc.5 loaded the skill from both locations. The native test in the bundled example passed after correcting the result from 23 to 42. [Skill source](https://github.com/sae-ru/NEX/tree/main/plugins/nex/skills/nex-programming) · [Harness skill discovery](https://github.com/deepseek-ai/deepseek-harness/blob/master/docs/subsystems/skills.md)
