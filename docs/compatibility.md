# Versions, compatibility and explicit migration

[Условия совместимости 1.x на русском](compatibility.ru.md)

The compiler in `main` uses source language 0.30 for ordinary development,
including projects without a declared language. `nex init` writes `"language":
"0.30"`. The compiler retains 0.28 and 0.29 for inspecting and migrating
archived graphs. SDK 1.2.0 release archives still provide the older modes.
Query the selected compiler with `nex describe --field project_languages --json`
or `nex describe --field archived_project_languages --json`. The current graph
schema is 4. See [the language specification](language.md) for the formats.

## Upgrading from SDK 2.4.0 to 2.5.0

Keep `"language": "0.30"`. Start with `nex doctor --json` and `nex dep verify --json` in the existing project. Run its tests before changing dependency pins. Rebuild native artifacts and check the target and ABI of each external module before granting it. Compiler optimizations and native libraries can affect timing and binary layout. The [comparison report](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/compatibility.json) records the checked projects and APIs for each standard host. The historical 1.x contract below applies to that release series.

## Physical projects and libraries

```json
{
  "schema": "nex.project/1",
  "language": "0.30",
  "entry": "main.nex",
  "libraries": { "numbers": "./vendor/numbers" }
}
```

SDK 1.4.0 advertises optional 0.30 source forms through
`nex describe --field source_syntax --json`. Check the selected compiler
before using these forms. An older SDK can have the same language number
without supporting the extensions. Existing 0.28 and 0.29 archives retain
their own syntax rules.

SDK 1.4.0 retains the exact SDK 1.3.0 sources of changed standard modules
under `lib/locked/1.3.0`. For a built-in `std/` import, the loader uses a
retained file only when its source hash matches the project's `nex.lock.json`.
It still checks the module name and every loaded dependency. An unknown pin
fails with `E_LOCK`. Explicit `libraries.std` paths keep their own sources.
To adopt the current library, run `nex lock`, review the lock changes and
run the project's tests. Existing graph revisions retain their original bytes.

