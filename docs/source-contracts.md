# Source contracts

Source contracts were introduced in language 0.28. Discover
`source_contracts.public_enabled` and the selected language before using it.
The [0.159 Mac development SDK](releases/0.159.0.json) accepts language 0.28
and has completed full regression and installed qualification. Other platforms
retain separate acceptance requirements.
Use [guarded migration](source-contract-migration.md) for existing027 histories.

An ordinary named source function can declare ordered clauses after its effects:

~~~nex
fn increment(x:i64)->i64
  requires(x>=0)
  ensures(value=>value==x+1)
{ return x+1; }

fn observe(text:str)->unit !{io}
  requires(len(text)>0)
  ensures(len(text)>0)
{ print(text); }
~~~

For a non-unit result, each ensures clause introduces its own immutable result
binding before =>. It cannot shadow a parameter. A unit ensures clause has no
result binder. Clauses see original immutable parameters and the final normal
result, not body locals. Requires and ensures expressions must be pure bool
expressions. They retain the declaration's generic bounds, constructor kinds,
realm, lexical type aliases and visibility. They do not inherit its effects.
Unused generic declarations must also check parametrically.

The frontend uses private static helpers and ordinary checked assertions.
Preconditions execute before the original body. A separate ordinary call retains
the body's return, Result propagation and finally boundary. Postconditions run
after normal finalizers and return replacement. A Result error is a completed
result and reaches postconditions. An escaping source error, trap, cancellation
or deadline skips them. A false clause traps with E_ASSERT at its clause source location. Ordinary predicate
overflow/division/bounds traps retain their diagnostics. Checks remain in release
code. Recursive calls, indirect references and future generic instantiations use
the guarded declaration. This is runtime checking; Z3 proof support is unchanged.

Annotated loops require one or more invariants and one i64 ranking:

~~~nex
var i:i64=0;
var values:list<str>=[];
while i<3
  invariant(i>=0 && i<=3)
  invariant(len(values)==i)
  decreases(3-i)
{
  values=values+["item"];
  i=i+1;
}
~~~

Invariants run at entry, even when the first condition is false, and after each
normally completed body, before the next condition. The ranking is saved once
after a true condition and must be nonnegative. The next normal back edge must
strictly decrease it, including an edge whose following condition is false.
A negative final ranking can therefore be accepted when that condition is false.
Initial false conditions do not evaluate the ranking. Checks observe enclosing
bindings; body-local shadows do not replace them. Normal body finalizers run
before back-edge observations. Early returns and escaping source errors bypass
the back edge. Loop observations can use ordinary pure values; direct Result
propagation cannot escape the observation's independent non-returning boundary.
The existing JSON runtime projection keeps its documented scalar loop subset.

requires, ensures, invariant and decreases remain ordinary identifiers outside
these positions. No extern, trait-signature or lambda contract inheritance is
introduced. Each list has at most64 clauses, each expression at most4096 UTF-8
bytes, in addition to ordinary parser/type/execution limits. Generated helper
names avoid every identifier in their unit. Their bodies have no editable
physical declaration; source edits target the original declaration.

Language028 uses nex.program/16. New contract declarations/helpers extend their
function identity with nex.function/14; loop purity markers also participate
in canonical identity. Retained027 keeps its parser and nex.program/15.
The ordinary working compiler selects028. Explicit
preflightGraphMigration/applyGraphMigration can recheck an archived027 origin
with target Contracts028 and an optional reviewed nex.migration-candidate/1.
They retain old revisions, namespaces and local IDs; replacing a version field
does not migrate a graph. Physical export remains separate.

Observable native/reference/TaskIR/TypeScript, rejected-source and genuine027
history checks are included in the versioned Mac acceptance. The delivery receipt
also records source-free SDK, debugger, project/provider and browser checks.
Current Windows/Linux and broader device acceptance remain separate gates. Generated calls and
assertions affect source profiles and execution budgets; no zero-cost claim is made.

## Version-selected project delivery candidate0.158

ProjectBuildOptions::sourceLanguage=Contracts028 selects the same028 checker for
all source/static/shared/mixed components. The source version remains explicit
in manifests, provider records, capture and replay. ABI7 typed packets remain
unchanged;027 record shapes stay intact. The028 native cohort also binds its
source version, so an older library cannot be relabelled as a028 dependency.
Static/dynamic images, profiling, debug source unions and archive-restored
source keep their existing ownership and exact-input checks. TypeScript task
test execution selects the checked typed scheduler for both027 and028.

The [scoped macOS delivery receipt](evidence/source-contract-delivery-0.158.0.json)
records28 component/capture/profile/package cases,8 actual LLDB/NEX-DAP or DWARF
cases and136 provider-record checks. Production async and pure Workers passed75
cases across Chromium, Firefox and WebKit, including pre/post failure boundaries
and subsequent recovery, with no skipped or flaky tests. The packaged mixed
native application also ran with its original source and build cache absent.

This is an explicit C++ delivery candidate. Its version-selected integration is now used by the ordinary028 CLI. Matching
full integrated regression, source-free installed
SDK acceptance and current Windows/Linux/device acceptance remain required
independently.

## Detached-contract composition in the0.159 working source

