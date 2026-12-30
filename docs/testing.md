# Development test layers

For the SDK 1.0 installation checks and the replay of projects from the public beta, see the [SDK build guide](sdk-build.md) and [compatibility contract](compatibility.md). The versioned runs below retain their original scope.

CTest labels select an explicit development scope. The full unfiltered registry
remains the milestone/release gate. Language/backend changes still need the
affected observable-semantics and rejected-program checks.

For SDK 2.1 library discovery and bindings run `ctest --test-dir build -R '^(api_find|native_packages|package_registry_https)$' --output-on-failure`. The registry fixture uses a local HTTPS listener. See [platform coverage and external prerequisites](sdk-2.1-checks.md) for the separate package checks.

## PostgreSQL notifications, binary HTTP and JSON formatting

For live checks on Linux or macOS, install Python psycopg 3 and libpq.
Set `NEX_PG_TEST_DSN` to a disposable PostgreSQL database with schema creation
and permission to terminate its own connections. Use separate test databases
for parallel runs. The WebSocket test creates and drops a temporary schema.

```sh
nex build examples/websocket-push/main.nex --target server --profile release -o ./updates
python3 -I tests/websocket_push.py ./updates
nex build examples/http-operations/main.nex --target server --profile release -o ./jobs
python3 -I tests/http_operations.py ./jobs
nex build examples/postgres-service/main.nex --profile release -o ./worker
python3 -I tests/postgres_service.py ./worker
```


```sh
ctest --test-dir build -R '^(postgres_notify|extended_http|http_binary_service|json_format|api_find)$' --output-on-failure
```

For live tests export `NEX_PG_TEST_DSN` for a disposable PostgreSQL 15+
database owned by the test role and make libpq available. The disconnect
test terminates only the listener on its randomly named test channel.
The HTTP test runs four transactions concurrently. Without this variable
the suite checks notification programs and invalid arguments, and exercises
HTTP with a local session fixture. Set `NEX_POSTGRES_DSN` for live SQL
recipes in `api_find`. The JSON test compares interpreter and release output
with Python byte for byte.

## SDK 2.7 focused checks