New projects created by this build set `"strict_results": true` in the root
`nex.json`. To adopt this in an existing project, run `nex check --strict --json`,
address each [unused result](language.md#unused-results), and enable the flag.
An absent or false flag leaves these diagnostics as warnings in `nex check`.
The destination's policy applies when accepting new source via `apply` or
`import`. This policy does not change semantic identities or travel
with a frozen source bundle. Use `nex check --revision HEAD --strict --json`
to check a stored 0.30 revision explicitly.

An explicit project `language` must be 0.30 for ordinary development. Earlier
versions return `E_LANGUAGE_VERSION` before
physical source is parsed. Ordinary file commands validate root metadata before
opening or upgrading the graph database, so a rejected old root project remains
available to its matching SDK. Task initialization also checks source before
opening its store; task checks preflight root metadata when they select physical
program inputs. Explicit archived task candidates and frozen replay remain
independent of physical project metadata.

Configured libraries are directories of source. If a reachable configured
library has its own `nex.json`, its declared language/schema is checked before
reading its module source. An unused configured directory is not loaded. The
entry project's library mapping remains the authority for package resolution;
nested library mappings do not replace it. There is no implicit mixed-language
compilation. Migrate/export an old library separately and point the reviewed
root mapping at its current source. The matching SDK supplies ordinary standard
library sources. Archived bundles already include their required library source.

An explicit `schema` must be `nex.project/1`. Invalid schema/metadata types,
empty version/entry strings and NUL return `E_MANIFEST`. A declared language is
limited to 32 UTF-8 bytes. `libraries` maps identifier names to nonempty paths.
The compiler still accepts legacy omitted schema/language fields; omitted
language selects the compiler fallback. New projects should always declare
schema and language. Extra editor metadata
is permitted. An entry is required when a command does not receive a source
file. Normal source-root/import containment and dependency locks still apply.

## Archived source and the physical projection

`graph`, `history`, `changes`, archived `context`, `doc`, `export`, `snapshot`
and `recover` can read retained 0.28 and 0.29 graphs. Build, test and evaluation
require a 0.30 revision. Migrate the saved source explicitly to create one.
Migration appends the checked target revision and preserves the original
revisions, local IDs, namespace and physical files. Export the result to review
the 0.30 source, manifest and dependency lock. To continue in the original
working directory with its history, use the reviewed source and 0.30 setting
there and regenerate the dependency lock with the migrated source.

Use a matching SDK to establish the source graph if it has never been checked.
From the existing project, review the migration before applying it.

```sh
nex snapshot --directory ../before-migration --json
nex migrate --language-version 0.30 --kind plan --json
nex migrate --language-version 0.30 --expected-revision OLD_HEAD --json
nex export --revision HEAD --directory ../project030 --json
cd ../project030
nex check --json
nex test --json
```

The plan reports the expected HEAD, the origin's checked identity and any target
diagnostic. For a reserved-name conflict, edit the sources in the returned
candidate and apply with `--candidate FILE`. A graph export can also be supplied
as `nex migrate archived-graph.json --language-version 0.30`. For target 0.30,
an export of a retained revision must agree with its stored source snapshot.
The compiler verifies the old revision against its retained snapshot before checking the
supplied repair under the selected target. See
[0.30 migration](references030.md#guarded-migration) and
[snapshot and recovery](snapshots.md).

Migration is an explicit recheck under current semantics, not proof of semantic
equivalence for every historical program. Review diagnostics and acceptance
criteria. Old reserved names may require repairs to an exported candidate.
Keep original archives and regenerate reviewed task/proof pins for the accepted
new revision; do not weaken requirements to make a migration pass.

## Separate compatibility boundaries

| Artifact | Current policy |
| --- | --- |
| Source language | 0.30 for ordinary projects. Retained 0.28 and 0.29 graphs can be inspected and explicitly migrated to 0.30. |
| Project manifest | `nex.project/1`; legacy omitted metadata accepted; unknown declared schema rejected. |
| Local graph database | Current schema 4; supported schema 1–3 upgrades retain rows/IDs and an explicit journal base. Old tools must use their original compatible database. |
| Graph/source export | Versioned JSON with source language and exact bundle. Import derives destination-local IDs; complete graph recovery preserves lineage. |
| Tasks, proof contracts, debug frames | Preserve recorded schema/language/revision/source/build identities. Retain matching tools; no blanket promise of cross-SDK replay. |
| Native host/runtime | Use the matching SDK and checked ABI/signature/pin contracts. Current experimental C ABI has a retained ABI-1 prefix; this does not certify all cross-version binaries. |
| Native builds and SDK distribution | Compiler/dependency/target identities and measured execution scope remain explicit. Cross-build success is not platform execution evidence. |

Toolchain version numbers do not replace these independent format identities.
Never infer compatibility from a shared major/minor number alone. JSON Schema
checks document shape; the installed compiler enforces version, graph and
semantic rules. Broader stable-ABI, platform/device and reproducible-distribution
validation remains pending as recorded in `STATUS.md` and `PLAN.md`.

## Compatibility target for 1.0

The beta qualifies the documented 0.30 source behavior and supported SDK
platforms. The 1.x compatibility promise starts with the 1.0 release. A program
using documented 0.30 syntax and stable standard-library APIs should continue
to check and retain its specified behavior on later 1.x toolchains. It can be
rebuilt with the SDK for its target. The promise covers explicit 0.30 project
selection, graph export and snapshot recovery, with retained revision IDs and
source versions. A later language mode that changes meaning must be opt-in and
offer an explicit, guarded migration.

The 1.0 release notes identify the stable APIs, CLI and JSON schemas covered by
that promise. The [CLI contract](cli-consumer-contract.md) specifies
the fields read by a tool that creates, checks, tests and runs a native project.
The [standard-library contract](stdlib-source-compatibility.md) identifies
the public signatures and constructor fields used by existing source programs.
Native components, task/debugger records and external providers
keep their own versioned compatibility contracts. Use their matching SDK and
runtime when the release notes require them. GPU and NPU support is listed by
qualified provider and device.

For SDK 1.0.0, each host was tested against its published 0.281.0 beta.
The report records the archive pair, graph recovery, standard-library and CLI
checks for each host. [Beta archives](https://github.com/sae-ru/NEX/releases/tag/v0.281.0) · [Compatibility report](https://github.com/sae-ru/NEX/releases/download/v1.0.0/compatibility.json)

To build the Windows x64 SDK from either release tag, apply the release's packaging script and session DLL test before the CMake build. [Windows source-build instructions](sdk-build.md#building-the-windows-sdk-from-the-02810-or-100-release-tag)

### Checking a proposed host SDK against a published beta

Run the comparison on the OS and CPU for which you downloaded the archives.
Use the `v1.0.0` source checkout so the runner and web dependency lock come
from the release. From the checkout root, create `downloads/beta/` and
`downloads/stable/`. Save these two files from each release.

| Release | Save in | Download from Assets |
|---|---|---|
| [0.281.0 beta](https://github.com/sae-ru/NEX/releases/tag/v0.281.0) | `downloads/beta/` | `qualification.json` and your host's SDK archive |
| [1.0.0](https://github.com/sae-ru/NEX/releases/tag/v1.0.0) | `downloads/stable/` | `qualification.json` and the SDK archive for the same host |

Rename each local SDK archive to `sdk.tar.gz`. The runner selects the platform
by file length and SHA256, restores each archive in its own directory and
checks the compiler host, checksum and file inventory. The report records both
archive hashes, both qualification hashes and both compiler identities.
The earlier, macOS-only 0.280.1 release has its own [delivery record](releases/0.280.1.json).

The archive comparison runs the 0.30 agreement corpus with the restored
candidate compiler. Set `NEX_TSC` to the pinned TypeScript compiler and
`NEX_NODE` to Node. It uses the corpora shipped by the two SDKs and runs
identical manifests and source files once. Once a baseline ships a corpus,
the candidate must also include one. When both SDKs predate the packaged
corpus the runner uses the compatibility tool's own corpus. The report
identifies which SDKs shipped a corpus, the inputs executed and the coverage
of each run.

The runner checks the archive SHA256,
restores its complete inventory, then verifies that both compilers select
their own installed runtime. It exercises the public CLI and standard-library
contracts against both installations, runs the published examples from fresh copies,
recovers two historical revisions and checks both the published and current
migration suites. For each published project with a dependency lock, both SDKs
must preserve the original bytes. Each also opens a separate copy with stale
dependency hashes and must report `E_LOCK` while preserving that copy's pins.
Use a fresh output directory. Successful runs discard the
copied projects' native build cache. Failed runs keep it for diagnosis.
On macOS the runner uses the selected Apple SDK. Set `SDKROOT` to override
the SDK reported by `xcrun --sdk macosx --show-sdk-path`.

Install the locked TypeScript compiler once with `npm --prefix web ci`. In Bash
or Zsh on Linux or macOS, run the following from the source checkout.

```sh
export NEX_NODE="$(command -v node)"
export NEX_TSC="$PWD/web/node_modules/typescript/bin/tsc"
unset NEX_SKIP_TYPESCRIPT
python3 -B tools/sdk_compatibility.py --release-record downloads/beta/qualification.json --baseline-archive downloads/beta/sdk.tar.gz --candidate-release-record downloads/stable/qualification.json --candidate-archive downloads/stable/sdk.tar.gz --output build/compat-0.281-to-1.0
```

On Windows x64, use native PowerShell in the same checkout layout.

```powershell
$env:NEX_NODE = (Get-Command node.exe -CommandType Application -ErrorAction Stop).Source
$env:NEX_TSC = (Resolve-Path -LiteralPath 'web/node_modules/typescript/bin/tsc' -ErrorAction Stop).Path
Remove-Item Env:NEX_SKIP_TYPESCRIPT -ErrorAction SilentlyContinue
python -B tools/sdk_compatibility.py --release-record downloads/beta/qualification.json --baseline-archive downloads/beta/sdk.tar.gz --candidate-release-record downloads/stable/qualification.json --candidate-archive downloads/stable/sdk.tar.gz --output build/compat-0.281-to-1.0
```

A successful run exits with zero and writes `"ok": true` in
`build/compat-0.281-to-1.0/report.json`. Check `baseline_target`,
`baseline_archive_sha256` and `candidate_archive.archive_sha256` against the
two records. For published results across all four targets, see the
[release compatibility report](https://github.com/sae-ru/NEX/releases/download/v1.0.0/compatibility.json).

During development, pass an installed prefix using `--candidate-sdk` in place
of the two candidate archive options. Use that prefix to exercise the current
backend agreement corpus separately.

```sh
python3 -B tools/agreement.py --compiler "$candidate_prefix/bin/nex" \
  --language-version 0.30 --require-complete --output build/candidate-agreement
```

For the agreement run set `NEX_TSC` to the pinned TypeScript compiler and
`NEX_NODE` to Node. The [recorded macOS ARM64 comparison](evidence/beta-source-compatibility-efef1032-2026-11-23.json)
uses the published 0.280.1 archive and an ordinary 0.281.0 Release installation
from `efef1032`. It covers ten explicit 0.30 projects, archived identities,
0.28/0.29 migration and all thirteen checker cases. Eleven executable cases
passed reference, native Debug and Release, strict TypeScript and Node execution.
Each platform and subsequent release candidate needs its own identified SDKs.

The [comparison for candidate `7f1b75ea`](evidence/beta-contracts-7f1b75ea-2026-11-23.json)
also checked the six-command consumer workflow and every catalogued source
declaration in 0.280.1. It preserved 207 functions and 35 structures across
20 modules. All ten published projects and both retained revisions ran on
macOS ARM64. Eleven executable agreement cases passed in the interpreter,
native Debug and Release and executed strict TypeScript.

On macOS ARM64, a local rehearsal used a two-platform index assembled from
development archives. All six compatibility checks passed with the selected
macOS archive, including its eleven 0.30 projects. A separate check executed
all twelve 0.30 example projects from `584715e4` with two compiler builds. The
new map example printed `east` then `west` after removing and reinserting a key.
The future 1.0 release gate still requires the publicly distributed beta and
the actual candidate for each supported host.
[Compiler identities and rehearsal results](evidence/multi-platform-baseline-rehearsal-2026-11-23.json)

The published 0.280.1 macOS ARM64 archive and the earlier 0.281.0 development
archive from `d492bf7f` passed all seven checks with both SDKs restored from
their recorded bytes. Each of the ten published 0.30 example projects passed,
and the candidate recovered two earlier snapshot revisions. Both archives
predate the packaged agreement corpus. The maintained corpus ran 13 checker
cases and 11 executable cases on the candidate and separately on the
`584715e4` macOS source build.
[Host, archive and backend measurements](evidence/host-archive-pair-and-030-agreement-2026-11-23.json)

On macOS, the published 0.280.1 SDK and the 0.281.0 installation from
`584715e4` both accepted the original dependency locks for hash containers,
sequence containers and Java long integers. The candidate also checked all
five locked 0.30 projects in its own installation. Each of the eleven runs
preserved the original lock and returned `E_LOCK` for a stale copy.
[Projects, revisions and lock checksums](evidence/sdk-lock-replay-2026-11-23.json)

## Historical source migrations

Language0.17 result propagation is additive syntax with an appended AST kind15;
existing function/structure/enum/program formats retain old kind numbering.
Program identities include the new language. Preserve a complete snapshot and
SDK0.81 for0.16 artifacts; explicitly migrate the archived bundle, verify all old
rows/IDs remain, then export a new0.17 project. Never edit the original version
field as a substitute. See [result propagation](error-propagation.md).

Language0.18 adds the reserved parallel_map intrinsic. Keep the0.17 SDK and a
complete store snapshot. Explicit migration rechecks archived source and retains
old rows/IDs/schema; conflicting old declaration names require an explicit
reviewed exported-source repair. The genuine017 fixture has two actual revisions,
including a reserved-name conflict; no stored version/source is relabeled.

## Language0.19 task migration

Language0.19 reserves ten task intrinsics and `task`, `channel`, `task_scope`
type names. Retained018 bundles use the original parser and canonical hashes;
public019 recheck creates a new revision while preserving old rows/IDs. Conflicting
declarations need an explicit reviewed source repair. The physical manifest is
not automatically rewritten. See [the migration procedure](task-migration.md).

## Language0.20 task file reads

The two read builtins suspend only in actual server task/fs functions.019 is
rechecked under its original rules before a separate020 migration target.
Callable realm/effects remain exact; fs-only helpers require reviewed task/fs
declarations before task use. All historical rows/IDs/schema remain unchanged;
program/14 includes actual language and therefore gives distinct revisions.
Migration preflight precedes mutable destination access. See [migration](task-migration.md)
and [the exact source/target boundary](task-file-reads.md).

## Moving a project history between Windows and macOS

For a source checkout, commit `*.nex -text` in the root `.gitattributes`.
We cloned the same language 0.30 project with two pinned library files, one
with LF and one with CRLF, on Windows x64, Fedora x86-64 and macOS ARM64.
With that rule, both `core.autocrlf=true` and `false` produced the same NEX
revision, passed the same test and printed `42` from the native program on all
three hosts. With automatic conversion enabled and the rule absent, each host
reported `E_LOCK` for the converted library. [Project Git setup](getting-started.en.md#keep-a-project-in-git)

In the project directory on the original machine, run `nex snapshot --directory ../stock-snapshot`. Copy the entire snapshot directory, including `graph.db` and `snapshot.json`, to the other machine. Run the following commands from the parent of the copied directory.

```sh
nex recover stock-snapshot --directory recovered
cd recovered
nex history --json
```

Choose a revision ID from the history. Run it with `nex run --revision ID --profile release`, or write its editable sources to a new directory with `nex export --revision ID --directory ../stock-src`. The receiving SDK builds native code for its own platform.

Before publication, a Windows x64 SDK 0.281.0 recorded two revisions of a language 0.30 inventory project. The macOS ARM64 SDK 1.0.0 candidate restored both revisions. Both the interpreter and the native build reported 7 units for the first revision and 6 for the second. Each revision passed its web test. Both exported source files matched the Windows originals byte for byte, including their CRLF line endings. [Compiler, snapshot and exported file hashes](evidence/windows-macos-snapshot030-2026-11-23.json)