The version-selected C++ projection retains the original program language in
its template, intent hash and rechecked candidate. Physical clause intervals
are derived metadata and do not change retained027 or028 canonical identities.
The original declaration keeps its source clauses; the added private body does
not copy them. Original loop coordinates remain discoverable through the checked
wrapper/body relation. Synthetic ranking locals are excluded from detached
source observations. A reviewed scalar JSON loop annotation can follow that
relation in the existing bounded proof engine; inline annotations alone request
runtime checks. The [scoped composition receipt](evidence/source-contract-composition-0.159.0.json)
records9 cases, including14 native O0/O2 executions, AST/TaskIR/Node agreement,
strict TypeScript, an explicit scalar-loop proof and cross-language refusal.
All seven retained contract/verification/migration groups also passed. Full
integrated regression and installed delivery remain required before ordinary028
activation is accepted as an SDK release; the working compiler selects028.

## Boundary tests

For a development compiler that advertises `source_syntax`, run the following
in [the transfers example](../examples/source-syntax/README.md).

```sh
nex contract --kind boundaries --symbol transfers::fee --json
nex contract --kind boundaries --symbol transfers::fee --directory candidate --json
cd candidate
nex test --symbol transfers::nex_boundaries_fee --json
```

The first command returns input cases and a type-checked test in `source`.
Without `--json` the command prints the test source. The second command
exports a checked project and dependency lock into a new or empty directory.
Use the returned `test_argv` there. The generated test has a unique name in
the original function's module and realm, so it can also call private code.
The input project keeps its original source. Ordinary source synchronization
can save that source to the graph, but the generated test is never saved
to the original HEAD.

Select a pure, non-generic project function with at least one source
contract and one to eight parameters. Run
`nex describe --field source_syntax.boundary_tests --json` on the compiler
that will generate the tests. In builds with aggregate input support, the
following types compose recursively.

| Input | Probes when permitted by `requires` |
| --- | --- |
| `i64` and `bool` | Feasible extrema, −1, 0, 1 and both truth values |
| `str` | Empty text, one and two Unicode scalars, feasible length extrema and their neighbours, a quote, NUL, 🌍 and U+10FFFF |
| `list<T>` | Empty, singleton and two-element lists, feasible length extrema and their neighbours, element boundaries, equal and distinct pairs |
| Concrete structure | Each field in declaration order, including imported structures and concrete generic instantiations |

For example, `nex contract --kind boundaries --symbol transfers::net --json`
generates `Transfer` values with integer amounts in `0..10000` and string
fields. The JSON report represents an `i64` as a decimal string, a list as
an array and a structure as an object. Generated NEX calls use the declared
types to distinguish integer literals from quoted text. Structure constructors
must be visible in the selected module.

The solver checks all `requires` clauses with checked arithmetic, defined
indexing and short-circuit evaluation. It understands `len`, fields, nested
indices including expressions like `xs[len(xs)-1]`, and equality against
literals. A guard like `len(xs)==0 || xs[0].points>=0` allows the empty case.
An unguarded read of `xs[0]` excludes it. Equality between two independent
symbolic collections, arbitrary string operations and unsupported precondition
calls produce `E_CONTRACT`. Lists must have concrete element types. Enums,
resources, `result<T>` and `f64` are outside the input set.

Generation probes the first element recursively. Conditions can constrain
any index. Unobserved positions use defaults such as zero, false, empty
containers or the character `a`. The solver also probes reachable comparisons
at equality and one unit on either side, within a budget of 24 edge probes.
For `fee` the distinct inputs are 0, 1, 9999 and 10000.

Read `input_limits` in the report. Each string is bounded to 4,096 Unicode
scalars and each list to 256 elements. The generator allows 12 levels of
nesting, 256 type nodes across parameters, 16,384 value nodes per case and
160 distinct cases totalling at most 512 KiB of compact input JSON.
These are sampling limits. A maximum under these bounds can be smaller than
the largest value allowed by the program. Impossible preconditions, a missing
feasible value within the bounds or an exhausted precondition budget produce
`E_CONTRACT` before any test project is exported.

The generator then explores supported paths through the body, including
`if`, guarded scalar `match` arms, string patterns, field reads, bounds checks
and pure calls. It searches
for inputs that violate assertions, checked arithmetic or postconditions.
For example, if the body returns the wrong value only at `n == 5000`, an
`ensures(r => r == n)` clause can yield a counterexample at 5000 even
when both endpoints pass.

Every `counterexamples` entry includes the input, check kind, code and source
location. Its input also appears in the deduplicated `cases`. The generator
attempts at most 32 branch probes and 64 checks for violations. Loop sampling
follows up to four iterations. Loops, unsupported bodies and exhausted body
budgets set `body_analysis.status` to `partial` and preserve available cases.
The report counts the probes actually completed. A function returning
`result<str>` can still receive boundary inputs when its result is outside
symbolic body analysis. Execute the generated test to run its postconditions.
The scalar proof subset of `nex verify` is unchanged.

An `explored` status and an empty counterexample list do not prove correctness.
The generator checks the test source without executing it. Run `test_argv`
to confirm a candidate failure. With only preconditions, add domain-specific
assertions for the expected output.
