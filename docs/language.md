# NEX language specification

SDK 2.5 adds server-only `std/http` operations for [cooperative request
cancellation](server.md#cooperative-cancellation-between-requests).
These are ordinary calls with the `io` effect in language 0.30. They return
`E_HTTP_CONTEXT` outside an opted-in native API request, including in the
reference interpreter. Browser code cannot import server capabilities into
a client call chain. No new source production or graph migration is required.

The compiler in `main` uses source language 0.30 for ordinary projects, including
those without a declared version. The grammar below provides the shared syntax.
The 0.29 additions are inherited by 0.30 along with its reference grammar.
Archived graph revisions retain their original language and can be inspected
or migrated explicitly to 0.30.
[Grammar](grammar.ebnf) · [Source version selection](compatibility.md#physical-projects-and-libraries) · [0.30 references and migration](references030.md) · [1.x compatibility](compatibility.md)

The compiler supports logical debugging and pinned-workload
profiling of owner-thread tasks in standalone 0.30 HTTP servers. Each request
retains its own heap and existing limits. These tools add no source syntax,
graph format or runtime ABI. See [server debugging](server-debugging.md#owner-thread-http-tasks-in-030)
and [workload profiling](reference-task-profiling.md#http-workloads-with-reference-tasks).

Toolchain0.280.1 preserves native owner-thread task deadline/cancellation outcomes
at reference-context acquisition. This runtime correction adds no source syntax,
language version, graph migration or runtime ABI.

## Fixed widths and arrays in the 2.0 development SDK

Use the 2.0 compiler with source language 0.30 for the following extensions.
Existing programs keep their default literal types and wire format.

```nex
struct Reading<T> { id: i32; tag: u8; samples: Array<T,5>; }
fn scale(x: f32) -> f32 { return x * 0.5; }
fn values() -> Array<i32,257> {
  return list(257, fn(i:i64) -> i32 { return i32(i); });
}
```

- `i32` ranges from −2³¹ through 2³¹−1 and `u8` from 0 through 255. Checked
  integer arithmetic and narrowing trap with `E_OVERFLOW` instead of wrapping.
- `f32` stores a finite binary32 value. Each operation rounds separately to the
  nearest representable value with ties to even and normalizes zero. A result
  outside this range traps with `E_FLOAT_RANGE`. Division by zero retains
  `E_DIV_ZERO`.
- Literals take their width from the expected type. An out-of-range literal
  gives `E_RANGE`. Use `i32(x)`, `u8(x)`, `i64(x)`, `f32(x)` or `f64(x)` to
  change width within a numeric family. Use `as_f64(i64(x))` or
  `unwrap(as_i64(f64(x)))` to cross families. Operands must have equal types.
- The length in `Array<T,N>` is a nonnegative decimal literal in the i64
  range. It participates in type identity and generic inference. Empty arrays,
  arrays of records and nested arrays are allowed. Construction uses an exact
  literal or `list(N, generator)` with the same literal length. Ordinary
  list construction and execution limits still apply. A runtime count or
  different length is rejected. Indexing, `len`, iteration and immutable
  `set` preserve the length. `push` and concatenation are rejected.
- At a JSON or foreign boundary widen narrow scalars explicitly and convert
  a fixed array to a supported list or packed bytes. The existing scalar
  calling convention is retained at runtime boundaries. Fixed length alone
  gives no C layout or inline storage guarantee for a field.

See [the executable example](../examples/widths.nex) and
[mutable collections for user types](dense.md#mutable-collections).
Use [`std/dense.nex`](dense.md) for an explicit packed layout.

`Array2<T>`, `Array3<T>`, `Array4<T>` and `Span<T>` use the existing
generic record rules. A span retains its immutable source. Mutable vectors,
integer tables, double-ended queues and arenas in [storage](dense.md#owned-storage)
carry one invocation-owned cell and require `!{state}`. A successful freeze
transfers storage to an immutable byte value and closes every alias. Only
qualified SDK implementations can use their private primitives.

## Source extensions for 0.30

Query `nex describe --field source_syntax --json` on the selected compiler.
The [transfer example](../examples/source-syntax/main.nex) uses type inference,
named fields, immutable updates, iteration and source contracts together.
Earlier SDKs without this field can still read the older syntax. The new
forms lower to existing checked operations before execution. They introduce
no new graph format, task ABI, reserved words or implicit effect grants.

# Owner-thread storage — development0.280.0

Source0.30 native/reference task graphs accept blocking server `db` operations
on the invocation owner thread, preserving the HTTP transaction and existing
CLI storage configuration. Such native graphs select ABI8 even without cells.
There is no new syntax/version or asynchronous database executor. Read
[the storage task contract](task-storage.md).

Toolchain0.279 adds native profiling for030 reference tasks and source-backed
static/shared/mixed providers. Profile record19/plan19 retain execution ABI8;
source grammar, versions, canonical graph history and C ABI1 are unchanged.
See [reference task profiling](reference-task-profiling.md).

Toolchain0.278 adds [reference provider debugging](reference-provider-debugging.md)
through distinct record18/plan18 tooling metadata. It preserves source syntax,
selected versions, canonical history and execution ABI8.

Toolchain0.277 adds [source-only native reference task debugging](reference-task-debugging.md)
and version-aware debug parsing. No source syntax, source version, canonical graph
format or public runtime ABI changes. Inspection is copied diagnostic data.

Toolchain0.276 adds [persistent native host task sessions](native-task-sessions.md)
with an application-owned heap and per-invocation limits. This matching-runtime
C++ boundary adds no source production, source version, graph identity or ABI.

Toolchain0.275 [native reference task providers](reference-task-providers.md)
add an explicit connected ABI8 build cohort, without new source productions,
source versions or graph migration.

Toolchain0.274 adds ordinary [sequence/queue/stack/heap libraries](sequence-containers.md)
with immutable sharing. Retained list-container layouts and checked arithmetic
remain unchanged. No source grammar/version, graph format or runtime ABI changes.

Toolchain0.273 adds ordinary [hash container libraries](hash-containers.md)
using existing recursive values, generics and callable snapshots. It adds no
source production, source version, graph format or runtime ABI.

Toolchain0.272 adds [persistent browser application contexts](persistent-ui.md)
for030 entries with cells or tasks. Serialized source invocations share one
application heap; events/views/commands cross a copied immutable wire boundary.
The adapter adds no source syntax/version, canonical identity or ABI change.
Native persistent task-provider contexts and parallel transfer remain pending.

Toolchain0.271 enables ordinary checked030 owner-thread reference tasks through
`eval`, native debug/release applications and HTTP handlers, and asynchronous
TypeScript wire-value entries. Public native task ABI8 and TypeScript map4 are
distinct from retained ABI7, private030 task descriptors and synchronous map3.
No source production, source version, canonical format or graph history changes.
`parallel_map` in a reference execution graph, provider images, logical task
reference debug/profile remain pending. Browser UI contexts have their separate
0.272 adapter contract. Read
[the owned task contract](reference-tasks.md).

Toolchain0.270 adds a private [TypeScript cell/task emitter](reference-tasks.md)
with explicit per-job roots on one invocation heap. Its asynchronous execution
retains checked source identity in a private map and does not enable ordinary
CLI cell/task execution. Syntax, selected languages and public ABIs are unchanged.

Toolchain0.269 adds a private [native cell/task emitter](reference-tasks.md)
with owner-thread continuations and a distinct unarchived descriptor cohort.
It changes no syntax, source version, canonical format or public task ABI7.
Normal CLI reference/task execution remains gated pending backend integration.

Toolchain0.268 accepts source0.30 task callbacks declaring `state` when their
caller declares it. Normal reference/task execution remains `E_CELL_CONCURRENCY`;
the [private C++ reference-task entry](reference-tasks.md) provides an independent
development oracle. This adds no syntax, public source version or archive format.

Toolchain0.267's internal [IEEE numeric kernel](ieee-numeric.md) adds no source
type, operator, literal or grammar production. Source f64 remains the finite,
zero-normalized domain specified below. Discover `ieee_numeric_kernel` for its
explicitly pending source/backend/wire/debugger/ABI/migration integration.

Toolchain0.265 adds ordinary project selection of [language0.30](references030.md),
including the [reference grammar](references030.ebnf), `cell<T>` and `state`.
`nex init` and the compiler default select 0.30. Retained 0.28 and 0.29 graphs keep their original interpretation.
Use explicit guarded migration to0.30 for an existing graph. Task acceptance
protocol0.28, task ABI7 and public C ABI1 are independent and unchanged.

Toolchain0.264 connects sequential030 references to [native HTTP request contexts](reference-http.md).
It adds no source production or version transition; ordinary028/029 selection,
task ABI7 and the public C ABI remain unchanged.

Toolchain0.263 develops code-only [native reference libraries](reference-library-abi.md)
sharing one030 application/host context. Syntax, canonical identities, ordinary
028/029 selection, task ABI7 and public C ABI1 remain unchanged.

Toolchain0.262 develops [versioned030 reference graphs](references030.md) through
explicit C++ source/archive/backend APIs. Ordinary CLI versions/defaults remain
028/029; the030 grammar and history migration have separate development scope.

Toolchain0.261 adds a private [TypeScript value-entry boundary](managed-reference-value-exports.md).
It adds no public type, effect, grammar production or source-version migration.

Toolchain0.260 adds private [resource-owning reference graphs](managed-reference-owned-payloads.md)
without promoting a public reference type or changing language0.28/0.29.

This specification describes 0.30 and identifies historical additions by version.
Discover the selected compiler with `nex describe --kind index --json`; retained
SDKs may expose an earlier language. Toolchain and language versions are distinct.
Current compiler/SDK/platform acceptance is reported separately from implemented
source semantics. Future capabilities are in PLAN.md.

Language028 uses checked program format `nex.program/16`. Retained027 keeps
`nex.program/15` and its parser, revisions, local IDs and graph history. New
`nex init` projects select `language: "0.30"` explicitly; retained 0.28 projects
declare `language: "0.28"` in nex.json. The current compiler default is 0.30. Updating a project's version field
alone does not migrate an existing graph; use the [explicit migration](source-contract-migration.md).
Snapshots copy graph data without granting a language upgrade. Historical scoped
milestones are preserved in [language-history.md](language-history.md).

Native/reference/TypeScript support the source-error rules below. Pure scalar
Wasm has a narrower i64/bool/unit contract; reachable source errors, finally,
heap values and effects remain unsupported there. Other platform restrictions
remain explicit in the compiler descriptor and platform guides.

Native library build metadata describes physical entry signatures in
[`native_entry_abi`](native-entry-abi.md), including hidden source-error output
arguments. This compiler-private host interface does not change source types,
syntax, graph identities or language0.28.

Toolchain0.162.1 develops [selected ELF runtime search ordering](native-runtime-search.md).
It changes native dependency resolution and diagnostics, without changing source
syntax, effects, value semantics, canonical identities or graph migration rules.

Toolchain0.164 adds [explicit fatal diagnostic packets](ffi-design.md#explicit-fatal-diagnostics-0164)
to the append-only trusted C API. Native/reference external calls preserve the
packet's code and message as a runtime trap, bypassing source catches and user
finalizers while retaining owned cleanup. This is distinct from a source
`throw` or an ordinary `result<T>` failure. Language0.28, its grammar and graph
identities, task ABI7 and C ABI major1 remain unchanged; no migration is needed.

Toolchain0.165 adds [checked scalar GPU emission](gpu-codegen.md) through
`nex emit --kind metal` and `nex emit --kind cuda`. Both lower reachable shared
pure functions from the checked AST. Metal accepts i64/bool/unit; CUDA additionally
accepts finite f64, fixed records/enums/Results, bounded device text, conversions
bounded immutable lists/bytes, explicit dynamic UTF-8 and nested matches with guards. CUDA `str` also formats finite f64 and supported aggregates with the existing
CPU/TypeScript representation rules under the declared text capacity.
GPU value wire records and managed provider outcomes are backend metadata. Unsupported reachable code is
rejected explicitly.
It changes no source production, source semantics or canonical identity and
requires no language migration. Emission initializes no GPU driver; installed
delivery and physical execution have separate acceptance requirements.

Toolchain0.165 ordinary runtime diagnostics retain explicit message lengths,
including embedded NUL, through reference/native/task failures and frontend JSON.
Native structured records keep their existing UTF-8-safe byte limits and truncation
flags; legacy C-string APIs and trusted C `raise_trap` restrictions are unchanged.
See [native diagnostics](native-diagnostics.md). This correction changes no grammar,
source-error/fatal-control semantics, graph identity or language version.

## Source and program structure

Toolchain 0.168 adds [`nex fmt`](formatting.md), a syntax-aware source formatter.
It changes whitespace, preserves comment/literal spelling and uses this parser's
type punctuation, including compact type-closing `>=`. It adds no source syntax
or semantic identity and performs no graph synchronization or migration.

Toolchain 0.169 adds compiled [command help and completion](cli.md) and a quiet
success-status option. These are CLI contracts; source grammar, execution
semantics, effects, canonical identities and language 0.28 remain unchanged.

Toolchain 0.170 adds the [sequential list constructor](list-construction.md) under
the previously reserved name `list`. Its count/map/filter/state forms infer the
union of callback effects and lower into ordinary checked closures/loops. There
is no identifier conflict, changed meaning for existing valid source, runtime
ABI or source-language promotion. Earlier builds must advertise `list_construction`
before this operation is used. Retained source languages before 0.28 reject it.

Toolchain 0.171 adds the [sequential text constructor](text-construction.md) as
two-, three- and four-argument forms of the already reserved builtin `str`.
One-argument `str(value)` formatting is unchanged. Count/map/filter/state forms
infer callback effects, append to an unpublished private `list<str>` and perform
one final linear join. There is no new identifier, source-language promotion or
public C ABI change; one private native runtime symbol (`nex_text_join`) is used.
Earlier builds must advertise `text_construction` before these forms are used.
Retained source languages before 0.28 reject them.

Toolchain 0.172 adds the [sequential byte constructor](bytes-construction.md) as
two-, three- and four-argument forms of the already reserved builtin `bytes`.
One-argument `bytes(list<i64>) -> result<bytes>` conversion is unchanged. Forms
infer callback effects, append to an unpublished private `list<i64>` and perform
one final validated conversion; an octet outside 0..255 traps `E_RANGE`. No new
identifier, source-language promotion or public C ABI change is introduced; one
private native runtime symbol (`nex_bytes_from_octets`) is used.

Toolchain0.74 project `shared_library` components and `dynamic` edges are external
build metadata. They preserve language0.16, checked ownership, effects, realms
and canonical identities. They require matching private native ABIs and source
for checking. See [project builds](project-build.md) for platform/tooling limits.

Toolchain0.73 adds a native application ownership boundary. Normal returns and
checked failures release the application's managed values and registered
runtime resources before process exit; checked failures retain exit70 and their
source diagnostics. This adds no request grant/budget, syntax, canonical-format
or language-version change. Explicit trusted C++ request scopes retain their
existing contract. Forced termination remains outside normal cleanup guarantees.

Source is UTF-8; identifiers currently use ASCII letters, digits, and `_`, beginning with a letter or `_`. Keywords are reserved, except contextual `result`, `endpoint`, `enum`, `match`, `bytes`, `file`, `for`, `in`, `with` and `discard` described below. `//` starts a line comment. Whitespace and comments have no semantic meaning. Each file contains one module declaration followed by imports, structures, enums, functions, traits, implementations and optional endpoint declarations. Module names may have `::`-separated components. Diagnostic columns count source bytes, and diagnostics include the source file.

```nex
module arithmetic;

fn square(x: i64) -> i64 {
  return x * x;
}

fn main() -> i64 !{io} {
  print(square(12));
  return 0;
}

test fn square_test() -> unit {
  assert(square(12) == 144);
}
```

All function parameters and return types are explicit. Definitions may refer to functions defined later. Recursion is supported. Native application entries take no arguments and return `i64` or `unit`. An `i64` application result is converted to the platform's process exit status; use `print` or `eval --json` to observe full-width results. `unit` entries exit successfully.

## Modules, imports and libraries

```nex
// src/model.nex
module example::model;

pub struct User { name: str; }

fn normalize(name: str) -> str { return name; }

pub fn create(name: str) -> User {
  return User(normalize(name));
}
```

```nex
// src/main.nex
module example::app;
import "./model.nex" as model;
import "std/text.nex" as text;

fn main() -> unit !{io} {
  let user: model::User = model::create("Ada");
  print(text::join([user.name, "NEX"], " + "));
}
```

Definitions are private to their file's module unless prefixed with `pub`. A public function's parameter/result types and a public structure's field types may contain only public structures, including nested list element types. Imported names use exactly `alias::name`; the alias is local to the importing file. A module's fully qualified name is its logical identity, independent of its path. Each reachable file must declare a distinct module name. Multiple aliases may refer to the same file. Imports are not re-exports, and cyclic module imports are rejected; recursion among functions inside a module is supported.

Relative imports begin with `./` or `../` and stay within the current project or library root, including after symlink resolution. Bare paths such as `numbers/math.nex` name a library registered in the project's `nex.json`:

```json
{
  "entry": "src/main.nex",
  "language": "0.28",
  "libraries": { "numbers": "../numbers-library" }
}
```

Library roots can be absolute or relative to the project root. `std/` defaults to the compiler's installed `lib/`; an explicit `libraries.std` overrides that root, allowing a frozen exported project to vendor its exact standard library. The [standard library](stdlib.md) provides text search/split/replace/trim/join, ordered list helpers and stable sort, plus checked integer math. Import `std/list.nex` as `seq` or `lists`; `list` remains a reserved word. The compiled `standard_library` capability lists exact APIs, resource pins and explicit complexity limitations. These use the same checked arithmetic and Unicode rules as application source. Import depth is limited to 128. Native module object reuse is available in toolchain 0.9; call contracts and referenced layouts participate in invalidation. Install named, exact-version source dependencies from a directory with [`nex dep`](stdlib-application.md#install-and-reproduce-source-dependencies). Hosted registry retrieval and persistent frontend caching remain pending. See [the build guide](incremental.md) for current function/object reuse and invalidation.

`nex lock` records content hashes of the reachable library and standard-library sources in `nex.lock.json`. Source-based checks/builds enforce existing pins. After reviewing a dependency change, run `nex lock` explicitly to update its pins. Local application sources are not pinned. Unused pins remain available for other entry points in the project. See the protocol for snapshots and portable export.

## Types and values

| Type | Values |
|---|---|
| `i64` | Signed integers from -9223372036854775808 through 9223372036854775807 |
| `f64` | Finite binary64 numbers with normalized positive zero |
| `bool` | `true`, `false` |
| `unit` | No result; only as a function result or expression result |
| `str` | Immutable valid UTF-8 text |
| `bytes` | Immutable contiguous octets, each from 0 through 255 |
| `file` | Server-only opaque owner of an opened regular file |
| `list<T>` | Immutable homogeneous sequence of non-unit values |
| `result<T>` | Immutable success containing T, or an error with code/message |
| Named structure | Immutable value with declared, typed fields |
| Named enum | One declared case with its immutable typed payload |
| `fn(T)->U` | A checked callable with explicit realm/effects and immutable captures |
| `task_scope` | Opaque authority for one active structured scope |
| `task<T>` | Opaque future belonging to its owner scope; `task<unit>` is permitted |
| `channel<T>` | Opaque scoped rendezvous or bounded FIFO channel; T is non-unit |

There are no implicit numeric/boolean conversions. Parameters, locals, user generic arguments and collection elements cannot have type `unit`; the builtin `task<unit>` is the explicit future-result exception. There are no source-level pointers, null values or manual memory operations. Function, file, task, scope and channel values have object identity; other values retain structural equality. User generics follow the rules below. Traits and fixed constructor parameters are described in traits.md. Mutable collections and custom destructors remain unimplemented.

Language 0.14 introduces [file resources](resources.md) with server/`fs`
operations, shared identity, explicit/automatic close and scoped revocation.
Files remain outside JSON/API, browser code and scalar proof models, including
nested and phantom type arguments. Function and file values use identity
rather than structural equality. File formatting is `<file>`. Source has no raw
descriptor, pointer or file constructor. `file` is contextual in type positions;
its declaration/generic-parameter name and streaming builtin names are reserved.
Explicit migration from 0.13 preserves old snapshots and requires reviewed
repairs for conflicting user declarations. Thread-affine device resources and callbacks into NEX remain pending. The separate020 server task/fs read subset is described in task-file-reads.md.

Language 0.15 adds experimental source external functions:

```nex
server extern fn transform(value: bytes) -> bytes !{ffi} =
  foreign("images", "transform", "0000000000000000000000000000000000000000000000000000000000000000");
```

Replace the illustrative zero pin with the actual bundle manifest SHA-256.
`extern` is contextual before `fn`; `foreign` is contextual in this declaration's
body. Ordinary names `extern`, `foreign` and `ffi` remain valid. The declaration
must be a concrete non-test server function with a declared `ffi` effect; it has
no NEX body. Its explicit parameter/result types derive the checked C value
signature. Generic model types and existing value kinds are supported, while
external function templates are not. A generic ordinary NEX wrapper can call a
concrete external declaration. Empty effects do not imply native purity: `ffi`
marks opaque trusted native actions, which can include arbitrary OS effects.
The same declared realm/effect rules apply to direct and indirect calls.

Library/export strings are bounded logical identifiers; the third literal is
exactly 64 lowercase hexadecimal digits. They are intent, not authority. The
operator separately supplies `--foreign HOST.json` to `eval`, `run`, `test`,
`debug` or `profile`; standalone binaries use `--nex-foreign HOST.json`, and
HTTP hosts use `--foreign HOST.json`. There is no environment grant. Compilation
and signature export do not initialize modules. At execution, both host grants
and source pins must match the bundle, export and compiler-derived signature.
The interpreter and MLIR wrapper use the same typed adapter and checked owners;
arguments evaluate once, left to right, and normal short-circuiting applies.
Only reachable native external code adds the loader/Crypto runtime. Server
external code and its binding metadata are excluded from browser output.

`nex ffi FILE --symbol NAME --json` exports the actual value contract. The
[FFI guide](ffi-design.md) defines C ABI, limits, trust and error behavior.
Toolchain 0.42 adds reviewed task catalogue capture: inspect with `nex foreign`,
pin `foreign_hash` in native execution checks and supply current operator trust
with `nex task --foreign HOST.json`. See the task guide for source-deleted replay.
Toolchain 0.43 adds matching-host native package dependency closures with explicit
`--foreign HOST.json`. Relocation changes image bytes and therefore manifest
pins. Packaging derives a checked source revision changing only reachable pin
literals, saves both revisions without changing graph HEAD or materialized
sources, and records their relationship in `foreign_projection`. The actual
compiled revision uses the relocated pins; execution preserves exact pin and
signature checks. Packaged executables resolve the included catalogue from
their executable location. See [packaging](packaging.md) for native dependency
and deployment limits. Callbacks into NEX and general external resource kinds
remain pending. Full current verification scope is recorded in `STATUS.md`.

Language 0.14 sources require explicit `nex migrate`; ordinary old identifier
names retain their meaning and original snapshots/IDs remain in history. The
new canonical formats are function/12 and program/13. Keep SDK 0.40 for old
receipts/frames and regenerate reviewed acceptance pins under 0.15 without
weakening their properties.

### Generic types and functions

```nex
pub struct Box<T> { value: T; }
pub enum Maybe<T> { None; Some(value: T); }

pub fn identity<T>(value: T) -> T { return value; }
pub fn first<T>(values: list<T>) -> T { return values[0]; }

fn example() -> i64 {
  let boxed: Box<str> = Box(identity("NEX"));
  let value: Maybe<i64> = Maybe::Some(42);
  match value {
    Maybe::None() => { return 0; },
    Maybe::Some(number) => { return identity<i64>(number); }
  }
}
```

Functions, structures and enums declare ordered, distinct type parameters with `<T, U>`. Generic nominal declarations cannot use the builtin type-constructor name `result`; ordinary existing local/function names remain valid. A parameter denotes an arbitrary non-unit value type. Its scope is the declaration, including function locals and explicit call annotations. A generic body is checked parametrically even when unused: `fn bad<T>(x:T) -> T { return 1; }` is rejected even if all current callers use i64. Operations must be valid for the declared shape. For example, `first<T>(list<T>)` can index the list, and any T supports equality and formatting under current value semantics; typed JSON requires a sufficient `wire` bound; arithmetic on unconstrained T is rejected. Builtin capabilities are described below; user traits and constructor parameters follow traits.md. Nominal and generic-function declarations may give trailing type parameters defaults, for example `struct Box<T = i64>` and `fn marker<T = i64>() -> str`; inference fills omitted defaults, explicit type arguments may omit trailing defaults, and unit/non-trailing defaults are rejected. Partial type-lambda applications such as `Pair<i64,_>` are accepted as constructor arguments: each `_` is a value-type hole and applying the constructor fills holes in source order. Holes may be leading, trailing or multiple: `Pair<_,str>` and `Pair<_,_>` are valid lambdas with one and two holes. When `F<T>` is inferred from an applied type with more arguments than `F`'s arity, the trailing actual arguments bind the explicit parameters and the leading arguments become fixed holes; `forward(Pair<i64,str>)` therefore infers `F=Pair<i64,_>` and `T=str`. Ambiguous or leading-only positions still need an explicit partial application. Partial type lambdas and higher-order constructor parameter signatures are available in 0.29 and 0.30. Retained 0.28 rejects them with `E_LANGUAGE_VERSION`. 0.29 uses `nex.program/17`; retained 0.28 projects keep `nex.program/16`. Under 0.29, `F<_<_>>` accepts only a constructor of matching depth and `F<G>` applies it to a constructor argument. Constructor-kind depth is checked before substitution.

Use `identity<i64>(42)`, `Box<str>("text")`, `Maybe<i64>::Some(42)` or `model::Maybe<i64>::None()` for explicit arguments. `Maybe::Some<i64>(42)` is also accepted. Otherwise the checker unifies declared parameter/result types with value arguments and the expected result type. This handles nested lists/results/nominal generics, expected enum cases with no payload, and empty lists whose element type becomes known from another argument. A parameter with no evidence needs explicit arguments: `Tag<T> { id:i64; }` cannot infer T from `Tag(1)` without context. Context flows through declarations/returns, unwrap, fixed-signature intrinsic arguments, conditions, indices and operator operand constraints. Equality does not use its boolean result type as an operand type; either operand can provide inference evidence for the other. Argument typing may use several inference passes; runtime argument evaluation still occurs exactly once, left to right.

Type arguments participate in nominal identity: `Box<i64>` and `Box<str>` differ even if their fields or a phantom parameter have equal runtime layouts. Public templates may be instantiated with private types internally, while exposed concrete public signatures/models must expose public type arguments and payload types. Imports and generic visibility follow ordinary module rules. Recursive types and functions are supported when their specialization expansion is finite. Match patterns use the source case name, such as `Maybe::Some(x)`; the checked scrutinee supplies its concrete type arguments.

The checker creates immutable concrete specializations for native, TypeScript, JSON/API and debugger use. Generic values require no runtime type erasure or LLM. Abstract template bodies and instances are visible in graph metadata; each instance records its source template and type arguments. Edit the source template through a revision-checked patch. Specializations are derived and reject direct replacement. Saved sources contain each original declaration once. Quote specialized names in shell commands, for example `nex context --symbol 'model::identity<i64>'`. Source program identity includes checked source declarations and excludes derived instances, so a pure watch can instantiate an uncompiled helper without changing the archived revision.

Current generic resource limits are 64 type parameters/arguments per declaration/application, 4096 instances of each function/nominal kind, expansion depth 64, source type nesting 128 and specialized names up to 4096 bytes. Unbounded polymorphic expansion fails explicitly with `E_GENERIC_LIMIT`. Generic tests are unsupported; test concrete instances in ordinary tests. Executable entries must be concrete. See `examples/generics` and the compiler's `generic_features`/`generic_limits` descriptor.

### Builtin generic constraints (0.8)

```nex
fn combine<T: add>(x:T, y:T) -> T { return x + y; }
fn maximum<T: ordered>(x:T, y:T) -> T {
  if x < y { return y; }
  return x;
}
fn increment<T: integer>(x:T) -> T { return x + 1; }
struct Pair<T: add> { left:T; right:T; }
```

A declaration can attach one or more builtin capabilities to each parameter:
`<T: add + ordered, U: integer, V>`. `add` permits `+` on two values of the same
T and accepts numeric types, str, bytes and variable-length lists. `ordered`
permits `<`, `<=`, `>`, `>=` on equal numeric types. `integer` permits checked
integer arithmetic, unary minus and contextual integer literals. It accepts
i64, i32 and u8 and implies `number`, `add` and `ordered`. `number` permits
equal-type arithmetic and negation for all five numeric types. It does not
permit contextual integer literals: a T:number may be f64, so use operands of T. Bounds express the operations available in the body:
`T: ordered` alone does not authorize arithmetic even though its concrete implementations are numeric types. Equality and formatting remain available for every non-unit type without a
bound. Typed JSON requires a concrete wire-compatible specialization. Narrow
numbers and fixed arrays require explicit conversion. See the function-value and wire rules below.

All declared bounds must hold, including phantom parameters and unused templates.
Forwarding an abstract U to a bounded parameter requires U's declared capabilities
to imply each required bound. A weak forwarding function is rejected before any
concrete caller exists. Bounds apply to function calls, type applications,
constructors, explicit arguments and inferred arguments. Duplicate/unknown bounds
and unsatisfied applications produce `E_GENERIC_BOUND`. Different type parameters
remain distinct; constraints introduce no implicit conversion between T and i64
or another parameter. Numeric literals can acquire an expected integer-constrained
T, including from the other operand of an operator. Runtime operands still evaluate
exactly once from left to right.

Constraint words are contextual and can still name ordinary definitions/locals.
Their order has no semantic significance; source canonical forms/context expose
sorted `type_bounds`, and `describe` reports the exact supported domains and
implications. Concrete specializations use the existing checked interpreter,
native and TypeScript operations without runtime trait dispatch. Public API model
extraction preserves original bounds. Language 0.16 also implements user-defined
traits/implementations, associated value types and fixed constructor parameters;
see [traits](traits.md). Type lambdas and general higher-kinded
inference remain pending.
See `examples/constraints.nex`.

Decimal integer literals have no separators or suffixes. Negative values use unary `-`; the minimum i64 literal is accepted explicitly. Positive literals outside the range are rejected.

### Finite binary64 numbers (0.11)

`f64` literals have a decimal fraction or exponent: `1.25`, `1e0`, `5e-324`.
Digits are required on both sides of a fraction dot and after the optional
exponent sign. Plain integer literals stay i64. There is no implicit conversion.
Literal text has a 4096-byte limit; rounding is nearest/ties-to-even, overflowing
literals give `E_RANGE`, and gradual underflow (including zero) is allowed.
All zeros normalize to positive zero; infinities and NaNs are not language values.

Equal f64 operands support `+`, `-`, `*`, `/`, `%`, negation, ordering and equality.
Each operation rounds independently to binary64, nearest/ties-to-even; contraction
and reassociation are prohibited. Division/remainder by zero traps with
`E_DIV_ZERO`; non-finite arithmetic results trap with `E_FLOAT`. Remainder uses
truncating division and the dividend's sign, followed by zero normalization.
Native arithmetic/comparisons preserve the caller's floating environment.

`as_f64(i64) -> f64` explicitly rounds, possibly losing integer precision.
`as_i64(f64) -> result<i64>` truncates toward zero; values outside
[-9223372036854775808, 9223372036854775808) return `E_RANGE`. These operations
are pure. f64 can occur in lists, nominal values, results, generic arguments,
function parameters/results and snapshot captures. Native application `main`
still returns i64 or unit; `eval --entry` may observe a floating function result.

Print/str and wire JSON use shortest round-trippable scientific notation with
lowercase `e`, no positive exponent sign/leading zeros: `1e0`, `1.25e0`,
`5e-324`, `0e0`. Wire f64 is a JSON number; i64 remains a canonical JSON string.
Floating patterns are not supported: select numbers with a binding and guard,
plus an unguarded catch-all for coverage. Integer/boolean Z3 verification
explicitly reports floating expressions as unsupported.

Language 0.10 requires explicit migration. Keep SDK 0.23 for its original
receipts/frames. New reserved `f64` and builtin `as_f64`/`as_i64` names may require
an explicit archived-source repair before migration; a rejected migration leaves
HEAD/history unchanged. Regenerate reviewed task/proof pins without changing
their acceptance intent. The numeric milestone passed the stated macOS/Linux debugger and SDK matrix in toolchain 0.29; current language-version validation is tracked in `STATUS.md`.

### API documentation comments

Consecutive lines beginning with triple slash (`///`) immediately before a
declaration describe its public API. \`nex doc\` reads them from checked source.
Comments and documentation tags do not affect program execution or semantic
revision identity. [Formatting and tags](nexdoc.md)

### Strings and Unicode

String literals use double quotes and JSON escape rules: `\"`, `\\`, `\/`, `\b`, `\f`, `\n`, `\r`, `\t`, and `\uXXXX`. A surrogate pair encodes a supplementary scalar; an unpaired surrogate is invalid. Raw control characters and malformed UTF-8 are rejected. Embedded U+0000 is supported through an escape.

`len(text)`, `text[index]` and `slice(text, start, count)` operate on Unicode scalar values, not bytes or user-perceived grapheme clusters. Indexing returns a one-scalar `str`. Slices use a start and count; an empty slice at the end is valid. Negative or out-of-range indices and slices terminate with `E_BOUNDS`. Strings are not normalized automatically. Concatenation uses `+`; equality compares exact content.

### Lists and structures

```nex
struct User {
  id: i64;
  name: str;
  tags: list<str>;
}

fn example() -> User {
  let tags: list<str> = ["nex", "web"];
  return User(7, "Ada", tags);
}
```

A structure's qualified module/name is its nominal type and its constructor. Equal-looking structures in different modules have different types. Positional constructor arguments follow field declaration order. Field selection uses `value.name`. Fields must have distinct names and non-unit types. Structures can refer to other structures, including recursively through lists; values are constructed from already initialized values.

A call can name all fields in any order, as in
`User(tags: [], name: "Ada", id: 7)`. Mixing positional and named arguments,
omitting a field, repeating a field or providing an unknown name is an error.
Named calls are available for structures, including imported and generic
structures. Function calls, enum variants and opaque resources retain their
existing rules.

`user with { name: "Grace" }` constructs a new value with the same nominal
type. It evaluates the base once, then evaluates the given field expressions
once each in written order. Omitted fields keep their original values. An
update must name at least one field. Both forms allow a trailing comma.
There are at most 1024 operands, including the base for updates. Updates
and reordered constructors lower to a checked, capture-free constructor
helper. Its arguments execute in the caller, including propagation via `?`.
The helper uses the ordinary closure limits. An update binds at postfix
precedence. Use parentheses around a binary expression to update its result.

Lists use `[a, b]`; nested lists are supported. An empty list needs an element type from a variable declaration, return signature, parameter, constructor field, or another contextual type. `push([], value)` can infer its element type from the value. An unconstrained `[]` is rejected with `E_INFER`. Indexing is checked; lists concatenate using `+`.

`push(list, value)` returns a list with an appended item. `set(list, index, value)` returns a list with one replaced item and checks the index. Earlier values and aliases remain unchanged. `==`/`!=` compare list contents recursively; structure equality requires the same nominal type and compares its fields recursively. Ordering comparisons require equal numeric operand types.

Heap-backed values have automatic reference-counted ownership. Parameters borrow values during a call; returned values remain valid independently of the caller's temporaries. Assignment releases the previous owned value; block exit and return release local values. Immutable aggregates can share their children. Cycles through 0.30 cells are tracked by the [managed heap](managed-references-design.md). Native application/test wrappers verify that normal execution released all managed values.

The separately selected [private source candidate](managed-references-prototype.md)
in toolchain0.256 composes cells with 0.29 generic kinds and static traits using
declaration-local type binders. This is an unarchived C++ development entry;
ordinary 0.28/0.29 projects retain the immutable source contract above.
Toolchain0.257 adds [private source modules](managed-reference-modules.md) through
the shared import binder; it changes no ordinary source version or graph format.
Toolchain0.258's [private request host](managed-reference-requests.md) changes
native context lifetime without new public syntax, effects or graph formats.

### Enums and exhaustive matching

```nex
pub enum Event {
  Reset;
  Set(value: i64);
  Label(text: str, tags: list<str>);
}

fn update(before: i64, event: Event) -> i64 {
  match event {
    Event::Reset() => { return 0; },
    Event::Set(value) => { return value; },
    Event::Label(text, _) => { return before + len(text); }
  }
}
```

An enum is a nominal module-qualified type with at least one uniquely named case. A case declares ordered, distinct, non-unit payload fields. Construct it with `Event::Set(42)` or imported `model::Event::Set(42)`. Parentheses are required even for `Event::Reset()`. Cases inherit the enum's public/private visibility; public payloads must expose public nominal types. Enum names cannot collide with import aliases. Payloads may recursively contain enums or structures, including through lists; construction uses already initialized values. Equality requires the same nominal type, case and recursively equal payloads. Values and nested aggregates are immutable.

Language 0.9 supports both statement matches with block arms and value matches with expression arms. The scrutinee evaluates once, arms are tried in source order, and an optional `if BOOL` guard executes only after its pattern matches. Bindings are immutable and arm-local; `_` binds nothing. Patterns can nest enum cases, `ok(value)` / `err(code,message)`, positional structure constructors, exact-length lists, scalar literals and bindings. All expression arms have the same type; context or an inferable arm supplies that type. Block and expression arms cannot be mixed.

The checker rejects uncovered values and arms subsumed by earlier unguarded patterns. Guards do not contribute to coverage. This includes nested boolean/enum/result alternatives; integer/string/list domains need an unguarded catch-all where finite literals/lengths cannot cover them. Effects and realms apply to guards and bodies. Match statements return on all paths only when every arm body does. Native owned values are cleaned on failed patterns/guards, loop iterations, completed arms and returns. Pure debugger matches demand only selected structural/value paths.

`match` remains contextual; ordinary functions/locals named match remain valid. Constructor patterns use uninstantiated source names and parentheses, including empty cases; the scrutinee supplies generic arguments. Exact list patterns do not support a rest segment. OR/range/rest patterns, custom extractors and block-valued expression arms remain pending. See [matching.md](matching.md) and `examples/matching.nex` for syntax, limits, coverage, ownership and model/debug use.

### Result propagation (0.17)

Postfix `expression?` evaluates its `result<T>` operand once. Success yields T;
failure immediately returns the same error code/message from the current
function, which must return `result<U>`. T and U can differ. A lambda has its own
return boundary. Effects that ran before the failure remain; later operands do
not execute. Partly constructed values and function locals are cleaned on all
native exits, preserving the returned value and caller ownership. The operation
introduces no effects, realm exceptions, grants or renewed execution budget.
It does not catch checked traps, cancellation or limits. Top-level watch uses
are rejected; pure called helpers/lambdas can propagate within their own result
boundary. Scalar proofs and the scalar Wasm subset do not support it.

See [result propagation](error-propagation.md) for examples and the explicit
history-preserving0.16 migration. The existing canonical formats and old AST
kind ordinals remain; an appended expression kind15 represents this operation.
Program identities include the selected source language. Old artifacts require their matching SDK.
This development cohort still needs the descriptor's integration gates.

### Recoverable results

```nex
fn parse(text: str) -> result<i64> { return decode_json<i64>(text); }

fn example() -> i64 {
  let value: result<i64> = parse("\"42\"");
  if is_ok(value) { return unwrap(value); }
  return 0;
}
```

`ok(value)` creates a success. `err(code, message)` needs an expected `result<T>` type from context; `err<T>(code, message)` states it explicitly. Payloads cannot have type unit. `is_ok(result)` returns bool. `unwrap(result)` returns T and traps with `E_RESULT` on an error. `error_code` and `error_message` return the error's strings, or empty strings on success. Results may contain other results, lists and structures; they follow immutable ownership and structural equality with statically matching payload types. Display formatting is `{"ok":VALUE}` or `{"error":{"code":"CODE","message":"MESSAGE"}}`. The word `result` is contextual in a type followed by `<`; existing local names such as `var result: str` remain valid.

Recoverable errors are data and require no io effect. Arithmetic, bounds and assertion failures retain their trapping behavior. A result is not an exception handler; explicit typed/legacy source errors have their own handling rules. Match `ok(value)` and `err(code,message)` under the rules above.

### Typed JSON boundary

For external services, [std/json.nex](external-json.md) provides a separate
server API in SDK 2.3. The following rules apply to NEX wire operations.

`encode_json(value) -> str` serializes a non-unit value using `nex.wire/2` rules. Every i64 is a canonical decimal **JSON string**, preserving all 64 bits across browsers. An f64 uses a finite JSON number; a numeric token is rounded to binary64 with ties to even, and strings are rejected for f64. Booleans/text remain JSON booleans/strings, lists become arrays, and structures become objects with declared field names. Nominal type names are restored from the checked destination type rather than transmitted as user-controlled tags. Results use the tagged display shape above. An enum uses exactly `{"case":"Set","fields":{"value":"42"}}`; even an empty case has `"fields":{}`. Nested payloads are encoded recursively. The case name must belong to the checked nominal type. Unknown cases, missing/extra/duplicate fields and extra wrapper keys fail decoding. The enum wrapper adds two JSON depth levels. Ordinary print/str formatting uses the same tagged shape with integer numbers instead of wire strings.

The generated descriptor contains `root`, `records` and `enums`, where each enum maps to its ordered cases and typed payload fields. The decoder also accepts legacy `nex.wire/1` descriptors without enums; existing scalar/record/list/result wire payloads are unchanged. API generation and the browser adapter use the new descriptor for typed enum input/output.

`decode_json<T>(text) -> result<T>` validates and reconstructs exactly T, including concrete user generic models. It rejects numeric JSON values for i64, noncanonical/range-invalid decimal strings, duplicate keys (including escaped equivalents), malformed UTF-8/surrogates, unknown/missing fields and incorrect value kinds. The current limits are 1 MiB of encoded text, depth 64, 10,000 collection items and 100,000 decoded value nodes. Decoding failures return `E_JSON` error values; encoding beyond limits traps with `E_JSON`. No implicit conversions or silent repairs occur. Besides user generics, `decode_json<T>` and `err<T>` accept explicit call-site type arguments; other builtins keep their documented signatures.

The wire decoder accepts one optional leading UTF-8 byte-order mark, counted against the byte limit, consistently in all backends. A BOM inside a string value is ordinary text and remains intact. Decimal i64 strings reject every extra character, including trailing line terminators; JSON whitespace outside a value follows normal JSON parsing rules.

## Variables and scope

```nex
let limit: i64 = 10;
var total: i64 = 0;
total = total + limit;
```

`let` and parameters are immutable; `var` is mutable. Every local has an initializer. The optional annotation in `let x = expr;` or `var x = expr;` can be omitted when the initializer determines a non-unit type. An untyped empty list or error with no payload type still requires context. The inferred type is fixed at declaration. Parameter and result types remain explicit. The initializer is evaluated before the new binding is visible. Assignment preserves the declared type. A name can be declared once in a block; nested blocks can shadow outer names. A block's locals disappear when it exits.

### Unused results

Every source `let`, `var` and assignment creates a separate value. For a
`result<T>`, the checker reports `E_UNUSED_RESULT` if an analyzed path can
discard that value, overwrite it or leave its scope without reading it.
A read before a later assignment does not count for the new value. A naked
result expression also triggers the diagnostic. Handle the error, return the
result or propagate with `?`. A standalone `save()?;` propagates a failure
and can ignore a non-result success payload. `discard: save();` explicitly
ignores the entire result. The expression still runs exactly once.

For other local values, one reachable read of that definition is enough.
A definition with no such read or a dropped pure expression such as
`push(xs, x);` produces `E_UNUSED_VALUE`. For example, the checker flags
`let updated = push(xs, x); return xs;`. Returning `updated` retains the
new element. [Checked repairs](fixes.md) cover this adjacent return pattern.

`nex init` enables `"strict_results": true`. Physical source checks in this
mode reject these diagnostics, as do `apply` and `import` for newly submitted
code. With no setting or with false, `nex check`
reports warnings and `nex check --strict` rejects them. This is a checking
policy on project sources. It excludes dependencies and does not change
archived identities.

The analysis follows branches, short-circuit operators, match arms, loop
back edges, returns, `?`, throws, catches and `finally`. It distinguishes
shadowed bindings. Calls with a throw effect may exit with an unknown payload.
Conditions are conservative. Repeated tests of the same flag can be treated
as independent choices. Passing, capturing or storing a result counts as a
read. The checker cannot prove how the recipient handles it. A per-function
limit of one million analysis steps yields `E_ANALYSIS_LIMIT`.

## Expressions and evaluation

Precedence from lowest to highest (binary operators associate to the left):

1. `||`
2. `&&`
3. `==`, `!=`
4. `<`, `<=`, `>`, `>=`
5. `+`, `-`
6. `*`, `/`, `%`
7. Unary `-`, `!`
8. Postfix calls, field selection, indexing and result propagation `?`
9. Literals, local names, function/constructor calls, parenthesized expressions

Operands, list items and call/constructor arguments evaluate left to right. `&&` and `||` evaluate their right operand only when required. Logical operators require `bool`; arithmetic and ordering require equal numeric types (`i64` or `f64`). `+` also accepts two strings or lists of the same type. Equality accepts two operands of the same non-unit type.

Integer overflow traps with `E_OVERFLOW` in every build profile. Division truncates toward zero. Remainder has the sign of the dividend. Division/remainder by zero traps with `E_DIV_ZERO`. `MIN_I64 / -1` traps; `MIN_I64 % -1` equals zero. Negating `MIN_I64` traps. Optimizations must preserve these rules.

## Control flow

```nex
var i: i64 = 0;
while i < 10 {
  if i == 5 {
    return i;
  } else {
    i = i + 1;
  }
}
return 10;
```

Conditions must be `bool`. `else if` is supported. `return expression;` ends the function; `return;` returns unit. A unit function may fall through. Every path in a value-returning function must return. A loop alone is not considered proof of a return. Statements after an unconditional return are rejected. There is no `break` or `continue`. Source-error handling follows the rules below. Exhaustive enum match statements follow the rules above.

A `for item in items { ... }` loop takes one snapshot of a list, string or
bytes value. Immutable items are bound in ascending index order, starting at
zero. A string yields one Unicode scalar as a `str`, bytes yield `i64` octets.
An empty snapshot skips the body. The binder is scoped to the loop body.
Reassigning the source variable does not change the snapshot. The loop
lowers to scoped locals and a checked `while`. Return, throw and `?` keep
their enclosing function and handler boundaries.

## Typed source errors

```nex
struct LoadFault<T> { value: T; }
fn load(path: str) -> unit !{throw} { throw(LoadFault<str>(path)); }

fn example() -> unit !{io} {
  try { load("input"); }
  catch(error: LoadFault<str>) if error.value == "input" { print(error.value); }
  catch(code, message) { print(code); }
  finally { print("finished"); }
}
```

`throw(value)` evaluates its operand once and raises an owned typed source
error. `throw(code, message)` retains the legacy pair of strings. Catch clauses
are ordered. A typed clause compares the complete concrete type identity after
specialization, including nominal modules/layouts, generic arguments and callable
realm/effects. It binds the original immutable value; no string conversion,
structural guess or inheritance search is performed. Checked file/resource/task
owners and captures retain the existing lifetime/authority restrictions.

A guard runs once only after its clause matches. False continues with the
original packet; a new source error from a guard/body escapes sibling clauses.
A legacy `catch(code,message)` can handle either source-error form through its
code/message projection; it does not deserialize a typed value. Bare `throw;`
requires a lexical catch and preserves the original packet and source site.
Escaping source-error effects require `throw`; complete unguarded coverage or
literal-true guards can discharge the covered effect. Handlers keep ordinary
realm/effect rules and immutable lexical bindings.

`finally` runs on normal completion, return, Result `?` return and an escaping
source error, including across task suspension. A return or source error in the
finalizer replaces the pending outcome and releases its old ownership. Protected
and catch locals are unavailable in the finalizer; outer mutable locals remain
visible. Fatal traps, cancellation and execution limits skip user finalizers.
Runtime-owned cleanup and physical settlement remain mandatory on every exit.

A Result error remains an ordinary value; `unwrap` can trap and `?` returns from
the current function. Checked arithmetic/bounds/UTF-8/assert failures are fatal
traps, not catchable source errors. Matching code strings do not change that
category. Exception values grant no IO or longer task/resource lifetime.

Native task delivery uses ABI7 and checked versioned provider records. Old ABI6
and private development cohorts retain their separate identities. Public
TypeScript delivery uses checked map2; the explicit development emitter retains
its unarchived map027-3. Browser UI remains synchronous/pure, Worker input/output
remains wire-only, and uncaught Worker errors return generic E_SOURCE_EXCEPTION
without a typed value. Read [exceptions.md](exceptions.md), [providers](typed-error-providers.md)
and [browser delivery](typed-web-delivery.md) for exact boundaries.

## Function values and snapshot closures

Language 0.10 adds named references, generic references, lambdas and typed
higher-order calls. Function types contain parameter/result types, realm and
exact effect sets: `fn(i64)->i64`, `fn(str)->unit !{io}` or
`server fn(str)->result<str> !{db}`. A lambda uses
`fn(x:i64)->i64 { return x+offset; }`. Capture free lexical values as immutable
snapshots at creation, including the current value of outer `var` bindings;
later assignment does not update the capture. Nested captures are transitive.
Callee and arguments evaluate once, left to right. Function equality is object
identity, copies preserve it, and formatting is opaque `<function>`. There is
no effect/realm subtyping. Actual functions cannot cross application JSON/API
boundaries; generic serialization needs the recursive builtin `wire` bound.
Limits, native/TypeScript ownership, capture rules, generic inference, debugging
and migration are normative in [functions.md](functions.md).

## Effects and execution realms

A function declares effects after its return type: `!{io}` or `!{db, io}`.
A generic named function may use an **inferred effect parameter** `?E` in a
callable parameter and its own result, for example
`fn apply<T,U>(value:T, f:fn(T)->U !{?E}) -> U !{?E}`. The callable's actual
effect set is inferred at a direct call and the caller must declare it; see
[inferred effect parameters](effect-parameters.md). Omitting the declaration means an empty effect set. Current effects are `io`, database access `db`, file access `fs`, opaque native access `ffi`, structured scheduling `task`, typed errors `throw` and managed mutation `state`. Declaring `db`, `fs` or `ffi` requires a server function. Calling a function requires its effects to be included in the caller's declaration; the compiler checks the call graph through declared signatures. An assertion failure or arithmetic trap is a deterministic terminating error and does not require `io`. Environment, storage and filesystem builtins require a server realm as well as their effect.

Optional `shared`, `server`, or `client` precedes `fn` (and precedes `test` for a test definition); `pub`, when present, precedes the realm. The default is `shared`. A function may directly call shared functions or functions in its own realm. These checks apply across imports. Direct client/server calls and shared/platform-specific calls are rejected with `E_REALM`. This is a static boundary, not a network-call implementation. Client-entry native builds and server-entry TypeScript emission are rejected. Browser applications use the checked state/update/view contract in `docs/web.md`; the browser emitter includes only reachable client/shared functions.

The browser adapter additionally accepts a pure `commands(before: State, after: State, event: web::Event) -> list<net::Command>` entry with `std/net.nex`. Commands are ordinary immutable values describing same-origin HTTP work or cancellation; constructing one performs no I/O in any language backend. The adapter executes them after a UI/response transition and delivers strict typed response envelopes as events. This adds a library/adapter contract in toolchain 0.6.0 without changing the 0.4 grammar, source semantics or revision format. Structured source tasks were introduced in0.19. Language0.20 adds the narrow task/file-read contract; The dedicated worker task adapter is described in browser-workers.md; main-thread task UI entries remain pending. Language 0.5 endpoints generate typed request/response helpers; see the web/API guides for contracts and limits.

## Structured task scopes, futures and channels (0.19)

All ten task intrinsics require `!{task}` in the current source function.
Calling a task-effect function, directly or through a callable, requires the
same effect in its caller. `task` grants scheduling and scoped value transfer;
it does not grant `io`, `db`, `fs`, `ffi` or asynchronous IO. Existing realm
boundaries remain in force. `with_tasks` and `task_spawn` callbacks must be in
an available realm and declare either no effects or exactly `task`. In0.20,
server callbacks may additionally declare exactly `task,fs` if their caller
also declares both effects. Language022 additionally accepts server task/ffi
callbacks with optional fs when the caller declares every callback effect.
`io` and `db` callbacks remain unsupported.
Callable effect/realm equality stays exact; this acceptance does not introduce
general function subtyping. A task function calling an fs-only helper directly
or indirectly is E_EFFECT in020 and later; the helper must explicitly declare
task and fs. The same rule applies to ordinary ffi-only helpers in022; resumable
source helpers declare task and ffi, while extern leaves retain their C signature.

| Intrinsic | Checked signature and behavior |
| --- | --- |
| `with_tasks(workers, callback)` | `(i64, fn(task_scope)->R [!{task}])->R`; creates a child scope, invokes the callback and drains descendants before returning |
| `task_spawn(scope, callback)` | `(task_scope, fn()->T [!{task}])->task<T>`; captures an immutable snapshot and schedules a child |
| `task_wait(future)` | `(task<T>)->T`; suspends until its outcome is available, or propagates its checked failure |
| `task_cancel(future)` | `(task<T>)->bool`; requests cancellation, false when completed or already cancelled |
| `channel_new<T>(scope, capacity)` | `(task_scope, i64)->channel<T>`; payload T is explicit or inferred from a `channel<T>` context |
| `task_send(channel, value)` | `(channel<T>, T)->bool`; suspends for space/a receiver, false when closed |
| `task_recv(channel)` | `(channel<T>)->result<T>`; suspends for a value, then returns an error once closed and drained |
| `task_close(channel)` | `(channel<T>)->bool`; closes it once, wakes waiters and preserves queued values for receive |
| `task_yield()` | `()->unit`; offers a cooperative scheduling turn |
| `current_task_scope()` | `()->task_scope`; returns the active logical scope, failing outside a scope |

`[!{task}]` in this table describes the original019 pure/task-only callback;
020 additionally accepts the authorized server task/fs case above. Square
brackets are documentation notation. R can be unit. T can be unit only for a
future, not for a channel. Intrinsics are ordinary call syntax, not first-class
function values. The nominal/generic-parameter names `task`, `channel` and
`task_scope`, and the ten intrinsic declaration names, are reserved. Ordinary
`async`, `await`, `spawn`, `send`, `recv`, `cancel`, `close` and `yield` remain
valid identifiers. No async/await keyword is introduced.

```nex
module structured_example;
fn main()->i64 !{task}{
  return with_tasks(2,fn(scope:task_scope)->i64 !{task}{
    let first:task<i64>=task_spawn(scope,fn()->i64 !{task}{task_yield();return 20;});
    let second:task<i64>=task_spawn(scope,fn()->i64{return 22;});
    return task_wait(first)+task_wait(second);
  });
}
```

Workers must be1..16. Every ancestor worker cap bounds its descendants; nested
scopes share the executor. Capacity0 is rendezvous, positive capacities are
bounded FIFO, and capacity must be0..65536 with at most65536 reserved slots
across1024 channels. The ordinary native application executor has a pool of16,
a shared1000000-step budget and5000ms deadline. Explicit per-application CLI controls and reviewed project/acceptance
limits are specified in [task execution limits](task-limits.md). The reference and TypeScript schedulers are
cooperative and do not claim OS CPU overlap; TypeScript returns control to its
host event loop. The task effect alone grants no asynchronous IO. The separate020 server task/fs
read bridge applies to native/reference, while TypeScript filesystem stays unsupported.

Task/scope/channel values are immutable owner aliases. Their opaque formatting
and identity equality do not expose a constructor, pointer or transferable host
handle. At spawn, send, task completion, scope return and the outer invocation
result, every capability in the actual aggregate/capture graph must belong to
the destination scope or one of its ancestors. Ancestor borrowing is legal;
capabilities owned by an ending child scope cannot escape. Files cannot cross
these value boundaries. Task authority, including nested/phantom types, cannot
satisfy `wire` or cross JSON/API/storage, foreign or browser-worker boundaries.
Synchronous `parallel_map` also rejects task authority in signatures and hidden
captures.

Ordinary checking follows known owners through helpers, generics, aggregates
and closures and rejects known escapes with `E_TASK_LIFETIME`. Known forbidden
files retain their type/value diagnostics. Unknown call targets, channel receive
payloads, recursion, loop widening and analysis-budget exhaustion retain dynamic
obligations; success is not a complete static lifetime proof. All native,
reference and TypeScript task boundaries keep mandatory runtime owner/value
checks (`E_TASK_SCOPE`/`E_TASK_VALUE`). See [task lifetimes](task-lifetimes.md).

Normal scope exit drains children, including descendants created during drain.
An error result, checked trap or cancellation aborts/drains descendants before
completion becomes visible. Unobserved child failures propagate on normal exit.
Future/scope-drain cycles fail with `E_TASK_CYCLE`; a stalled all-channel
reference schedule reports `E_TASK_DEADLOCK`, while native execution retains its
request deadline. Closed, drained receive returns
`err<T>("E_CHANNEL_CLOSED","channel is closed")`. A future wait on a cancelled
child propagates cancellation. Limits, traps and cancellation are not caught by
`result` or postfix `?`; the latter returns only ordinary result errors from the
current source function. Checked arithmetic, left-to-right evaluation, short
circuit, strict UTF-8 and immutable snapshots continue across suspension.

Standalone TypeScript emission selects task generators from the reachable task
effect closure. Every export in that module returns a `task.Step<T>`; its host
runs it with `await task.run(task.call(() => entry(...inputs), inputs), {signal})`.
Pure modules remain synchronous, and unused task declarations do not change
emission. A standalone pure export with task-authority types and no reachable
task effect is rejected; that same helper can run inside a task entry.
Main-thread UI entries keep synchronous pure contracts and reject reachable
task effects/callables. Toolchain0.120 separately hosts task-only worker_compute
in a dedicated Worker with its own scheduler; wire input/output carries no task
authority. See [the worker contract](browser-workers.md).

Native task execution targets macOS/Linux applications and source-only projects.
Toolchain0.116 adds checked concrete static task archives with resource-free
direct task/pure interfaces; source remains required and one root owns the
executor, limits and file grant. Imported callable/authority transport remains
rejected. Shared task providers use a separate checked fixed-startup mode when the actual
`task_shared_providers.public_enabled` is true. Those unprofiled provider1/2
contracts remain distinct. Provider profiling uses `task_provider_profiling`,
checked provider3/catalog1 and [its separate guide](task-provider-profiling.md).
Provider logical debugging and runtime load/unload remain unsupported. See
[task providers](task-providers.md) and [fixed shared providers](task-shared-providers.md).
Native020 logical task debugging retains its standalone/source-only scope and
rejects provider graphs. Task server hosting, other native targets,
task writes/streams/db/network, a NEX UI adapter and complete current
SDK/platform delivery remain pending. Emitted TypeScript includes only reachable
client/shared code. Language0.18 programs require explicit migration under the
new checker, preserving original source/history/IDs and repairing reserved names
in a separate reviewed bundle; see [task migration](task-migration.md).

## Endpoint declarations

Language 0.5 adds `endpoint NAME("METHOD", "/api/path"[, SUCCESS_STATUS]) = handler;` at module scope. A handler must be a non-test server function taking authenticated `std::api::Context` and optional typed input, and returning `result<Output>`. GET takes context only. Input/output models must expose public types. The compiler checks fixed routes, methods, body-bearing success statuses, unique operation names/method-path pairs and bounded wire schemas. Declaring an endpoint performs no I/O and does not make a source-level client/server call legal. `endpoint` is contextual here; a function/local named endpoint remains valid.

Endpoints participate in program identity, graph nodes/edges, context, archived source bundles and atomic replacement patches. `nex api` describes contracts or generates checked server/client projects and OpenAPI. Native and TypeScript backends still execute ordinary checked functions; generated client helpers construct pure request descriptors, while the browser host validates successful response data against the generated schema before callback delivery. See `docs/api.md` for complete syntax, limits, HTTP statuses, generated artifacts and the explicit 0.4 migration path.

## Builtins

- `print(value)` accepts any non-unit value and requires `io`. Strings are written as their raw text, including embedded zero bytes. Other values use a JSON-style representation, including recursive lists/structures. It adds a newline and returns `unit`.
- `assert(condition)` requires `bool`, returns `unit`, and traps with `E_ASSERT` when false.
- `as_f64(i64) -> f64` explicitly rounds an integer; `as_i64(f64) -> result<i64>` truncates with a recoverable range error.
- `len(str | list<T>) -> i64` returns a Unicode scalar count or list item count.
- `str(value) -> str` explicitly formats any non-unit value using the same representation as print, without a newline. A string's content is unchanged. Two-, three- and four-argument forms are the checked sequential text constructor described above; invalid counts trap with `E_ASSERT`.
- `bytes(list<i64>) -> result<bytes>` converts checked octets; two-, three- and four-argument forms are the checked sequential byte constructor described above. Invalid counts trap `E_ASSERT`; emitted octets outside `0..255` trap `E_RANGE`.
- `push(list<T>, T) -> list<T>` and `set(list<T>, i64, T) -> list<T>` return updated immutable lists.
- `slice(str, i64, i64) -> str` returns a checked Unicode scalar slice.
- `contains(str, str) -> bool` checks for an exact substring; the empty substring is contained in every string.
- `ok(T) -> result<T>`, `err<T>(str, str) -> result<T>`, `is_ok(result<T>) -> bool`, `unwrap(result<T>) -> T`, `error_code(result<T>) -> str`, `error_message(result<T>) -> str` implement recoverable outcomes.
- `encode_json(T:wire) -> str`, `decode_json<T:wire>(str) -> result<T>` implement the strict wire rules above.
- `read_env(str) -> result<str> !{io}` is server-only. Missing names return `NOT_FOUND`; invalid names return `VALIDATION` and invalid value encoding returns `E_UTF8`.
- `file_read_text(str) -> result<str>` and `file_write_text(str, str) -> result<bool>` are server-only and require `fs`. Their capability, path, byte-limit and HTTP boundaries are specified in [files.md](files.md).
- `store_get(str) -> result<str>`, `store_put(str, str) -> result<bool>`, `store_remove(str) -> result<bool>`, and `store_keys(str) -> result<list<str>>` are server-only and require `db`. Their resource/transaction boundaries are specified in `docs/server.md`.

Builtin names cannot be redefined. Named calls use a callable local when present; non-callable locals preserve the separate global-call namespace.

## Tests

`test fn name() -> unit { ... }` declares a test, with optional declared effects. Test functions take no parameters, return unit, and cannot be called as ordinary functions. `nex test` runs tests in all reachable modules in the interpreter and as separately built native entries, checking successful exit and identical output. Assertions specify expected behavior. `--interpreter-only` omits the native comparison.

`nex test --target web` instead compares the interpreter with generated TypeScript running in Node. It executes shared/client tests and explicitly reports server tests as skipped. Client tests require the web target for compiled execution. Browser interaction tests are a separate Playwright layer described in the web guide. Both backends preserve the arithmetic, Unicode, evaluation-order and immutable-value semantics above; JavaScript uses checked BigInt arithmetic and its garbage collector.

Use `nex test --show-values --json` to opt into bounded failure operands
and `nex contract --kind boundaries --symbol NAME --json` to generate
[boundary tests](source-contracts.md#boundary-tests) in a separate source projection.
The generator accepts concrete lists and structures composed of `i64`, `bool`,
`str` and nested values of these types. Its input size limits apply only to
test generation. Discover them with `nex describe --field source_syntax.boundary_tests --json`.

The interpreter has a configurable step budget (default 1,000,000) and a call depth limit of 256. These are evaluation resource limits and are not native program limits. Native programs currently use the host process stack.

## Graph and revision semantics

Each checked function and nominal type has a canonical structured representation. BLAKE3 hashes identify function content and program revisions. Language 0.30 uses `nex.program/18`. Retained 0.29 and 0.28 use `nex.program/17` and `nex.program/16`. Function records use `nex.function/13`, or `nex.function/14` when carrying source-contract origin/check metadata; nominal records use `nex.structure/5`, `nex.enum/4` or `nex.resource/1`. Retained language 0.27 uses program/15; historical language 0.16 uses program/14, and language 0.15 used function/12, structure/4, enum/3 and program/13. Floating expression literals store their normalized binary64 bits in the canonical value slot; decimal spelling does not alter identity. Template parameters, sorted bounds and specialization origin/arguments are explicit metadata; program identity includes checked source declarations and excludes derived instances and lifted closures. Parent canonical expressions include lambda bodies/signatures; derived closure context records owner/captures. Canonical matches include resolved case names, numeric discriminators, typed bindings and arm bodies. Comments and source locations are excluded. Reordering independent definitions or renaming an import alias does not change program identity, while changing field/case order does. Moving files without changing their logical module/dependency identities preserves semantic identity.

SQLite stores revisions, function nodes, and call edges. Local node IDs remain stable for a given logical module/local name as its body changes or another entry module imports it. Explicit identity-preserving rename is available through `nex identities --kind rename --symbol FROM --to TO --expected-revision HEAD`, including a module-qualified target move; the operator edits source and checks again. Snapshot-scoped identity reconciliation is implemented: import or check the destination source first, then use `nex identities --kind reconcile` with an expected destination HEAD. It records checked references between namespaces/revisions while preserving destination IDs; import alone does not adopt foreign IDs. See [graph identities](graph.md) for page bounds and resolution. Every current revision archives all reachable source files in a `nex.sources/1` bundle. Building a stored revision does not reload live files, package roots or dependency locks. A revision retains its first source projection; whitespace-only edits can share the semantic revision. Build keys also include the actual source bundle so debug locations are refreshed.

Graph import reparses and checks every archived source and verifies its revision. Imported derived AST data is informational and never trusted as executable compiler input. See `docs/protocol.md` for optimistic graph updates and source materialization.

Revision identity includes the language version. Graph database schema 1 upgrades preserve old sources, marking their language as 0.1; the current database schema is 4; supported schema 1–3 upgrades preserve rows and local IDs and establish an explicit HEAD journal base. Stored 0.1/0.2 single-file sources remain exportable and are wrapped as a one-file bundle for migration; 0.3/0.4/0.5/0.6/0.7/0.8/0.9/0.10/0.11/0.12/0.13/0.14/0.15 bundles remain complete archived bundles. `nex migrate` explicitly reparses/checks archived sources under current language 0.28, creates a current revision and preserves history and existing local function IDs (see the [current migration guide](source-contract-migration.md)); `nex migrate GRAPH.json` adopts checked sources from an older exported graph. Re-export the current revision for a new manifest/lock. Review and regenerate task/proof snapshots and pinned test hashes under the new language, retaining their reviewed acceptance properties. Old receipts/debug frames require their matching archived compiler/resources (language 0.5 uses toolchain 0.15; language 0.6 uses 0.16; language 0.7 uses 0.20; language 0.8 uses 0.21; language 0.9 uses 0.22; language 0.10 uses 0.23). Migration does not rewrite old receipts, prove an old claimed hash or silently change acceptance intent. Ordinary import requires a current-language `nex.graph/2` bundle and a matching recomputed revision.

## Native debug representation

Toolchain 0.8 preserves NEX parameter/local names, scalar aliases and lexical scopes in DWARF. Heap-backed types remain aliases for actual runtime handle pointers; matching LLDB previews inspect immutable strings, lists, records and results without calling the application. Debug parameter storage borrows the same value and does not create an owned handle. These are tooling changes with no source-language migration or changes to checked execution semantics. See [debugging.md](debugging.md) for LLDB/DAP and the remaining expression/platform limits.

## Stopped-frame expressions

Toolchains 0.13 and 0.14 evaluate pure NEX expressions over exact typed stopped-frame snapshots in a separate reference-interpreter process. It reuses source expression syntax, import visibility, nominal types, effect/realm checks and execution rules; it does not run code or modify values in the inferior. Demand-driven list/record/result reads preserve pure helper calls, dynamic indexing and short-circuit behavior. The `inspect`/LLDB/DAP tools and their bounded snapshot protocols do not change language 0.5 or graph revisions. See [expressions.md](expressions.md) for wire values, selected frames, limits and editor adapter configuration.

## Native profiling

Toolchain 0.10 instruments reachable native function calls and managed shallow allocation pools in profile builds, without changing language 0.5 effects or observable execution rules. Reports attribute measured function content to the selected graph revision and node IDs; optional Tracy CPU zones use the same names and frozen source locations. Debug/release output and the reference interpreter/TypeScript semantics are unchanged. See [profiling.md](profiling.md) for wall-time definitions, overhead, bounds and remaining browser/GPU coverage.

## Executable contract projection (toolchains 0.152–0.156)

`nex contract --kind runtime` explicitly produces a separately checked source
revision with pre/post assertions and selected while invariant/ranking
checks. Concrete roots retain their original types, realms and effects;
pre/post predicates are ordinary bool expressions checked without inherited
effects, including pure helpers and immutable value observations. Escaping source
errors, fatal outcomes and cancellation skip postconditions; ordinary Result
errors reach them. Loop rules use visible scalar bindings and private pure head helpers;
early return/source errors do not create a back edge. It uses existing function/assert syntax,
ordinary checked traps and all three existing execution backends; it adds no
keywords, semantic format or language migration. Source bodies retain their return
boundary, so postconditions run after normal `finally` return replacement.
Toolchain0.156 also projects source generic templates, retaining parameter bounds
and constructor kinds. Predicates must check parametrically without inherited
effects, and all generated specializations use the guarded template. Derived
instances cannot be selected for direct replacement. Existing receipt families
remain unchanged; generic projections use candidate/session4 with original type
parameter metadata. This extends runtime projection without extending scalar Z3
proof support or changing source grammar, canonical formats or language0.27.
Original source/history remain intact. This feature does not insert checks merely
because a verification JSON exists. Scope, diagnostics, receipt and overhead are
specified in [runtime-contracts.md](runtime-contracts.md).

## Verification metadata

Toolchain 0.11 adds snapshot-bound scalar contracts as separate `nex.verification-contracts/1` JSON documents. `nex verify` checks the selected pure i64/bool/unit functions with Z3, including checked arithmetic, assertions and explicitly annotated inductive loops/rankings. Source grammar, language 0.5 revisions and execution semantics are unchanged. Proof results do not remove runtime checks or automatically enforce JSON pre/postconditions; see [verification.md](verification.md) for assumptions, statuses and the compiler/runtime trust boundary.

Toolchain 0.12 links external `nex.task/1` acceptance criteria to source candidates, graph definitions and explicit checks. `nex test --symbol NAME` selects a single actual test. Task contracts add no source keywords or runtime pre/postconditions. See [tasks.md](tasks.md) for intent guards, static linkage, evidence and replay limits.

## Operation metadata

Toolchain 0.15 derives typed parameter/block/statement/expression nodes from the checked program without changing source syntax, language 0.5 or semantic revision identity. Their local persistent IDs, content hashes and deterministic source sites are separate. See [operations.md](operations.md) for matching, lexical references, paged context, diagnostics, source hashes and migration.

## Whole-file task writes (0.23)

Private023 static/shared continuations use separately versioned ABI4 provider
records and explicit image write requirements; retained ABI3 records are never
widened. See [the private provider contract](task-write-providers.md). Public023
selection, captured delivery and matching SDK/platform gates remain separate.

The shared migration preflight now verifies genuine022 history for an explicit
private023 target. Ordinary live synchronization cannot change graph HEAD
language implicitly, including when racing an explicit migration; it rejects
the mismatch before a writable Store initializes an old schema. This does not
publish023. Read [the history contract](task-write-migration.md).

The ordinary project/CLI language remains0.22. An explicit internal0.23
parse/bundle prototype suspends server task/fs `file_write_text` and
`file_write_bytes` with their existing `result<bool>` types. It preserves strict
UTF-8, immutable snapshots, left-to-right evaluation, lazy branches, local `?`,
explicit revocable authority and physical cleanup. Public022 execution still
rejects these task writes. The prototype's contract, ABI4 boundary and required
explicit history-preserving migration are in
[task-file-writes-prototype.md](task-file-writes-prototype.md). It is not public
language enablement or completed SDK/platform/provider delivery.

## Scoped files in tasks (0.30)

In a server function declaring both `task` and `fs`, direct calls to the
bundled `std/fs.nex` metadata helpers use the task's captured FileScope.
The same helpers remain callable from synchronous `fs` code. User-defined
filesystem helpers called by a task still need both effects. The task-only
`fs::publish(path, data)` operation replaces a regular file atomically.
See [limits and cancellation](files.md#publishing-binary-data-from-a-task).

## Text-file effects (0.12)

`file_read_text(str) -> result<str>` and `file_write_text(str,str) -> result<bool>`
require a server function and the distinct `fs` effect. Their arguments evaluate
once, left to right; results are ordinary immutable owned values. The host
provides an explicit directory capability, read-only by default. File paths and
strict UTF-8 text have bounded validation, and writes publish complete replacements.
These operations cannot be reached by client/shared code or pure watches/proofs.
The interpreter and native runtime use the same adapter; TypeScript emits no
server implementation. Full path/capability/HTTP/cancellation and atomicity rules
are normative in [files.md](files.md).

Language 0.11 sources require explicit `nex migrate` and may conflict with the new
builtin names. Rejected migrations leave HEAD/history unchanged; repair an
exported candidate explicitly and retain the original archive. Keep SDK 0.29 for
0.11 receipts/frames. Function/9 and program/10 shapes remain, but language 0.12
changes program revision identity. Preserve unchanged logical node IDs and review
new task/proof pins without changing their acceptance properties.

## Immutable binary values (0.13)

`bytes` is distinct from Unicode `str` and `list<i64>`. It can occur in generic
models, lists, results, callbacks and immutable snapshot captures in every realm.
Copies and slices retain immutable owners; no pointer or descriptor is a source
value. `bytes` is contextual in type positions. Definitions and generic parameters
cannot use that name; ordinary locals/fields and qualified import aliases can.
The codec and file intrinsic names below are reserved for definitions like other
builtins. Intrinsics cannot be taken as function references; wrap them in checked
ordinary functions/lambdas.

| Operation | Result and failures |
|---|---|
| `bytes(list<i64>) -> result<bytes>` | Copies values; returns `E_RANGE` for an octet outside 0..255 |
| `utf8_bytes(str) -> bytes` | Exact UTF-8 encoding, preserving NUL, BOM and normalization |
| `decode_utf8(bytes) -> result<str>` | Strict scalar decoding; returns `E_UTF8` for malformed input |
| `encode_base64(bytes) -> str` | Canonical padded base64 with ordinary `A..Z a..z 0..9 + /` alphabet |
| `decode_base64(str) -> result<bytes>` | Returns `E_BASE64` for noncanonical input |
| `len(bytes) -> i64` | Number of octets |
| `value[index] -> i64` | Octet 0..255; traps `E_BOUNDS` for an invalid index |
| `slice(bytes,start,count) -> bytes` | Checked octet range; traps `E_BOUNDS` |
| `push(bytes,octet) -> bytes` | Immutable append; traps `E_RANGE` for an invalid octet |
| `set(bytes,index,octet) -> bytes` | Immutable replacement; checks index before octet range |
| `bytes + bytes -> bytes` | Immutable concatenation with checked size |

Operands and arguments still evaluate once, left to right. Invalid sizes fail
with `E_LIMIT`; allocation failure is not a recoverable codec/range error.
Equality is structural; bytes satisfy `add` and `wire`, without `ordered`,
`number` or `integer`. There is no implicit conversion to/from text or lists.
There are no byte literals or byte patterns; use construction/codecs, a binding
and guards. Existing string indexing/slicing still counts Unicode scalars.

Strict UTF-8 rejects overlong encodings, surrogate code points, truncation and
values above U+10FFFF. `decode_utf8` reports `E_UTF8` with `invalid UTF-8 string`
for invalid leading/continuation bytes or truncation, and `invalid Unicode scalar`
for overlong scalar encodings, surrogates or values above U+10FFFF. A leading BOM is preserved. Base64 rejects whitespace,
URL-safe alphabet, missing/excess/interior padding and nonzero unused bits.
`str`/`print` of a byte value uses its quoted base64 representation; the explicit
encoder returns the unquoted string.

Typed JSON maps bytes to a base64 JSON string and returns `E_JSON` for invalid
wire encodings. The `nex.wire/2` primitive descriptor is `"bytes"`; nominal types
remain object descriptors such as `{"record":"bytes"}`, preserving historical
schema meanings. Existing JSON byte/node/depth limits still apply, including
quotes and padding. At most 786429 raw octets fit as a standalone 1 MiB JSON
value; wrappers can reduce that bound. API generation preserves bytes in checked
models and describes `contentEncoding: base64` in OpenAPI; runtime validation is
strict. Codecs do not introduce OpenSSL or Node-only dependencies.

`file_read_bytes(str) -> result<bytes>` and
`file_write_bytes(str,bytes) -> result<bool>` require server realm and `fs`.
They use the same explicit directory capability, 1 MiB data limit, path checks,
read-only defaults, pinned roots, atomic replacement, cancellation cleanup and
HTTP isolation as text files. Binary reads accept arbitrary octets. Text reads
retain strict UTF-8. See [files.md](files.md).

Debuggers expose bounded byte previews and paged i64 octets. Pure watches can
request a byte length, selected index or small slice without reading siblings.
Partial slices select at most 255 octets and share the frame's 256-capture budget;
a bounded whole-value capture can support larger slices. Whole-value operations
and formatting still require a complete bounded capture. Snapshot codecs reject
malformed base64 and inconsistent aliased byte captures. Integer/boolean proofs
explicitly reject binary operations; they do not certify bytes/codecs/files.

Language 0.12 archives require explicit `nex migrate`. New reserved function,
nominal and generic parameter conflicts reject without moving HEAD. Repair an
exported candidate explicitly; preserve old sources/SQL/history and unchanged
logical IDs. Keep SDK 0.30/0.32 for their original frames/receipts. Language 0.13
uses function/10 and program/11. Current 0.14 uses function/11 and program/12; regenerate snapshot metadata while retaining
reviewed task tests and formal properties. Platform/matrix validation status is
separate from this specification and remains recorded in `STATUS.md`.

Toolchain 0.46 adds [native failure metadata](native-diagnostics.md) without
changing these language semantics. Mapped native traps identify the checked
operation and exact source/build snapshot; metadata does not authenticate
arbitrary native code or identify an instruction inside an external module.

Toolchain 0.47 lowers checked `i64` arithmetic directly into MLIR/LLVM scalar
operations, with the same runtime failure behavior and operation identities.
Signed overflow and division faults remain checked; `MIN % -1` remains zero.
Assertions evaluate their argument once and retain the same failure behavior.
Evaluation order and floating-point environment rules are unchanged. This
changes code generation, not language 0.15 or its canonical source formats.


Toolchain 0.48 adds nonsemantic expression/statement/pattern syntax ranges and
revision/source-checked operation edits; see [the operation guide](operations.md).
Diagnostic source points, canonical definitions, language 0.15 and operation
identity policy 1 are retained. Parser recursion across statements/expressions
and each expression tree/postfix/binary chain are bounded to 256 levels/operations, producing
`E_PARSE_LIMIT`. These resource bounds also apply to standalone patch fragments.

Toolchain 0.52 can attach captured-input context to parser/binder/checker errors.
See [frontend diagnostics](frontend-diagnostics.md) for byte positions, partial
source closures and fragment scope. Source grammar/canonical forms are unchanged.

## Archived discovery tools (toolchain 0.53)

Source semantics remain language 0.15. The development toolchain adds bounded
literal declaration search and directed static dependency-radius queries over
retained checked source. See [queries](queries.md), machine capability discovery
and the matching model-independent schema. Derived instances remain distinct
from editable source templates. These tools do not imply new syntax or source
execution; static references do not prove dynamic coverage.

## Stopped-string range tools (toolchain0.54)

Source semantics, canonical forms and language 0.15 remain unchanged. Debugger
string shapes count Unicode scalars; bounded text_range captures let the isolated
watch interpreter index/slice held strings without materializing their whole
value. These captures are debugger data, not source string constructors or
execution authority. See [the string debugger guide](string-debug.md).

Toolchain 0.66 adds checked source analysis and a development stdio language server (see lsp.md). They use the existing checker with explicit source overlays and add no syntax, effects, runtime behavior, canonical-format change or migration.

Toolchain 0.67 adds a VS Code client for the existing readonly analysis/LSP interface. Editor diagnostics, hover/navigation and text synchronization introduce no source syntax, effects, runtime ABI, canonical-format change or language migration. See editor.md.

Toolchain0.71 introduces an additive external project-build description (`nex.project-build/1`) and checked component/import architecture. It does not change source language0.16, canonical identities, existing `nex.project/1`, interpreter/MLIR/TypeScript semantics or graph history. Read [project builds](project-build.md) for actual artifact kinds and pending linkage/concurrency/accelerator work.

### Ordered CPU mapping (0.18)

`parallel_map(items, callback, workers)` produces `list<U>` from `list<T>` and
a one-argument value-returning `fn(T)->U`. The callback must have no effects and
must belong to shared or the caller's realm. Arguments evaluate once in source
order. Explicit file-bearing input/output/callback types are rejected; hidden
files in opaque immutable captures are rejected at runtime before callbacks start.
Results retain input order; ordinary checked failures select the lowest failing
index after the group joins. Global cancellation, budget/deadline exhaustion and
memory failure take precedence. A `result` error is a value, not a group trap.
The 2.0 native runtime uses a bounded pool per coordinator and joins all
work before returning a result. Idle workers can steal unclaimed indices.
Nested groups reuse their worker. Hosted groups inherit request control. The reference and synchronous
TypeScript implementations evaluate serially and provide no parallelism claim.
See [the full contract](concurrency-design.md) for limits, scheduling, resources,
validation status and remaining browser/async/accelerator work. `parallel_map`
is newly reserved for declaration names; migration from genuine0.17 is explicit
and history-preserving, and conflicting old names require a reviewed repair.

## Task/FFI calls and owned values (0.22)

Ordinary CLI source supports authorized server task/ffi callbacks and direct
checked extern calls. Copied typed data uses bounded byte snapshots; genuine
resources use a separate typed owner table. Source values, borrowed payloads,
frames and C tokens never enter a generic byte completion. Callables, files and
task authority cannot cross that FFI transport. Resource captures/results and
channels use mandatory dynamic ancestry checks and atomic promotion. An already
closed channel validates without extending resource ownership. Pure snapshots
do not request logical resource authority. Physical FFI/module/request grants
and execution cancellation remain independent checks. Read the
[complete contract](task-foreign-prototype.md) and use explicit history-preserving
`nex migrate` for older graphs. Broader IO, device ownership and matching current
SDK/platform delivery remain pending.
# Native HTTP task adapter (toolchain0.134.4)

Language0.24 native debug/release server builds accept the existing checked
`server fn handle(std::http::Request)->std::http::Response` signature with
task and supported fs effects. This is an execution adapter, without new
syntax, canonical identity or language migration. The existing HTTP request
owns the shared budget, deadline, cancellation, authenticated identity and
resource cleanup; its joined executor cannot mint another request budget.
Operator-configured file grants remain explicit. Socket transport and SQLite
are still blocking; async task network/DB, task HTTP provider images and
task HTTP profiling/debugging remain pending. Read server.md for limits and
scope. Retained older task-language server targets remain unsupported until
explicit history-preserving migration to0.24.


## Source contracts in language0.28

Ordinary source functions accept pure `requires(expr)` and `ensures(value=>expr)`
clauses after their effects. Unit postconditions omit the result binder.
Requires run before the body; ensures run on the final normal result after
normal finalizers. Escaping source errors, fatal traps, cancellation and deadlines
skip postconditions. Result errors remain ordinary completed values. Checks stay
in release code and false clauses trap with `E_ASSERT` at their source location.
Generic clauses check parametrically under the original bounds and constructor
kinds, including unused templates. Parameters remain immutable snapshots.

A while loop may declare one or more `invariant(expr)` clauses followed by one
`decreases(i64_expr)`. Entry and normal back-edge invariants, nonnegative iteration
rankings and strict decrease are runtime checked. They observe the surrounding
bindings, independently of body-local shadows. The four clause names remain
ordinary identifiers outside these positions. Clauses do not extend the bounded
proof engine automatically. See [the exact semantics](source-contracts.md) and
the normative [grammar](grammar.ebnf).

Source support is distinct from full regression, installed SDK and platform
acceptance. The published0.156 SDK uses027 and does not accept these clauses.