`ctest --test-dir build -R '^(sdk27_library|mobile_projects|memcheck)$' --output-on-failure`
checks library agreement, Android and HarmonyOS generation boundaries and
sampled allocation stacks. For a native-only target run
`python3 -B tests/sdk27.py /path/to/nex --native-only`. The [comparison](sdk27.md#reproduce-the-comparison)
keeps timings separate from correctness. When a confidence interval crosses the
5% target, pass the original work directory, `--extend previous.json` and a
new output filename to add observations on the same binaries. The report
retains previous pairs and verifies input and executable hashes first.

## Fast compiler loop

Configure the source build using the [README dependencies](../README.md#build-and-use),
then build only the existing compiler and probes required by the small core set:

```sh
cmake --build build --target nex_core_tests -j 4
ctest --test-dir build -L '^core$' -j 1 --output-on-failure
```

The [development presets](development-build.md) also provide
`cmake --workflow --preset dev-core` for configure/build/core-test orchestration.
The [CI receipt runner](ci.md) also saves and validates the actual registry,
JUnit, exit code and logs for core/full selections. For a failed group, use an
explicit diagnostic selection with a fresh evidence directory:

```sh
python3 tools/ci/ctest.py --build build --tier selected \
  --select task_provider_profile_native --output build/profile-diagnostic
```

Names are exact registered groups; repeat `--select` for several groups. The
receipt includes their actual fixture setup/cleanup and rejects unknown names,
missing results, failed or skipped groups. A selected receipt does not qualify
the full suite or an SDK. The Linux wrapper accepts the same selection, and the
manual full-workflow input `test_group` runs that diagnostic scope on the pinned
Ubuntu Debug toolchain. Scheduled runs and empty manual inputs retain the full
source and installed-SDK workflow. Profile tests print method progress without
buffering so a timeout retains the last active scenario.

The Linux wrapper prepares the CPU-only model environment for `model_tools`
and the FFmpeg encoder and development libraries for `video_batches` during
image construction. A full run needs both. Selected runs install only the
requested providers. Core builds and distributed SDKs do not include them.
Both groups run offline. Rebuild a previously cached toolchain image without
`--skip-image-build` to pick up these dependencies. Outside the container,
pass `-DNEX_MODEL_TEST_PYTHON=/path/to/venv/bin/python` to CMake to use an
isolated model environment without changing the other tests.

The selected 17 groups cover frontend checking, typed reference evaluation,
checked float/byte runtimes, discovery/language-pack contracts and offline tool
accounting/collection/CTest metadata and compiled diagnostic explanations. They require Python3.10+, the configured
compiler and its selected native dependencies. They require no Node/npm, browser
installation, model inference, SDK packaging or device access. Collector controls
in this layer use a synthetic provider. Toolchain 0.250 adds the private managed
reference frontend/interpreter probe, including effect/ownership failures and
preserved 0.28/0.29 revision identities. It runs without Node and is built by
`nex_core_tests`, so hosted core CI executes the same new source semantics.
Earlier 11/12-group receipts below retain their original scopes.
Toolchain0.268 adds the no-Node `reference_tasks_development` group and its
source-build probe to core. Its21 source/control/resource scenarios exercise
the [private reference-task context](reference-tasks.md). The explicit core
policy grows from16 to17 groups; fixture/label and no-browser constraints stay
active. Native/TypeScript execution of reference-bearing tasks remains gated.
Toolchain0.269 adds seven owner-thread runtime scenarios to that same group;
the core still has17 groups. The extended `native_reference_tasks_development`
group compiles the shared AST corpus through MLIR/LLVM and executes independent
O0/O2 applications, including genuine IO and fatal cleanup. Ordinary CLI cell/task
execution and TypeScript integration remain gated.
The core build also compiles the shipped `examples/ffi/scoped_host.cpp` against
the current runtime. This build guard catches example/header ownership drift
before the full installed workflow; it adds no CTest group and does not execute
the foreign module in core. The existing `foreign_scope_native` group and the
installed SDK's `foreign-boundary` phase retain their execution checks. The
[focused repair receipt](evidence/sdk-scoped-example-0.266.0-2026-11-16.json)
records the real installed C11 module/C++20 example and NEX model agreement.

The existing core `discovery` group also loads the actual quick guide and checks
its advertised byte limit. This catches a packaged reference growing beyond the
CLI reader's6144-byte contract. The extended `llm_quick_reference` group retains
the actual sample's native/reference/strict-TypeScript agreement; no model-token
saving is inferred from a shorter sheet.

Toolchain 0.251 also includes the application-context lifecycle probe, making
the current core 14 groups. Native generated-code/executable agreement remains
an additional compiler/platform check.

Toolchain 0.254 adds the no-Node `value_retirement_runtime` group, built by
`nex_core_tests`. It runs separate bounded-stack processes for deep ordinary
values and closed-heap snapshots, shared graphs, host/file ownership and unwind;
see [the cleanup contract and concurrency limit](value-retirement.md).
Its [focused receipt](evidence/value-retirement-0.254.0-2026-11-16.json) includes
the old-runtime small/large-stack controls, nine passing post-change scenarios,
72 native and 38 TypeScript source comparisons and affected ownership checks.

Toolchain 0.255 adds the no-Node `value_owner_runtime` group and its hidden-symbol
module fixture. Atomic/weak ownership, synchronous nested cleanup and concurrent
bounded-stack graph retirement replace the former unique-owner decision. See
the [owner contract](value-owners.md); full SDK/platform qualification remains
a separate integration gate.

[0.251 native evidence](evidence/managed-reference-native-0.251.0-2026-11-16.json)
records 14 core groups in 23.84 s, eight affected groups in 39.85 s and a final
native/context recheck. Its 26 O0/O2 cases execute both matching host images and
separate applications with independently compiled runtime objects. The private
reference candidate still has no ordinary project/SDK publication or migration.

Toolchain 0.252 adds the extended/browser/platform `managed_heap_typescript`
group: strict TypeScript and actual Node graph traces agree with the C++ kernel,
with separate explicit-root checks. It runs outside the no-Node core and does
not qualify checked TypeScript reference-source lowering. Its
[focused receipt](evidence/managed-heap-typescript-0.252.0-2026-11-16.json)
keeps the trace inputs, runtime/tool hashes and actual group results.

Toolchain 0.253 adds `managed_references_typescript` outside core and shares its
source corpus with `managed_references_native`. The private source emitter has
expression/lexical/builder roots and owned return/error completions; successful
reference/TS executions compare graph counts as well as values/output. The
[0.253 receipt](evidence/managed-reference-typescript-0.253.0-2026-11-16.json)
records native O0/O2 matching images/standalone applications, strict executed
TypeScript, host results, API gates and original fixture failures. Ordinary
TypeScript expression/enum/contract regressions remain a separate affected set.

[0.250 focused evidence](evidence/managed-reference-source-0.250.0-2026-11-15.json)
records 13 core groups in 21.09 s, the candidate's 13 accepted/38 rejected
scenarios and eight affected groups in 80.87 s. Its cell/source coverage is the
private reference interpreter; native/TypeScript reference execution and a
matching complete SDK remain pending.

## Numeric releases

The `numeric_release` group checks numerical results, first failing operations,
borrowed reads, container aliases, custom hashes and task execution. On UNIX,
`mixed_numeric_release` runs a serial CTest comparison of freshly built NEX and
C++20 programs, including private storage, a stateful record stream and
the full `affine_f32` SDK call. It needs a local HTTP listener on loopback.
The optional `--jobs` flag on `bench_mixed_cpp.py` only parallelizes builds.
All compilers finish before the first timed run. Use `--interleave` to
shuffle the order of cases within each round. It preserves the paired
implementation order, arithmetic, inputs and checks. The default schedule
finishes each case before starting the next. The optional `--series 3`
runs three series on the same binaries. Each series starts with two
warmup pairs. The report pools all measured pairs into `samples_ns`,
records the total in `trials` and retains each series' medians in
`series_medians_ns`. A change of checksum or build fails the run. See
`mixed-numeric-release.json` in the build directory for raw times, hashes,
checksums and paired ratios. Shared CI requires correct outputs and records
three trials per case. Use [30 pairs on a quiet machine](nex-2.0.md#mixed-cpu)
to assess speed.

For the two mapping cases, `--file-root DIR` selects the same regular file
`DIR/true` for both implementations. The harness verifies the first 65,566
bytes independently, records their SHA-256 and checks both scan orders.
Linux requires a read-only filesystem or a file the OS guarantees cannot
change. Windows uses a read-only sharing reservation throughout each view.
Without this option macOS keeps the original system-file fixture. See
[portable inputs and trial counts](nex-2.0.md#повторение-смешанных-тестов).
For the Windows FFI case use a matching LLVM-MinGW C++ driver to build
the DLL, including the exported module entry point.

## Select a broader scope

Toolchain0.267 adds `ieee_numeric_runtime` outside core. Its fixed JDK fixture
and independent exact-rational model compare31,748 observations with the actual
binary32/binary64 C++ probe. Caller rounding/status, subnormals, FTZ and thread
environment checks run separately in that group. Core builds this probe and
executes a small coexistence check through `float_runtime_native`, retaining
16 core groups. These are [internal-kernel checks](ieee-numeric.md), not source
IEEE support or full SDK acceptance.

```sh
ctest --test-dir build --show-only=json-v1 > /new/registry.json
python3 tools/ctest_tiers.py --registry /new/registry.json --output /new/tiers.json
ctest --test-dir build -L '^browser$' --output-on-failure
ctest --test-dir build -L '^platform$' --output-on-failure
ctest --test-dir build -L '^sdk$' --output-on-failure
ctest --test-dir build -L '^scale$' --output-on-failure
```

| Label | Scope | Additional dependencies |
| --- | --- | --- |
| `core` | Explicit small compiler/tool baseline | Selected build and Python |
| `extended` | Other semantic and integration groups | Per-group contracts |
| `browser` | TypeScript/WebAssembly/browser integration and related source/descriptor checks | Execution groups use Node22.18+, TypeScript and locked web packages; production-browser checks also need their browser runtime |
| `platform` | Native runtime, loaders, files, network, debugger and OS/architecture integration | Selected native compiler/linker/SDK and the group's platform tools |
| `sdk` | Installed delivery, packages, archives, provider preparation and notices | Selected package/dependency cohort and required notices |
| `scale` | Stress/workload coverage or groups with a declared timeout of at least900 seconds | Per-group CPU/memory/time budgets |

Each group has exactly one base label (`core` or `extended`). Area labels overlap;
they are not a partition or a completion claim. Some browser-labelled groups only
inspect adapter/source contracts. CMake keeps existing platform conditions: a
catalogue entry for a Windows/Linux group does not enable it on another host.
CTest may add fixture setup/cleanup groups outside an area selection. The tier
inventory reports that closure using the existing [JUnit/fixture verifier](ctest-results.md).
Core rejects any added fixture group.

The earlier11-group core command passed in **12.36 seconds** on the development
Mac (one sequential CTest observation, toolchain0.165.0/language0.28). Its
selected PATH/NEX_NODE/NEX_TSC guard observed no Node/npm/npx/tsc requests, and
the complete318-group registry retained every earlier command and non-label
property. See the [scoped evidence](evidence/test-tiers-0.165.0-2026-11-11.json). This is a host observation, not a universal timing guarantee.
Other whole-layer wall times remain
unmeasured on the current source until the agreed full milestone. Inventory
reports declared timeout sums separately; those are upper budgets, not runtime
measurements. Historical timings retain their own source/hardware scope.

The later CI block added the extended `ci_ctest_receipts` group:319 groups were
registered on this Mac, with all318 earlier commands/properties preserved. Its
three methods execute small real CTest projects, including failure and skip
controls. The new receipt path also ran all11 real core groups in13.61s;
[local CI evidence](evidence/ci-workflows-0.165.0-2026-11-11.json) retains that
separate observation. It does not claim a GitHub or Linux container execution.

Toolchain0.166 added `diagnostic_catalogue` to core and the separate
`llm_quick_reference` integration group:322 groups were registered at that block.
One sequential12-group core workflow passed in20.78s, including receipt validation.
After correcting a JSON context-advice flag, the two affected new groups passed
again. The quick example compares reference/native Debug/Release, executes
TypeScript and passes the locked7.0.2 strict compiler. These are focused source
observations, not complete SDK or platform qualification.

Toolchain0.167 adds the `standard_library` group (323 registered on this Mac,
328 explicit catalogue entries including conditional groups). Its focused source
checks cover text/list/math semantics and the matching SDK consumption helper;
the latter does not qualify a whole SDK. Core remains12 groups, with one0.167
workflow observation of20.58s. The library guide reports copy complexity separately
from runtime benchmarks.

Toolchain 0.168 adds the extended/browser/platform `source_formatting` group:
324 groups registered on this Mac and 329 explicit catalogue entries including
conditional groups. Its seven methods passed in 15.104 s, including unchanged
graph rows/revision and reference/native Debug/Release/strict executed TypeScript.
The same source's 12 core groups passed in 29.03 s. These are single local
observations; no full layer, SDK or additional platform was qualified.
The [scoped receipt](evidence/source-formatting-0.168.0-2026-11-11.json)
pins the implementation, binary, original failure and later successful reports.

Toolchain 0.169 adds the extended/platform `cli_interface` group: 325 groups on
this Mac and 330 explicit catalogue entries including conditional groups. Its
six methods passed in 15.248 s, the affected formatter's seven methods in 9.310 s
and the unchanged 12-group core in 22.78 s. Bash 3.2.57/5.3.9 and zsh 5.9
callbacks executed; generated fish/PowerShell adapters have no execution claim.
The original failed attempt and later metadata refinements remain separate.
See the [CLI receipt](evidence/cli-interface-0.169.0-2026-11-11.json) for exact
source/binary identities, shell observations and limits.

Toolchain 0.170 adds `list_construction` (326 registered Mac groups, 331 explicit
catalogue entries). Eight constructor methods passed in 58.020 s, two additional
Result/task-budget methods in 45.076 s, six affected standard-library methods in
44.066 s and 12 core groups in 22.84 s. Reference/native Debug/Release and strict
executed TypeScript cover values/effects/suspension. Native profile reports show
balanced managed allocation/free counts after checked and task-budget exits.
The lexical-shadow regression has a retained failing witness and a passing fix.
Earlier test-driver/fixture errors remain separate; no whole platform/SDK claim
follows from this focused source block.

Toolchain 0.171 adds `text_construction` (327 registered Mac groups). Seven
constructor methods passed in 66.22 s on the final binary; the affected list and
standard-library groups passed in 110.93 s and 46.31 s, and the unchanged
12-group core in 22.81 s. Reference/native Debug/Release and strict executed
TypeScript cover count/map/filter/state forms, empty and 20,000-piece inputs,
generic references, effect order, typed source errors and finally, task
suspension, lexical-shadow hygiene and partial native cleanup. The compiled
language pack checked 3596 JSON values across 64 shared fields, and the new forms
are rejected by retired source languages. This is one focused source block, not a
full regression, installed-SDK or platform qualification.

Toolchain 0.172 adds `bytes_construction` (328 registered Mac groups). Seven
byte-constructor methods passed in 61.78 s; the affected text-constructor, list
and standard-library groups passed in 61.98 s, 112.95 s and 48.36 s, and the
unchanged 12-group core in 23.32 s. Reference/native
Debug/Release and strict executed TypeScript cover all four forms, empty and
20,000-octet inputs, generic references, effect order, typed errors and finally,
task suspension, lexical-shadow hygiene, `E_RANGE` for invalid octets and partial
native cleanup. The compiled language pack checked 3633 JSON values across 65

Toolchain 0.173 adds `docs_index` (329 registered Mac groups). The generated
index covers 174 documents and checks 1209 local links with zero missing targets;
eight current contracts and one deferred document are version-checked against
the compiler, and `STATUS.current.md` is regenerated/checked by the same test.

Toolchain 0.174 adds `backend_agreement` and `agreement_generator` (331 groups).
The 12-case corpus (8 valid, 2 rejected, 2 trap) passed in 55.00 s across the
reference interpreter, native Debug/Release and executed/strict TypeScript. The
generator reproduced three byte-identical corpora for one seed, rejected a
different seed's corpus identity and ran its generated programs in 15.55 s.
`docs_index` passed in 0.09 s and the unchanged 12-group core in 22.63 s. This is
a bounded semantic smoke matrix, not proof of language equivalence or full

Toolchain 0.175 adds `bench_command` (332 registered Mac groups). The command
builds one native executable, checks deterministic stdout and reports
min/median/mean/max process wall time, exit codes, stdout hash, build key, source
revision and host/CPU identity; an earlier `nex.bench/1` report supplies
`delta_seconds` and `ratio`. The command test passed in 3.86 s and the unchanged
12-group core in 23.60 s. Only runtime measurement is implemented; cold/warm/edit
build timing, cross-host normalization and statistical significance remain

Toolchain 0.176 adds `fix_command` (333 registered Mac groups). `E_NAME` and
`E_FIELD` diagnostics carry a unique checked `nex.fix/1` interval when a close
visible identifier exists; preview, apply, unavailable-fix and rollback paths
passed in 0.54 s, and the unchanged 12-group core in 23.94 s. Applying a fix
rechecks the whole file and restores the original bytes on rejection. Other
diagnostic families, multi-fix batches and editor protocols remain pending.

Toolchain 0.177 moves test targets and CTest registrations into
`cmake/Tests.cmake` and makes the top-level `VERSION` file the single toolchain
version source. `CMakeLists.txt` is 160 lines, `cmake/Tests.cmake` is 1639; the
registry remains 333 groups. A full all-target build succeeded, the focused
version/docs/agreement/bench/fix/sdk tests passed in 5.51 s and the unchanged
12-group core in 23.26 s. Test semantics, language 0.28 and canonical identities
are unchanged; further build-logic module splitting remains possible but is not

A local 0.177 macOS ARM64 Release smoke installed the current `bin/nex` and
`share/nex`, initialized/checked/tested/evaluated/ran a fresh application,
moved the SDK, created an 11 MB archive and restored it to a third path. The
installed runtime path followed each move and all app commands stayed green.
This is an install/move/archive/restore smoke, not the maintained `sdk_build.py`
sequence, full CTest, source-free/denied-read acceptance, live debugging or a
portable platform matrix.

Windows x86-64 also built the exact 0.178 source with LLVM/MLIR 22.1.8 and ran
the fresh app plus the map/set example natively (`containers-example-ok`,
`std::map::map_test`/`std::set::set_test` native). The Windows sysroot's
`include` junction was replaced by a copied directory before the toolchain was
accepted. Full Windows CTest, web, CUDA/NPU lowering and SDK qualification were
not run.

Toolchain 0.178 adds checked source `std/map.nex` and `std/set.nex`: immutable,
insertion-ordered, list-backed `Map<K,V>`/`Set<T>` with O(n) lookup/update.
`containers` passed its checker, reference/native and TypeScript paths in 7.43 s
on macOS; the pinned `standard_library` workflow passed in 44.90 s and the
unchanged 12-group core in 21.76 s. Descriptor hashes pin both sources. Hash/balanced-tree containers and
effect-polymorphic named signatures remain pending.

Toolchain 0.179 accepts LLVM/MLIR 22.1.x and 23.1.x plus OpenSSL 3 and 4. On
Fedora 45 x86-64 the exact `9bfba2a` source built with LLVM/MLIR 23.1.4 and
OpenSSL 4.0.3 without source patches: core 12/12 in 11.56 s, fresh app
check/test/native run and map/set containers all passed. macOS LLVM 22.1.8 /
OpenSSL 3.6.3 remains green. Full Linux CTest/SDK and GPU/NPU/web matrices
remain pending.

Toolchain 0.180 adds inferred effect parameters on named generic functions:
`fn f<T,U>(..., cb: fn(T)->U !{?E}) -> U !{?E}` infers `?E` from each callable
argument, unions repeated uses and requires the caller to declare the result.
`std/list.map/filter/fold` now accept `io` callbacks while pure callbacks keep
the empty set. The focused checker/reference/native/TypeScript test passed in
8.72 s. Function values, explicit effect witnesses and higher-rank effects
remain pending.

Toolchain 0.181 extends `?E` inference to function values when an expected
function type supplies the effect context; a bare effect-polymorphic reference
without that context is rejected. The focused checker/reference/native/
TypeScript test now covers both direct calls and `seq::map` function values and
passed in 9.08 s. Explicit effect witnesses, higher-rank effects and a
language-version migration remain pending.

Toolchain 0.182 accepts explicit effect witnesses after type arguments
(`seq::map<i64,i64>!{io}(...)`, including contextual function values). A witness
requires exactly one effect parameter and must match every callable argument;
mismatches are `E_EFFECT`. The focused checker/reference/native/TypeScript test
passed in 8.77 s. Higher-rank effects and a language-version migration remain
pending.

Toolchain 0.183 extends `?E` inference to the remaining `std/list` callback
helpers (`generate`, `any`, `all`, `find_index`, `sort_by`) and substitutes
effect parameters in cloned lambda bodies during generic instantiation, so
effectful merge/sort helpers type-check with concrete effects. The focused
checker/reference/native/TypeScript test passed in 10.34 s. Higher-rank effects
remain pending.

Toolchain 0.184 collects effect parameters from function types as well as the
outer effects set, so named generic functions can return `fn(T)->U !{?E}` and
instantiate it with the inferred set. Pure and `io` factory instances receive
distinct names; the focused checker/reference/native/TypeScript test passed in
11.09 s. Higher-rank effects and a language-version migration remain pending.

Toolchain 0.185 adds `nex emit --kind opencl` for the checked scalar subset
(i64/bool/unit, shared pure functions, checked arithmetic, assert/if/while).
Rows/columns kernels are source-only (`driver_initialized`/`device_executed`
false); the focused test compiles emitted OpenCL C with Clang's OpenCL frontend
and rejects f64 in 0.24 s (the standalone Clang syntax run took 1.39 s). Device dispatch and Mali/NPU hardware acceptance
remain pending.

The 0.185 OpenCL scalar kernel was also executed on CIX P1's physical
**Mali-G720-Immortalis r0p0** GPU under OpenCL 3.0 through an external host
harness: `(20,2)->42/error 0` and `(INT64_MAX,1)->0/error 1`, with
`CL_DEVICE_TYPE_GPU` selected and no CPU fallback. Source-only dispatch and full
SDK acceptance remain pending.

The 0.185 OpenCL scalar kernel also ran on RK3588's physical
**Mali-G610 r0p0** GPU under OpenCL 3.0: `(20,2)->42/error 0` and
`(INT64_MAX,1)->0/error 1`, with `CL_DEVICE_TYPE_GPU` and no CPU fallback.

Toolchain 0.186 replaces the scalar Wasm arithmetic stubs with real checked i64
add/sub/mul/neg/div/mod (including INT64_MIN/-1 overflow and division by zero)
in `runtime/wasm_runtime.c`. With LLVM 22.1 `wasm-ld`, the `wasm` and
`typed_scalar_wasm` suites now execute instead of skipping: `wasm` passed in
20.67 s and `typed_scalar_wasm` in 1.96 s, including overflow/assert/div-zero
agreement. Full Wasm/SDK/platform acceptance remains pending.

Toolchain 0.187 adds finite `f64` to the scalar Wasm ABI. The wrapper accepts
only finite JS numbers, checks non-finite results with `E_FLOAT`, and supports
f64 arguments/results. `wasm` passed in 17.87 s, `wasm_f64` in 0.84 s and
`typed_scalar_wasm` in 1.99 s under LLVM 22.1 `wasm-ld` plus Node. Full
Wasm/SDK/platform acceptance remains pending.

Toolchain 0.188 completes OpenCL scalar `f64`: `cl_khr_fp64` source, checked
non-finite status 7, finite input validation and f64 rows ABI. The kernel ran on
NVIDIA RTX 3090 OpenCL 3.0 (`42.0`, error 0; infinity input error 7); Mali
remains i64/bool because it has no fp64. The OpenCL focused suite passed in
0.24 s. Full device/SDK acceptance remains pending.

Toolchain 0.190 extends type-parameter defaults to generic functions. Calls may
omit trailing type arguments, inference fills defaults when a parameter is
otherwise unbound, and function values use defaults without an explicit
context. Non-trailing/unit defaults remain rejected. The focused
resolution/reference/native/TypeScript test passed in 5.35 s.

Toolchain 0.191 extends `nex fmt` to directory trees. It recursively checks or
writes `.nex` files, skips `.nex`/`.git`/`build`/`node_modules`/`dist`, symlinks
and non-NEX files, reports `nex.format-directory/1`, and rejects directory
preview or simultaneous check/write. The focused directory test passed in 0.24 s.
Width wrapping and editor requests remain pending.

Toolchain 0.192 adds LSP `textDocument/formatting` as a full-document edit
through `nex fmt`; the server advertises `documentFormattingProvider`, never
writes the source file and returns an empty edit list for formatted text.
`language_server` passed in 18.98 s.

Toolchain 0.193 adds LSP `textDocument/prepareRename` and
`textDocument/rename`; declaration and references produce a WorkspaceEdit,
invalid identifiers are rejected, and the physical file is untouched.
`language_server` passed in 19.05 s.

Toolchain 0.194 adds LSP declaration completion filtered by the identifier
prefix at the cursor; `language_server` passed in 19.38 s with completion items
for helper/main/Point.

Toolchain 0.195 extends LSP completion to local/parameter/field values with
name deduplication; `language_server` passed in 19.25 s.

Toolchain 0.196 adds `nex fmt --width N` for conservative wrapping of long
unquoted lines at commas; quoted/comment lines are unchanged and invalid widths
are rejected. `fmt_width` passed in 0.24 s.

Toolchain 0.197 filters LSP local/parameter completion to the enclosing
function and declarations before the cursor; `language_server` passed in
20.14 s.

Toolchain 0.198 adds struct-field completion after `.` using the checked
receiver type; `language_server` passed in 20.30 s.

Toolchain 0.199 adds `Enum::` case completion with LSP kind 20;
`language_server` passed in 20.36 s.

Toolchain 0.200 adds import-alias `h::` completion from checked imported
files; `language_server` passed in 20.38 s.

Toolchain 0.201 filters import-alias completion to public declarations and
supports direct module-name qualifiers; `language_server` passed in 20.54 s.

Toolchain 0.202 makes LSP value completion lexical-block aware: declarations
inside `if`/`while`/nested braces are hidden outside their block.
`language_server` passed in 19.99 s.

Toolchain 0.203 adds LSP signature help for checked function calls;
`language_server` passed in 20.40 s.

Toolchain 0.204 adds LSP workspace symbol search; `language_server` passed in
20.23 s.

Toolchain 0.205 adds LSP document highlights; `language_server` passed in
20.07 s.

Toolchain 0.206 adds LSP completion fallback for unparsed source;
`language_server` passed in 20.40 s.

Toolchain 0.207 adds LSP pull diagnostics; `language_server` passed in
20.99 s.

Toolchain 0.208 adds LSP folding ranges from brace blocks; `language_server`
passed in 21.40 s.

Toolchain 0.209 adds list-backed `std/queue.nex` and `std/stack.nex` with
`E_EMPTY` results. `stdlib_queue_stack` covers reference/native and optional
TypeScript in 5.81 s; the full standard-library pin/catalogue test passed in
45.18 s.

Toolchain 0.210 adds LSP selection ranges; `language_server` passed in
20.87 s.

Toolchain 0.211 adds LSP import document links; `language_server` passed in
21.04 s.

Toolchain 0.212 adds list-backed `std/deque.nex` with front/back push/pop and
`E_EMPTY`; `stdlib_deque` covers reference/native/TypeScript in 5.43 s.

Toolchain 0.213 adds LSP local-type inlay hints; `language_server` passed in
21.05 s.

Toolchain 0.214 adds ordered `std/priority_queue.nex` with `E_EMPTY`; the
focused priority-queue test covers reference/native/TypeScript.

Toolchain 0.215 adds `std/set.nex` union/intersection/difference;
`stdlib_set_ops` covers reference/native/TypeScript in 5.52 s and the standard
library pin/catalogue test passed in 39.99 s.

Toolchain 0.216 lets `nex doctor --toolchain FILE` report an explicit native
toolchain instead of rejecting the selector; invalid files return E_TOOLCHAIN.

Toolchain 0.217 lets the owned CUDA preparer pass an explicit `--toolchain`
file to `nex doctor` on Windows hosts.

Toolchain 0.217 prepared a native owned-CUDA provider on Windows with NVRTC
12.1/PTX compute_86 and an explicit toolchain. The physical context probe then
failed with `nested cleanup retained device memory`, so no CUDA hardware
acceptance is claimed.

Toolchain 0.218 fixes the owned-CUDA context probe's manual buffer bookkeeping:
it set `bytes` but not `allocationBytes`, so its destructor freed zero ledger bytes.

Toolchain 0.218's probe fix made the physical CUDA context probe pass on
RTX 3090: 3 contexts, 1 allocation, caller/reentry/rollback/cleanup checks.
The subsequent corpus then failed a source check (`expected std::device::Buffer,
found owned_cuda_codegen::Dispatch`), so physical kernel acceptance is still
pending.

Toolchain 0.219 fixes the CUDA corpus helper: the shared Metal `owned_output`
forced `map_raw` into `d::Buffer`, while CUDA's dispatch returns
`result<Dispatch>`. CUDA now builds its output via `apply` plus `upload_raw`.

Toolchain 0.220 passes an explicit `--toolchain` through the owned-CUDA
verifier's native corpus builds on Windows.

Toolchain 0.220 also corrected the CUDA `owned_output` helper for the
`result<Dispatch>` provider and passed an explicit toolchain to corpus builds.
On RTX 3090 the 15-case CUDA corpus completed with **24 physical GPU kernel
events**; context probe passed. Complete owned-CUDA acceptance remains false:
source-deleted replay/standalone, Compute Sanitizer, remaining roots and public
SDK delivery are still pending.

Toolchain 0.221 preserves `NEX_RESOURCE_DIR` through the CUDA memcheck harness
so generated applications can locate their checked runtime resources under
Compute Sanitizer.

Toolchain 0.221 then completed the Compute Sanitizer gate on RTX 3090:
15 native cases plus the three-context probe passed with actual GPU execution,
full leak checking, `task_budgets_changed: false`; all required summaries were
zero. Complete owned-CUDA acceptance remains false.

Toolchain 0.222 pins an explicit native toolchain in owned-CUDA delivery task
checks and passes a trusted toolchain catalogue through check/capture/replay.

Toolchain 0.222 also allows the CUDA delivery task to pin `toolchain` on both
build and observe checks and to pass a trusted toolchain catalog. On Windows the
task check and capture then passed; packaging stopped at missing provenance for
`libcrypto.dll.a`, so delivery acceptance remains pending.

Toolchain 0.223 completes the Windows CUDA delivery gate: source-deleted
capture/replay, relocated standalone package execution and actual GPU kernel
completions passed with the pinned explicit toolchain. The relocated standalone
ran with original project/resources/authority OS reads denied. Public compiler/
immutable SDK acceptance and other generated roots remain pending.

Physical CUDA f64 root: a prepared `transform(f64,f64)->f64` provider ran on
RTX 3090 with stdout 42, one kernel completion and a balanced trace ledger
(4 allocations/frees, 1 context, 1 kernel launch).

Physical CUDA bounded-list root: a prepared `transform(list<i64>)->list<i64>`
provider with capacity 32 ran on RTX 3090 with `[1,2,21] -> [2,4,42]`, one
kernel completion and a balanced trace ledger.

Physical CUDA bounded-bytes root: a prepared `transform(bytes)->bytes` provider
with capacity 256 ran on RTX 3090 with `[0,255,128,65] -> [255,0,127,190]`, one
kernel completion and a balanced trace ledger.

Physical CUDA dynamic-text root: a prepared `transform(str)->result<str>`
provider with text capacity 256 ran on RTX 3090 with `α🌍 -> 2:α🌍`, one kernel
completion and a balanced trace ledger.

Physical CUDA fixed-record/result root: a prepared `transform(Measurement)->
result<Count>` provider ran on RTX 3090 with `Measurement(42.75,true)` producing
`ok(Count(42,true))`, one kernel completion and a balanced trace ledger.

SDK build 0.223 was attempted with the maintained workflow: configure, build and
locked-web preparation passed; the full `source-tests` phase did not complete in
30 minutes and was stopped. No complete SDK acceptance is claimed.

Toolchain 0.224 passes the SDK workflow's configured `jobs` to the full
source-test runner instead of always using one worker.

Physical CUDA source-error Result path: `Measurement(42.75,false)` produced
the error-tagged result with code id 1 and message id 4 on RTX 3090, with one
kernel completion and a balanced ledger.

Physical CUDA zero-argument root: a prepared `transform()->i64` provider ran on
RTX 3090 with empty columns, output 42, one kernel completion and a balanced
trace ledger.

Locally installed SDK assembly: `cmake --install` produced `bin/nex` plus
resources; the installed compiler reported 0.224.0/0.28, ran a project
(`sdk-ok`), passed native tests and exposed all 9 standard-library modules.
Immutable/versioned SDK release and full SDK source-tests remain pending.

Installed-SDK acceptance now validates successfully after aligning the resource
executor's current 22 physical cases and including every standard-library source
in the SDK resource inventory. The 0.224 installed SDK passed all 41 required
phases, including browser, project build and the resource executor. This is a
local installed-chain acceptance; immutable/versioned release and full source
tests remain pending.

Relocatable SDK bundle: `sdk_bundle.py` assembled a macOS bundle from the
0.224 installed SDK after adding explicit LLD provenance. With `SDKROOT` set to
the host macOS SDK, the bundled compiler passed doctor, ran `bundle-ok` and
passed native tests. Full bundle acceptance/immutable release remain pending.

The relocatable macOS SDK bundle then passed the full 41-phase installed-chain
acceptance in 2744.66 s (network profile full, TCP IPv6 accepted). The run used
`SDKROOT`; `--forbid-source` was not used because the source worktree exists on
this host. Immutable/versioned release and full source-tests remain pending.

With the development worktree denied by `sandbox-exec`, the relocatable bundle
still passed doctor, ran `sandbox-ok` and passed native tests. This is a
source-read-denied relocation control; full immutable release remains pending.

SDK archive/restore: `sdk_archive.create` produced a 121 MiB immutable tar.gz
(3969 inventory files); checksum restore and a source-worktree-read-denied
sandbox both ran doctor/`restored-ok`/native tests successfully.

Toolchain 0.225 adds an owned OpenCL ctypes dispatch runner for checked scalar
i64/f64/bool kernels. On Apple M5 Max, i64 `20*2+1 -> 41` and division-by-zero
status 2 passed; f64 was skipped because the Apple OpenCL device could not
enqueue the fp64 kernel.

OpenCL dispatch on Mali hardware: the pre-emitted scalar kernel ran through
`tools/owned-opencl/run.py` on CIX Mali-G720 and RK3588 Mali-G610, both returning
41 with error 0 and no CPU fallback. Apple M5 Max passed i64/status-2; its fp64
enqueue is unsupported.

Physical CUDA formatting root: a prepared `render(Sample)->str` provider
formatted `Sample(1.25,"🌍",[0,255])` to the exact 45-byte JSON string on
RTX 3090, one kernel completion and a balanced ledger.

The relocatable bundle also passed the full 41-phase acceptance with
`--browser --live`: actual Vite browser build, LLDB/DAP live debugger, full
TCP/IPv6 and project build, in 2872.132 s. Immutable release and full
source-tests remain pending.

Versioned immutable release assembly with `tools/sdk_release.py` binds a
verified bundle archive, its bundle manifest, notices and a successful installed
acceptance report into a read-only `nex.sdk-release/1` directory with
`SHA256SUMS`. SDK 2.6 and later require the [memcheck phase](memcheck.md#release-acceptance)
on the packaged compiler and `--device-report FILE` for each accelerator host.
SDK 1.x also requires `--compatibility-report` for the same
candidate archive and bundle manifest. After creating the candidate bundle and
archive, run `tools/sdk_compatibility.py` with the published baseline record and
archive, plus `--candidate-bundle` and `--candidate-archive`, before running
`sdk_release.py`. The compatibility run restores pinned dependencies and
graph history in a clean directory on the candidate and checks the prior tests.
The 0.224 macOS release has browser/live evidence recorded.

Full CTest qualification (2026-11-12): `tools/ci/ctest.py --tier full --jobs 8`
passed all 346 registered groups in 2245.605 s when run with
`NEX_NODE`, `NEX_TSC` and `NEX_NPM_CACHE` set for the locked TypeScript corpus.
The opencl_dispatch group is included. Twelve newly exposed stale expectations
(CLI command set/completion, SDK executor count, SDK inventory scope, retained
0.26 web projection) were corrected; no language semantics changed.

Identity-preserving rename: `nex identities --kind rename` moves function
`node_ids` and nominal `declaration_ids` rows without changing IDs; the next
check reuses them. Function and type round trips, conflicts and stale-head
rejection are covered by `graph_identity_rename`.

Fedora x86_64 platform build: toolchain 0.226.0 configured and built with
clang 23.1.4, OpenSSL 4.0.3, SQLite 3.53.4 and Z3 5.3.2; doctor, a native run,
native tests and the 12-group core CTest passed. The extended non-browser subset
remains blocked by native fixture tests pinning LLVM/LLD 22.1.x and by
`task_file_stream_mixed`; Fedora ships LLVM22/LLD22 but no MLIR22. Building MLIR22 from
the 22.1.8 source against the distro LLVM22 headers also fails in TableGen
(`format_adapter`/`PHKindInfo` API mismatch), so a Fedora LLVM22 rebuild remains
unavailable. Fedora extended,
browser, SDK and packaging remain pending.

Full CTest qualification of 0.226.0 (including the new graph identity rename)
passed all 347 groups in 2578.127 s with the locked Node/TypeScript environment.
The prior 0.225 receipt covered 346 groups.

Source rename tool: `tools/nex_rename.py` selects function and type references
from the compiler's read-only `analyze --references` result, preserving unrelated
fields, lexical bindings and unreachable files. It applies UTF-8 byte ranges
across the checked project files, records the
graph identity move before the next check and verifies the ID survives. Dry runs,
cross-file references, type identity and error handling are covered by
`rename_source`. Import-alias mode rewrites `as ALIAS` plus `ALIAS::` references
without touching import paths, and the LSP prepare/rename handlers cover the same
file-local alias case. A qualified target with a new module also rewrites the
file's `module` declaration while preserving the node ID.
The installed SDK includes this helper at `share/nex/tools/nex_rename.py`;
pass its `bin/nex` through `--compiler` and the application root through `--project`.

Full CTest qualification of 0.228.0 passed all 348 groups in 2374.405 s,
including the source rename group.

Partial type lambdas (0.230.0): `Pair<i64,_>`, `Pair<_,str>` and `Pair<_,_>` are
accepted as constructor arguments and their holes are filled by the next
application. Trailing-argument
inference also derives a partial constructor for calls such as
`forward(Pair<i64,str>)`; ambiguous positions need an explicit lambda.
Reference/native execution, tests and the descriptor features are covered by
`type_lambdas` under explicit language 0.29; a 0.28 project rejects partial
lambdas with `E_LANGUAGE_VERSION`. Higher-order kind signatures (`F<_<_>>`,
`H<F<_<_>>,G<_>>`) and the rejection of value-only constructors for higher-order
slots are covered by `higher_kinds`.

Full CTest qualification of 0.231.0 passed all 349 groups in 2690.715 s,
including the type-lambda inference group.

Full CTest qualification of 0.233.0 passed all 349 groups in 2589.81 s,
including cross-module source rename.

Full CTest qualification of 0.234.0 passed all 350 groups in 2493.963 s,
including higher-order kind signatures. Higher-order depth checks are limited to
non-zero slot kinds to keep ordinary monomorphization cheap.

Cross-compiler/platform matrix 0.234.0: Astra Linux 1.7 (glibc2.28, Clang
22.1.8), Fedora 45 (Clang 23.1.4) and Windows 11 x86-64 (LLVM-MinGW Clang
22.1.8) each built the current source and passed the 12-group core CTest,
native run and tests. Windows core fixtures need `PYTHONUTF8=1` and
`CMAKE_GENERATOR=Ninja`. The current OpenCL kernel also dispatched on CIX
Mali-G720 and RK3588 Mali-G610 (41/error 0, no CPU fallback). Only macOS has a
full 350-group receipt.

SDK workflow 0.234: configure, build, locked-web, full source-tests and install
passed; the full tier ran 342 selected groups in 3997.5 s. The automated
distribution phase failed because its `deny_read` list did not cover the
installed SDK and copied host sources. Re-running the macOS distribution with
explicit roots (`/opt/homebrew`, `/opt/local`, the source checkout) completed:
renamed and restored 41-phase browser acceptances passed, negative read/write
probes were denied, and the relocatable archive was produced with SHA-256
`00a8ef1d...640892f9` (3987 inventory files, 124,113,900 bytes, 6042 s). No
signed/public release is claimed.

Application HTML/CSS/assets: `nex web` copies a project's `web/index.html`
(262144 bytes) over the generated document when present. `nex web` copies a project's `web/app.css` over the
default `src/app.css` and `web/public/` into the generated `public/` tree,
including both in file hashes. Limits: CSS 262144 bytes; assets 256 files,
1 MiB each, 4 MiB total. Covered by the `web` test.

Full CTest qualification of 0.235.0 passed all 350 groups in 2522.547 s,
including application-specific CSS generation.

Full CTest qualification of 0.237.0 passed all 350 groups in 2528.363 s,
including the language 0.29 opt-in gate.

Full CTest qualification of 0.238.0 passed all 351 groups in 2311.469 s,
including explicit 0.29 migration.

Project builds select the source language from `nex.json`: a 0.28 project under
the 0.29-capable compiler still builds as 0.28, while a 0.29 project builds as
0.29. Covered by `source_exceptions_projects` and the explicit 0.29 project
plan receipt.

Full CTest 0.240.0 passed all 351 groups in 2525.389 s. Project/task builds
now select 0.28/0.29 from the manifest while retaining the explicit-language
path for internal 0.18–0.27 project probes; ordinary CLI still refuses old
projects until migration.

Browser components: a project `web/components.tsx` (262144 bytes) replaces
`src/components.tsx`; the renderer resolves unknown view tags through its
exported `components` map. Covered by the `web` test.

Full CTest 0.242.0 passed all 351 groups in 2493.353 s, including
application-provided browser components and the refreshed 0.26 web golden.

Cross-compiler/platform matrix 0.242.0: Astra Linux 1.7 (glibc2.28,
Clang 22.1.8), Fedora 45 (Clang 23.1.4) and Windows 11 x86-64 (LLVM-MinGW
Clang 22.1.8) each built the current source, passed the 12-group core CTest and
ran `examples/arithmetic.nex` (55/3628800). Windows needs the explicit
toolchain JSON, `PYTHONUTF8=1` and `CMAKE_GENERATOR=Ninja`; macOS retains the
full 351-group receipt.

Explicit 0.29 provider sources: DNS, HTTP, HTTP-stream and TCP preparation now
accept language0.29 as an explicit project language. Default provider runs
remain 0.28. A 0.28 `nex.json` under a 0.29-capable compiler keeps loading as
0.28 instead of falling back to the compiler default.

Full CTest 0.243.0 passed all 351 groups in 2656.545 s, including explicit
0.29 provider source acceptance.

Owned Metal 0.243.0 on Apple M5 Max: 15 hardware scenarios, 12 reply faults,
log isolation and 27+1 source checks passed.

Immutable SDK 0.243.0: relocatable macOS bundle accepted end-to-end (41 phases,
browser builds, full network), release record `docs/releases/0.243.0.json`.

Mobile iOS 0.243.0: generated project, Xcode simulator build, install/launch and
actual UI screenshot passed; Android/device signing remain pending.

Mobile Android 0.243.0: generated project, JDK21/API36 `assembleDebug`, APK
install/launch on Android 16 arm64 emulator and actual UI screenshot passed.

Android mobile interaction 0.243.0: adb input added a task (1→2 active) and
marked it complete (2→1 active, struck-through state).

Cross-compiler/platform matrix 0.243.0: Astra Linux 1.7 (glibc2.28, Clang
22.1.8), Fedora 45 (Clang 23.1.4) and Windows 11 x86-64 (LLVM-MinGW Clang
22.1.8) each built the current source, passed core 12/12 and ran
`examples/arithmetic.nex` (55/3628800).

Full CTest of the current 0.243.0 tree passed all 351 groups in 2612.210 s,
including the current status/docs, desktop experiment and probe changes.

Desktop macOS bundle 0.244.0: embedded web resources served through `nex://app/`
render the actual NEX Tasks UI without an external server. URL policy covers the
desktop origin.

Full CTest 0.244.0 passed all 351 groups in 2529.157 s, including the
standalone desktop bundle URL policy and refreshed 0.26 web golden.

Android signed release 0.244.0: assembleRelease + zipalign + apksigner, verified
certificate, install/launch of the signed APK with actual UI.

Desktop macOS signing 0.244.0: ad-hoc codesign verification and zipped stand-alone
app passed; spctl correctly rejects it without Developer ID/notarization.

Desktop macOS interaction 0.244.0: the standalone WKWebView app adds
`DesktopNEX` through the live input/button path (1→2 active).

Mobile iOS interaction 0.244.0: test-driver input adds `iOSNEX` in the live
simulator UI (1→2 active).

iOS Release configuration 0.244.0: Xcode Release simulator build,
install/launch and actual UI passed.

Immutable SDK 0.244.0: relocatable macOS bundle accepted end-to-end (41 phases,
browser builds, full network), release record `docs/releases/0.244.0.json`.

Full CTest 0.245.0 passed all 351 groups in 2631.307 s, including the
0.29 new-project default and legacy 0.28 project paths.

CIX NPU 0.245 tree: current experiments/cix-p1 source, retained 0.165 compiler
(language 0.28), 9 Mali-G720 GPU + 6 Zhouyi NPU calls, no CPU fallback.

RK3588 NPU 0.245 tree: current experiments/rk3588 source, retained 0.185
compiler, 3 actual RKNPU calls via eval, CPU fallback disabled.

CIX current 0.245.0 compiler: built natively on CIX, eval/run/test passed with
12 Mali-G720 GPU + 8 Zhouyi NPU calls, CPU fallback disabled.

CIX current 0.245.0: native build, core 12/12, 12 Mali-G720 GPU + 8 Zhouyi NPU
calls with CPU fallback disabled.

Cross-compiler/platform matrix 0.245.0: Astra Linux 1.7 (glibc2.28, Clang
22.1.8), Fedora 45 (Clang 23.1.4) and Windows 11 x86-64 (LLVM-MinGW Clang
22.1.8) built the current source, passed core 12/12 and ran
`examples/arithmetic.nex`.

RK3588 current 0.245.0: source built natively, eval passed with 6 actual RKNPU
calls; language.cpp builds RTTI-free for retained static LLVM22 archives.

RK3588 current 0.245.0: JSON formatter isolated in an RTTI-free TU so the
retained static LLVM22 archive links; eval passed with 6 RKNPU calls.

Full CTest after the RTTI-free JSON formatter split passed all 351 groups in
2751.835 s; the earlier RTTI-wide language.cpp experiment was discarded because
it broke exception handling and is not committed.

RK3588 current 0.245.0: eval 6 RKNPU calls and native run/test pass with an
explicit GCC-install-dir wrapper for the retained clang++.

Owned Metal 0.245.0 on Apple M5 Max: 15 hardware scenarios, 12 reply faults and
log isolation passed with the current compiler.

Curated extended subset 0.245.0: Astra (6), Fedora (6, excluding the absent
LLVM22 wasm-ld case) and Windows (7, with NEX_DEFAULT_TOOLCHAIN) passed
type_lambdas, higher_kinds, generics, traits, migration and fmt cases.

Immutable SDK 0.245.0: relocatable macOS bundle accepted end-to-end (41 phases,
browser builds, full network), release record `docs/releases/0.245.0.json`.

Current 0.245 source after the JSON split: Astra, Fedora and Windows each
rebuilt from the same tree and passed core 12/12; Windows used the configured
default toolchain.

Apple CoreML/ANE 0.245.0: compute plan preferred MLNeuralEngineComputeDevice;
CPU_AND_NE ReLU prediction passed. Device experiment only, not a NEX provider.

Full CTest 0.246.0 after the init build manifest: 351/351 in 2640.139 s.

Toolchain 0.246.0 on Astra/Fedora/Windows: all three rebuilt, core 12/12;
Windows native run passed with NEX_DEFAULT_TOOLCHAIN.

Immutable SDK 0.246.0: accepted end-to-end (41 phases, browser builds, full
network); release record `docs/releases/0.246.0.json`.

nex init build manifest 0.246: Astra and Windows both scaffolded and produced a
project plan.

Post-0.246 fixes: full CTest 351/351 after rename rollback/binding fixes and
distinct effect-parameter specializations.

## Maintain the catalogue

[cmake/test-tiers.json](../cmake/test-tiers.json) explicitly classifies all known
groups, including conditional platform groups. New groups must be added there;
configuration fails when a registered test lacks an entry. Keep core small and
review commands/helpers before adding a dependency to it. The
[`test_tiers` control](../tests/test_tiers.py) checks actual `ctest -L` selection,
metadata, fixture closure and rejection of an unclassified new group.

```sh
python3 tools/ctest_tiers.py --check-policy
```

Labels change selection metadata. Existing commands, timeouts, skip rules,
resource locks and fixture relationships retain their contracts. At the final
milestone, run the complete suite with the required web/tool dependencies and
verify its actual JUnit against the complete registry.
