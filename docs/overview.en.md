# Why NEX exists

[Русский](overview.ru.md) · [Start here](getting-started.en.md)

NEX means **Neural Execution Language**. The project explores a practical question:
how can a person and a language model express, change and verify a large program
with less repeated context, while keeping execution efficient and behavior precise?
The goal is maximum exact meaning per necessary token, high performance and safe
execution.

New projects created by **SDK 1.0.0** select
source language **0.30**. Existing projects can select 0.28, 0.29 or 0.30. The compiler fallback
is 0.28. Each released SDK identifies its compiler, host and acceptance results.
[SDK 1.0.0 for four hosts](https://github.com/sae-ru/NEX/releases/tag/v1.0.0) · [Platform status](../README.md#development-status) · [1.x compatibility terms](compatibility.md#compatibility-target-for-10)

## The principle

The common unit of work is a checked program with explicit dependencies and
history. Readable `.nex` source is parsed and checked. The semantic graph records
functions, types, operations and revisions. Persistent IDs identify objects in
one store; content hashes identify canonical checked content. Guarded changes can reject stale
context instead of silently overwriting another revision.

A model can ask `nex describe --field project_languages --json` which source
versions the SDK supports. In a fresh project,
`nex context src/main.nex --kind brief --symbol app::main --json` reads the entry
function and its immediate dependencies.
The model can then change the function and run the relevant tests. The graph is useful to people too:
changes, debugger views, profiles and captured builds can refer to exact source
and build identities.

MLIR/LLVM generates native code. A separate TypeScript backend supports browser
workflows, and a narrow scalar adapter emits Wasm. Programs run without a model
service. NEX has its own semantics; the compiler does not translate source to
C++ as an execution fallback.

```mermaid
flowchart LR
    A["Human / LLM"] --> B[".nex source"]
    B --> C["Types, effects, realms"]
    C --> D["Checked program + versioned graph"]
    D --> E["MLIR / LLVM: native code"]
    D --> F["TypeScript: browser"]
    D --> G["Scalar Wasm adapter"]
    D --> H["Experimental scalar Metal source"]
```

## The language

Functions have explicit parameter/result types. The core includes checked `i64`,
finite `f64`, strict UTF-8 strings with Unicode-scalar operations, bytes,
immutable collections and aggregates, enums and exhaustive matching, generics,
traits and snapshot closures. `var` permits rebinding; aggregate aliases do not
become arbitrary mutable pointers.

Source 0.30 adds `cell<T>` for state shared through explicit references.
Reading or writing the cell requires the `state` effect. [Source reference rules](references030.md)

Other effects include `io`, `db`, `fs`, `ffi`, `task` and `throw`. Realms separate
client, server and shared code. An effect declaration describes a permitted kind
of operation; filesystem/device authority still requires actual operator grants.
Browser output includes reachable client/shared code under the checked boundary.

Ordinary expected failures can use `result<T>` and `?`. Since language 0.27, NEX supports
owned typed `throw(value)`, ordered typed/legacy catches, filters and `finally`,
including task suspension. Checked traps, cancellation and execution limits are
separate outcomes. They do not become catchable source errors; user finalizers
are skipped on those fatal outcomes while runtime-owned cleanup remains required.

Structured tasks have bounded scopes, futures, channels, deadlines and ownership
rules. `parallel_map` uses bounded joined CPU threads in its native scope;
reference and TypeScript evaluation are sequential semantic oracles. Long browser
work can use the separately checked Worker adapter. These execution models have
separate contracts, discoverable from the selected compiler.

`nex.build.json` describes project components and static/dynamic edges. Static
component linkage does not imply an executable with no system dependencies.
Native HTTP/API and browser adapters share checked models. Opaque resources and
FFI providers retain explicit lifetimes, ABI versions and trust boundaries.

## Measurements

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
[Method and results by run](../experiments/quality/codex-board-languages/README.md) · [Codex token counts and patches](../experiments/quality/codex-board-languages/results.json)

### Other measurements

A [historical checked-core observation](evidence/checked-core-0.134.4-current.json)
used toolchain 0.134.4 / language 0.24, one checked-integer recurrence, 100 million
steps per invocation and five repetitions. Median wall seconds were:

| Host | NEX | Checked C++ | CPython |
|---|---:|---:|---:|
| macOS ARM64 | 0.316214 | 0.314782 | 10.270906 |
| Linux ARM64 VM | 0.361694 | 0.308447 | 8.527467 |

The host was not isolated. The C++ comparison does not implement NEX task
cancellation/limit machinery. These observations are scoped to one algorithm
and older versions; they are not current-toolchain benchmarks or universal language
comparisons. The Linux observation missed that experiment's 90% C++ throughput goal.

A separate [0.96 build-cache experiment](evidence/native-scale-0.96.0.json) used
100 modules and 10,000 declared functions, 9,900 reachable. Cold, unchanged and
single-function-edit builds compiled 9,900, 0 and 1 functions respectively. Observed
latencies were 585.43 s, 25.48 s and 84.38 s on one Mac with a compiler observer.
That demonstrates reuse in the recorded corpus, not model-token savings.

In the first local Qwen3.8 27B study on ten tasks, 4 of 20 NEX attempts passed, compared with 14 of 20 for C++ and 20 of 20 for Python. Token totals including failed attempts were 821,214, 254,634 and 212,556 respectively. [11 November Qwen report](llm-cost-qwen38-27b-2026-11-11.en.md) · [Quality protocol](quality.md)

In the follow-up on SDK 0.280.1, 6 of 20 NEX attempts passed, compared with 18 of 20 for C++ and 20 of 20 for Python. NEX used at least 890,724 tokens. Two calls returned no usage data. The C++ total was 278,472 and the Python total was 128,922. The model runtime, NEX language version and reference materials changed between studies. [17 November Qwen report](llm-cost-qwen38-27b-2026-11-17.en.md)

Codex repaired the same warehouse invoice defect three times per language.
All nine changes passed the same acceptance scenarios. Mean time through
acceptance was 25.69 s for NEX, 20.89 s for C++20 and 19.89 s for Python.
NEX averaged 71,809 tokens per accepted fix, including 56,448 cached input
tokens. These measurements cover one defect on one Mac.
[Per-language times, cached input and total tokens](codex-billing-languages-2026-11-23.ru.md)

In a separate trial on three NEX defects, Codex repaired each defect twice per
mode. All 12 fixes passed. Adding a short function excerpt to the failure
report reduced total input plus output from 396,127 to 344,777 tokens across
six fixes per mode (13.0%). Those totals count cache reads once. Mean time
per accepted fix was 24.12 s with the usual diagnostic and 24.16 s with the
excerpt. [Trial results and cache counts](https://github.com/sae-ru/NEX/blob/7e69d88e4295fe714997751283be70ba510ee582/docs/evidence/test-repair-context-cost-2026-11-23.json)

The [0.162 SDK measurement](releases/0.162.0.json) repeats the checked recurrence
for 100 million steps and five samples per language. Median wall times on this
Mac were 0.295775 s for NEX, 0.278295 s for checked C++ and 7.366667 s for Python.
The host was not isolated; this is one workload. Its recorded 100-module,
10,000-declaration workflow also confirmed actual LLVM calls of 9900/0/1 for
cold/unchanged/single-function-edit builds. Neither result measures LLM savings.

A [separate 0.162.2 repetition](evidence/macos-sdk-0.162.2-2026-11-08.json) measured
0.293156 s NEX, 0.274216 s checked C++ and 7.325599 s Python medians using 15 new
samples. Its 100-module workflow again made 9900/0/1 actual LLVM calls. The same
one-workload and unisolated-host limits apply.

## Hardware and delivery

Development 0.165 adds [checked scalar Metal emission](gpu-codegen.md). Its
installed owned-provider tools passed [15 reference/native pairs and 24 physical
Metal kernels](evidence/macos-installed-public-Metal-tools-0.165.0-2026-11-10.json)
on Apple M5 Max. These ordinary-installation checks do not accept the matching
immutable SDK. GPU operation stepping/profiling and broader types/backends remain
pending.

On Windows, [snapshot `2172b35`](evidence/windows-latest-build-CUDA-0.165.0-2026-11-10.json)
passed all targets, eleven selected groups, 35 physical CUDA cases and 36 Compute
Sanitizer cases on RTX 3090. The [CIX `979ef54` record](evidence/cix-current-source-GPU-NPU-0.165.0-2026-11-10.json)
reports 36 GPU and 26 NPU calls, with ZhouyiExecutionProvider and CPU fallback
disabled for NPU. Each uses its own pinned ordinary development installation;
complete source and portable SDK qualification remain separate.

The earlier [0.162 SDK record](releases/0.162.0.json) retains its 300 source groups,
moved/restored workflows, browser and OpenCL scope. See the
[platform table](../README.md#development-status) for subsequent measurements
and the [installation guide](getting-started.en.md) for Windows and Linux archives.
The roadmap also covers Apple NPU, additional GPU/NPU operations, mobile and
desktop interfaces, algebraic effects, networking and database integrations,
project conversion and NEX Studio. [Development plan](../PLAN.md)

Read the [normative specification](language.md), [grammar](grammar.ebnf),
[architecture](architecture.md) and [model-independent workflow](../llm/LEARNING.md).
Use the actual compiler to distinguish implemented support from proposals.

The public compiler also emits CUDA C++20 through `nex emit --kind cuda`.
Its checked subset includes finite f64, fixed records/enums/Results, `as_i64`,
bounded immutable lists/bytes, explicit dynamic UTF-8, source/loop contracts and nested guarded matches; the generated record binds source maps and reachable hashes to
the selected compiler/revision. CUDA provider preparation uses this compiler
directly. Device authority, physical execution and SDK qualification remain
explicit, separate steps. See [the GPU guide](gpu-codegen.md#cuda-source-emission).
