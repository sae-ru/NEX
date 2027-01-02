![NEX. A failing test leads to a source function in the task-board example.](docs/assets/nex-header.svg)

# NEX — Neural Execution Language

**A language and SDK for building software with a coding agent.** A fresh agent can open an unfamiliar repository, follow a failing test to a source function and build a checked native binary. The application runs independently of the model.

[Download SDK 2.8.0 with `--standalone`](https://github.com/sae-ru/NEX/releases/tag/v2.8.0) · [Quickstart](#run-your-first-nex-program) · [VS Code](#develop-in-vs-code) · [Coding agents](#develop-with-an-agent) · [Русский](README.ru.md)

[![Core CI](https://github.com/sae-ru/NEX/actions/workflows/core.yml/badge.svg?branch=main)](https://github.com/sae-ru/NEX/actions/workflows/core.yml) · [Request a feature](https://github.com/sae-ru/NEX/issues) · [MIT](LICENSE) · [Language 0.30](docs/language.md)

[What changed in SDK 2.8.0](#what-changed-in-sdk-280) · [Transfer example](examples/source-syntax/README.md) · [Local repair experiment](docs/local-repair-030-2026-12-12.ru.md)

**Stable SDK 2.8.0 · language 0.30 · [NEX Developer Tools 0.1.22](https://github.com/sae-ru/NEX/releases/tag/codex-plugin-v0.1.22).** Ship a CLI or HTTP server as one executable. The target machine needs no NEX SDK. [Platform checks](https://github.com/sae-ru/NEX/releases/download/v2.8.0/qualification.json)

[Packages and OpenAPI](docs/native-packages.md) · [External JSON](docs/external-json.md) · [JetStream without Python](docs/dependency-clients.md#jetstream) · [Model import and verification](docs/model-tools.md) · [Native tensors, ONNX Runtime, OpenCV, GPU and NPU](docs/tensor.md) · [Tensor measurements](docs/sdk-2.2-checks.md)

[Dense arrays and SIMD](docs/dense.md) · [ONNX, RKNN and PyTorch inference](docs/models.md#reusable-model-sessions) · [CPU, Metal and CUDA measurements](docs/nex-2.0.md)

## Run your first NEX program

**Download SDK 2.8.0** to try `nex find`, `nex prompt` and `nex sample`. [Windows x64](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-sdk-2.8.0-windows-x86_64.tar.gz) · [macOS 27.2+ ARM64](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-sdk-2.8.0-macos-arm64.tar.gz) · [Linux x86-64](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-sdk-2.8.0-linux-x86_64.tar.gz) · [Linux ARM64](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-sdk-2.8.0-linux-arm64.tar.gz)

Linux also has archives tested on older glibc hosts. [Astra Linux x86-64, glibc 2.28](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-sdk-2.8.0-linux-x86_64-glibc2.28.tar.gz) · [Debian 12 ARM64, glibc 2.36](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-sdk-2.8.0-linux-arm64-glibc2.36.tar.gz) · [Choose a Linux archive](docs/getting-started.en.md#install-a-linux-or-windows-sdk-from-a-release)

Verify the archive, extract it and add its `bin` directory to your PATH. Then run the commands below. [SHA256SUMS](https://github.com/sae-ru/NEX/releases/download/v2.8.0/SHA256SUMS) · [Host prerequisites](https://github.com/sae-ru/NEX/releases/tag/v2.8.0)

```sh
nex doctor --json
nex init nex-demo
cd nex-demo
nex test
nex run
```

The starter test `app::sum_test` passes and the program prints `55`. Change
`total + i` to `total - i` in `src/main.nex` and run `nex test --json` to
see the failing assertion. Restore `total + i` before building the executable.

For a larger example, Workboard combines a browser UI, native HTTP server and SQLite.
[Workboard sources and setup](examples/workboard/README.md)

### Ship one executable

In `nex-demo`, run

```sh
mkdir dist
nex build src/main.nex --standalone -o dist/hello
```

Copy just `dist/hello` to a compatible machine with the same OS and CPU architecture. It prints `55`. On Windows use `-o dist/hello.exe`.

For an HTTP server with entry point `main.nex`, run `nex build main.nex --target server --standalone -o dist/backend`. The executable includes supported libraries such as SQLite and OpenSSL and their license notices. Keep configuration, certificates, databases and web assets separate. Use a regular build for PostgreSQL or FFI libraries.

[Supported targets and limits](docs/standalone.md) · [Standalone test results](https://github.com/sae-ru/NEX/releases/download/v2.8.0/standalone.json)

## What changed in SDK 2.8.0

- [Mobile apps](docs/mobile.md) can use the camera, location, files, notifications, sensors and other device services. The [sample](examples/mobile-device) checks two float32 GPU operations via OpenGL ES on Android or Metal on iOS. The HyperOS profile targets Android-compatible Xiaomi devices. HarmonyOS is experimental.
- [Memory diagnostics](docs/memcheck.md) link live allocations to functions and graph revisions. Try `nex memcheck src/main.nex --stress --iterations 5 --json` on the starter project.
- [New library modules](docs/sdk27.md) cover matrix views, ranges, selection, packed numeric columns, binary protocols, number conversion, temporary memory and error recovery.

### Server APIs introduced in SDK 2.5

A service can now wait for a database event, check a session from HTTP headers and return the exact JSON format a client expects. Run any command below in a project for imports, signatures and an example.

| Task | API | Example |
| --- | --- | --- |
| Receive a notification after commit | [LISTEN and NOTIFY](docs/stdlib-application.md#postgresql-listen-and-notify) on a dedicated connection with cancellation and timeouts | `nex find "postgresql listen notify"` |
| Check Bearer and Cookie in an application | [Binary HTTP](docs/server.md#binary-api-and-application-authentication), repeated headers, 206 and 416 responses | `nex find "http api headers"` |
| Generate reproducible JSON bytes for an ETag | [Key sorting, escaping and separators](docs/external-json.md#deterministic-formatting) | `nex find "json dumps"` |
| Keep a worker listening between tasks | [PostgreSQL notification service](docs/stdlib-application.md#postgresql-notification-service) | `nex find "postgres service listen"` |
| Authorize a WebSocket on the same server | [Routes and Upgrade](docs/server.md#multiple-routes-and-websocket-admission) | `nex find "http websocket upgrade"` |
| Push PostgreSQL notifications to authorized WebSocket clients | [Topics and delivery](docs/server.md#push-to-an-authorized-websocket-topic) | `nex find "websocket push"` |
| Stop a running request from a second POST | [Cooperative cancellation](docs/server.md#cooperative-cancellation-between-requests) | `nex find "http cancel operation"` |
| Pass large buffers to native tasks | [Binary FFI budget](docs/task-foreign-prototype.md#binary-task-arguments) | `nex find "ffi bytes"` |

The first example requires libpq and `NEX_POSTGRES_DSN`. Application authentication requires the explicit `--api-auth handler` flag. Host authentication remains the default.

### Find and pin a package

`nex find` searches the project, standard library and SDK packages by task. Try finding an OpenCV operation and pinning its source package in a new project.

```sh
nex find "opencv" --limit 1
nex dep add nex_adapters@0.1.0 --registry https://raw.githubusercontent.com/sae-ru/NEX/8ef85ef0769983369c8157bdaabfa6982488e80a/registry
nex dep verify --json
```

For offline installation, pass the extracted SDK’s `share/nex/registry` directory to `--registry`. These commands verify the source package and its dependencies. To execute the operation, configure the [OpenCV adapter](tools/optional_packages/README.md). This particular package uses a Python process. The [native OpenCV adapter](docs/tensor.md) runs in process. For in-process C and C++ libraries, use [generated bindings](docs/native-packages.md). For REST clients, use `nex openapi`.

The SDK includes [dense numeric arrays, mutable collections and SIMD](docs/dense.md), [file mapping](docs/files.md) and [reusable model sessions](docs/models.md#reusable-model-sessions). Install model runtimes and device drivers separately.

### A language 0.30 example

The second transfer below retains the first transfer's endpoints and changes only the amount. Save this as `main.nex` and run `nex test main.nex --json`.

```nex
module payments;

struct Transfer {
  source: str;
  destination: str;
  cents: i64;
}

fn total(items: list<Transfer>) -> i64 {
  var sum = 0;
  for item in items {
    sum = sum + item.cents;
  }
  return sum;
}

test fn copy_keeps_original() -> unit {
  let first = Transfer(destination: "B", source: "A", cents: 1000);
  let second = first with { cents: 500 };
  assert(first.cents == 1000);
  assert(total([first, second]) == 1500);
}
```

- **Local types and structures.** The compiler infers `let` and `var` types from initializers. Supply an annotation where needed, as in `let ids: list<i64> = [];`. Named fields can appear in any order. Each expression runs once in source order. A `with` update creates a new value.
- **Iteration.** A `for` loop takes a snapshot of a list, a string of Unicode scalars or a sequence of bytes. Reassigning the source variable does not affect the loop.
- **Results and assignments.** Each local `result<T>` must be read before an overwrite or exit on each analyzed path. The checker follows branches, `match`, loops, short-circuit operators, `?`, exceptions and `finally`. Other local definitions need one reachable read. Dropped results produce `E_UNUSED_RESULT`. Unread definitions and discarded pure expressions produce `E_UNUSED_VALUE`. Use `discard: expr;` for deliberate omissions.
- **Adoption.** `nex init` now sets `"strict_results": true`. Existing projects without this setting see warnings from `nex check`. Run `nex check --strict --json`, resolve the diagnostics and enable the option in `nex.json`. Both `apply` and `import` respect the destination project's policy.

| Task | Command and behavior |
|---|---|
| Preview a repair | [`nex fix --all --json`](docs/fixes.md) checks up to 16 successive edits to one file. It handles name and field typos, propagation with `?`, and keeping the return value of `push`, `set` or `with`. Review the changes, run `nex fix --all --apply --json` and rerun the tests. Rejection leaves the file unchanged. |
| Inspect a failed assertion | [`nex test --show-values --json`](docs/diagnostics.md#assertion-values) adds bounded operand previews, including `actual` and `expected` for equality. Check `truncated`. Use only with data suitable for logs. |
| Get source context | `nex context --kind brief --symbol payments::total --json` returns the excerpt, callee signatures and related tests. Function context and `nex test --repair-context --json` follow closures and contract helpers to the named calls in the source. |
| Find an API | [`nex find "write the entire text to a file" --limit 1`](docs/cli.md#checking-and-testing-030-source) distinguishes writes from reads. English and Russian queries are supported. Try `nex find "group by" --limit 1 --json` for a grouping example. The selected SDK supplies signatures. |
| Check an interior case | From the [transfer example](examples/source-syntax/README.md), run `nex contract --kind boundaries --symbol transfers::fee --directory generated --json`. Execute the returned `test_argv` inside `generated`. |

The [contract test generator](docs/source-contracts.md#boundary-tests) accepts pure functions with 1–8 parameters. Inputs can be `i64`, `bool`, `str`, lists and concrete structures, including nested combinations. It tries empty and single-element collections, Unicode text and the smallest and largest sizes allowed by the preconditions and generation limits. Check `source_syntax.boundary_tests` for limits, `counterexamples` for potential failures and `body_analysis.status` for partial exploration. An empty list of counterexamples does not prove correctness.

In a [local Qwen3.8 27B trial](docs/local-repair-030-2026-12-12.ru.md), `nex fix` resolved 4 of 10 small repairs before inference. The other 6 required a model call. Token use fell from 1,314 to 837, a 36.3% reduction relative to direct NEX requests on this task set.

## Try a real repair

Move a card twice on the task board. The server confirms the second move, then the first reply arrives late and sends the card back. The repository includes a starter with that bug. From the root of a NEX checkout, reproduce it with:

```sh
cd experiments/quality/codex-board-late-reply/starter
nex test checks.nex --json
```

The `delayed_move_reply` test should fail. Open this folder in a fresh agent session and give it one task:

> Fix the late server reply. Keep the public signatures and wire protocol. Run the same test after the edit.

The SDK can show a function’s source, its callees and related tests. To hand off a build, keep the Git commit, the revision from `nex check --json`, the report from `nex build --revision <revision> --json` and the binary’s SHA-256. [Task and accepted patch](experiments/quality/codex-board-late-reply/README.md) · [CLI contract](docs/cli-consumer-contract.md)

## Develop in VS Code

Install the NEX SDK and the **NEX Language Tools** extension. In VS Code,
choose **Extensions → Install from VSIX…** and select the extension's
`.vsix` file. Set `nex.compilerPath` to the SDK executable if `nex` is
outside the editor's PATH. [Download VSIX 0.10.0](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-language-tools-0.10.0.vsix) · [Build or install the VS Code extension](editor/vscode/README.md#install-the-extension)

Open `examples/workboard`, run **NEX: Build Project** and select **Server and Web**.
Then run **NEX: Run Project** to start the server and open the app in a browser.
Use **NEX: Copy Development Token** to sign in and **NEX: Stop Project** to
stop the server. [Workboard guide](examples/workboard/README.md#build-run-and-test-in-vs-code)

## Develop with an agent

Install [NEX Developer Tools 0.1.22](https://github.com/sae-ru/NEX/releases/tag/codex-plugin-v0.1.22) separately. The [prebuilt SDK 2.8.0 archives](docs/sdk-build.md#agent-tools-in-the-installed-sdk) include the matching skill. For a query such as `decimal.parse_i64`, the skill reads only the `std::decimal` module documentation. Set `nex.compilerPath` in VS Code to the same executable you use in the shell.

**Codex.** Add the GitHub marketplace and install the plugin. In a new chat, invoke `$nex-developer-tools:nex-programming`.

```sh
codex plugin marketplace add sae-ru/NEX --ref codex-plugin-v0.1.22 --sparse .agents/plugins --sparse plugins/nex
codex plugin add nex-developer-tools@nex-plugins
codex plugin list --marketplace nex-plugins --json
```

[Download Codex plugin 0.1.22](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-developer-tools-0.1.22-codex.zip) · [SHA-256](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-developer-tools-0.1.22-codex.sha256)

**Claude Code.** Install the shared NEX plugin from a checkout or a freshly built SDK. Invoke `/nex-developer-tools:nex-programming` from your application. [Claude Code setup](docs/getting-started.en.md#claude-code)

**Hermes and DeepSeek Harness.** Extract `nex-programming` into `~/.hermes/skills/` for Hermes, or into `~/.dsh/skills/` or the project’s `.agents/skills/` for DeepSeek Harness. Invoke `/nex-programming` in the agent. [Download the skill 0.1.22](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-programming-0.1.22.zip) · [SHA-256](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-programming-0.1.22.sha256)

`nex prompt` adds selected API signatures, available entry source and an edit-and-test command to an assignment. Pass the resulting text to any agent as its first message. [Example invocation](docs/cli.md#prepare-a-coding-task-before-starting-the-agent) · [Agent instructions](llms.txt) · [Offline installation](docs/codex-plugin-install.md#installation)

## Missing a language feature or SDK function?

Try `nex find "write the entire text to a file" --limit 1` with a description of your task. If the language or SDK still lacks what you need, [request it in NEX Issues](https://github.com/sae-ru/NEX/issues). Search existing requests first. Include a small example, the expected result, your SDK and language versions, and the target platform.

Coding agents can draft the request using sample data. Publish it only with the user's permission.

## What the measurements show

### Creating a program and extending it in a fresh session

NEX gives a coding agent a short assignment grounded in the application itself. For a new program, the SDK supplies the selected API signatures and a command to write the source and check examples. For an existing program, it includes the current entry point and launcher. A fresh agent can start with the edit even without chat history.

| Native NEX workflow | CSV revenue utility | Add refunds | Total tokens |
|---|---:|---:|---:|
| Previous workflow with plugin 0.1.8 | 148,081 | 87,378 | 235,459 |
| Assignment prepared by `nex prompt` | 22,819 | 23,651 | **46,470** |

This task used **80.3% fewer tokens**, including cached input and all attempts. Each stage used one tool call to write the program and check examples. Independent acceptance compared the output bytes for three and six cases, respectively. Each workflow was measured once on macOS. [Method and token counts](experiments/quality/codex-native-csv/README.md)

### Tokens per accepted task-board fix

On 24 November 2026, Codex (`gpt-6.2-sol`) fixed a bug in three implementations of Shift board.
A late server reply moved a card back to its previous column. All nine fixes passed the visible
test, the hidden checks and the same two Chrome scenarios on the first attempt.

| Language | Accepted / attempted | Uncached input | Cached input | Output | Total for 3 runs | Per accepted fix |
|---|---:|---:|---:|---:|---:|---:|
| NEX SDK 1.0.0 | 3/3 | 15,056 | 156,416 | 948 | 172,420 | 57,473 |
| C++20 | 3/3 | 17,318 | 212,992 | 1,034 | 231,344 | 77,115 |
| Python | 3/3 | 17,413 | 240,640 | 1,756 | 259,809 | 86,603 |

On this bug, NEX used **25.5% fewer tokens than C++20 and 33.6% fewer than Python**.
Totals include all input and output across all attempts. Cached input counts once.
[Method and results by run](experiments/quality/codex-board-languages/README.md) · [Codex token counts and patches](experiments/quality/codex-board-languages/results.json)

These runs tested program creation and repair in unfamiliar code. A further test of the design would give a different team only the repository and a release archive six months later, then ask them to identify the binary’s revision, fix a new failure and repeat acceptance on the target platforms. That end-to-end handoff still needs to be measured.

### Other measurements

Other Codex studies cover [warehouse billing in three languages](docs/codex-billing-languages-2026-11-23.ru.md), [three NEX maintenance tasks](docs/codex-maintenance-2026-11-22.ru.md) and [diagnostics on a multi-module project](docs/codex-multimodule-2026-11-22.ru.md). The language overview also covers the local Qwen task suite, rebuild times and native execution benchmarks. [Other measurements](docs/overview.en.md#measurements)

On one Mac, the checked-integer benchmark took a median of 0.296170 s in NEX 0.162.2, 0.290189 s in checked C++ and 7.610111 s in Python. [Runtime benchmark](docs/evidence/macos-e63-sdk-complete-0.162.2-2026-11-09.json)

## What you can build

The implemented core includes modules, generics and traits, immutable aggregates,
linear list/text/byte construction, Unicode strings and bytes, checked arithmetic,
typed source errors and `finally`, structured tasks, graph history, project
components, native libraries, HTTP/API and browser adapters, debugging,
profiling and bounded scalar verification.

A project can share portable logic between a native server and a TypeScript /
React / Vite client. Device execution uses explicit trusted providers. Read the
[overview](docs/overview.en.md) for the distinction between source features and
platform acceptance.

## Development status

Development **toolchain 2.9.0 / language 0.30** adds [React and Ant Design](docs/sdk29.md).
Use `nex ui oidc --directory demo` for [native Keycloak login](docs/sdk29.md#oidc-and-keycloak),
automatic token refresh and shared PostgreSQL sessions. No Python gateway is required.
The native server checks object permissions and versions on each change.

The [library guide](docs/sdk27.md) covers multidimensional views, lazy ranges, ranking, binary data, numeric conversion and typed arenas. [Mobile projects](docs/mobile.md) use opt-in device commands on Android, Xiaomi HyperOS and iOS. See the [device example](examples/mobile-device) for GPS, camera and GPU dispatch. HarmonyOS support is experimental. Use [nex memcheck](docs/memcheck.md) to trace live allocations and check server workloads and accelerator resources.

The stable SDK reports **toolchain 2.8.0 / language 0.30 / task ABIs 7/8**.
All ordinary projects use 0.30. Retained 0.28 and 0.29 graphs can be inspected
and explicitly migrated. **SDK 2.8.0** is available for macOS ARM64, Windows x64,
Linux x86-64 and Linux ARM64. [Download the SDK](https://github.com/sae-ru/NEX/releases/tag/v2.8.0) · [Migration guide](docs/compatibility.md#archived-source-and-the-physical-projection)

The SDK includes [streaming CSV, decimal parsing and complete file writes](docs/stdlib.md#streaming-csv-and-file-io).
It includes [PostgreSQL pools and cursors](docs/stdlib-application.md#sqlite-and-postgresql),
[the Workboard service](examples/workboard/README.md) and
[HTTP/SQL latency diagnostics](docs/server.md#sql-incident-traces-for-native-task-handlers).
[PLAN.md](PLAN.md) tracks future work.

The upgrade check from SDK 2.5.0 covers documented 0.30 source behavior, public
standard-library declarations, specified CLI fields and project history. The four
standard SDK archives were compared with the previous stable SDK 2.5.0. The two
older-glibc archives passed separate native installation and execution checks.
[Compatibility contract](docs/compatibility.md#compatibility-target-for-10) · [Results by host](https://github.com/sae-ru/NEX/releases/download/v2.8.0/compatibility.json) · [Older Linux installation results](https://github.com/sae-ru/NEX/releases/download/v2.8.0/qualification-legacy-linux.json)

Language 0.30 supports typed cells, [structured reference tasks](docs/reference-tasks.md),
[persistent UI](docs/persistent-ui.md), native libraries and
[persistent C++ host sessions](docs/native-task-sessions.md).
[Native debugging](docs/reference-provider-debugging.md) and
[profiling](docs/reference-task-profiling.md) cover source-backed provider images.
Standalone HTTP owner-thread tasks support [LLDB/DAP](docs/server-debugging.md#owner-thread-http-tasks-in-030)
and pinned-workload profiling. The [compatibility guide](docs/compatibility.md)
describes the project contracts and migration path.
[Workboard](examples/workboard/README.md) joins a browser UI, HTTP/tasks, SQLite,
file export/restore and a summary Worker; it is a required SDK consumption phase.
Ordinary libraries include [hash containers](docs/hash-containers.md),
[ordered maps](docs/ordered-containers.md) and [queues/heaps](docs/sequence-containers.md).
[Java int](docs/java-integers.md)/[long](docs/java-long.md) have explicit domains;
the [IEEE kernel](docs/ieee-numeric.md) still has no source types.

Run `nex guide --kind prompt` to read the coding instructions shipped with
SDK 1.0.0 (1,833 UTF-8 bytes). The Qwen study used an earlier version of the
instructions. Its report includes all 60 outcomes and identifies missing usage
data. [Coding instructions](llm/SYSTEM_PROMPT.md) · [Qwen study](docs/llm-cost-qwen38-27b-2026-11-17.en.md)
[Reference-context preparation](docs/llm-entry-v3.md) supplies public
source-task/byte guides and normative reviewer context. A subsequent
[three-slot pilot](docs/evidence/llm-response-envelope-v4-0.280.1-2026-11-17.json)
checked response framing and completed all three attempts.

| Platform | Recorded checks | Scope |
|---|---|---|
| macOS ARM64 | Relocated and archive-restored SDK, Metal kernels | Apple Silicon |
| Windows x64 | Relocated and archive-restored SDK, CUDA kernels | Device and driver requirements apply to CUDA |
| Linux x86-64 | Relocated and archive-restored SDK, native build of an application on Fedora | Native builds require compatible host libraries |
| Linux ARM64 | Relocated and archive-restored SDK, GPU and NPU on CIX P1 and RK3588 | Devices, operations and userspace versions are listed in the [SDK 1.0 device report](https://github.com/sae-ru/NEX/releases/download/v1.0.0/qualification.json) |
| iOS Simulator | [Debug/Release, launch and actual UI input](docs/evidence/mobile-ios-release-0.244.0-2026-11-13.json) | device signing/store delivery |
| Android emulator | [signed release APK, launch and add interaction](docs/evidence/mobile-android-release-signed-0.244.0-2026-11-13.json) | Play Store delivery |
| macOS desktop app | [standalone embedded app, live input](docs/evidence/desktop-macos-interaction-0.244.0-2026-11-13.json) | Developer ID/notarization |

HTTP task-provider debugging/profiling, parallel reference transfer, general
GPU/NPU compilation, Apple NPU, native desktop UI, Studio, converters and other
[migration prerequisites](docs/migration-readiness.md) remain open. The
[implementation sequence](docs/implementation-1-6.md) and [original PLAN](PLAN.md)
retain these requirements. CUDA/OpenCL emission covers its advertised subsets.

[STATUS.md](STATUS.md), [CI scope](docs/ci.md) and [versioned evidence](docs/evidence/)
retain exact source/compiler/archive identities, original failures and each
result's scope. The macOS ARM64 SDK uses ad-hoc signatures and requires macOS 27, an Apple SDK and Python. Web builds also require Node.js and npm.

## Build and use

Start with the [current installation guide](docs/getting-started.en.md). A source
build requires C++20, CMake 3.25+, LLVM/MLIR 22.1.x or 23.1.x, SQLite, OpenSSL 3 or 4, Z3 and
Python 3.10+. The full CTest suite includes Web/TypeScript workflows and also
requires Node.js 22.18+, npm and the repository's locked web dependencies.
On Unix, the ELF fixture tests also require matching LLVM `ld.lld` and `llvm-ar`;
use `-DNEX_ELF_TEST_LD=/absolute/path/to/ld.lld` when LLD has a separate prefix.

For a short development loop after configuring, use the [17-group core layer](docs/testing.md):

```sh
cmake --build build --target nex_core_tests -j 4
ctest --test-dir build -L '^core$' --output-on-failure
```

It needs the selected compiler build and Python, with no Node/npm preparation.
The [tier inventory](cmake/test-tiers.json) also labels browser, platform, SDK and
scale groups.

Shared [development presets](docs/development-build.md) also provide
`cmake --workflow --preset dev-core` with separate Debug/Release build directories.
See [CI receipts and workflow scope](docs/ci.md) for the automated checks.
To build the SDK, Codex plugin and standalone skill from one clean checkout,
run `python3 -B tools/sdk_build.py run --with-plugins` with a host configuration and a
fresh output directory. [SDK and plugin build guide](docs/sdk-build.md)
The published release includes the acceptance results for each portable archive.
[SDK 2.8.0 qualification results](https://github.com/sae-ru/NEX/releases/download/v2.8.0/qualification.json)

Use the complete workflow below at the agreed milestone:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
npm --prefix web ci --cache "$PWD/build/npm-cache" --ignore-scripts --no-audit --no-fund
NEX_TSC="$PWD/web/node_modules/typescript/bin/tsc" \
NEX_NPM_CACHE="$PWD/build/npm-cache" \
ctest --test-dir build --output-on-failure
cmake --install build --prefix /absolute/path/to/nex-sdk
```

For saved CTest results, use the [registry/JUnit checker](docs/ctest-results.md).
It includes required fixture groups and rejects incomplete or skipped runs.

Keep `bin/nex` and `share/nex` together. Ordinary CMake installation uses the
build machine's dependencies; [portable SDK packaging](docs/sdk.md) is a separate
verified workflow.

```sh
nex doctor --json
nex describe --kind index --json
nex init /path/to/my-app
```

## Documentation

[Documentation index](docs/INDEX.md) · [Specification](docs/language.md) · [Grammar](docs/grammar.ebnf) ·
[Architecture](docs/architecture.md) · [Web](docs/web.md) ·
[Project builds](docs/project-build.md) · [Errors](docs/exceptions.md) ·
[Debugging](docs/debugging.md) · [Profiling](docs/profiling.md) ·
[Quality criteria](docs/quality.md) · [Windows handoff](docs/windows-handoff-current.md)

For agents, start with [llms.txt](llms.txt), [AGENTS.md](AGENTS.md),
[BOOTSTRAP](llm/BOOTSTRAP.md) and the [coding contract](llm/SYSTEM_PROMPT.md).
The roadmap and historical development notes describe work beyond implemented
support; always verify the actual compiler and matching evidence.

## License

NEX-authored code and documentation use the [MIT license](LICENSE). Bundled
components retain their own [licenses and notices](THIRD_PARTY.md).
