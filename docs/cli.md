---
status: current
applies_to: "development compiler, language 0.30"
owner: repository
---

# Command help, completion and quiet output

The compiled CLI catalogue supplies command help, completion candidates, guide
names and parser option types/aliases. The existing operation handlers continue
to validate value ranges, combinations, platform limits and revision guards.
Help does not execute the selected operation, read project metadata, load imports
or open a graph. It works with a missing source file or invalid local manifest.

```sh
nex help                        # short command index
nex help build                  # only build's parameters
nex build --help                # same command help, also accepts -h
nex help build --json           # nex.cli-help/1
nex describe --field cli_interface --json
```

Unknown commands/options and missing option values still report diagnostics.
Help is not a way to execute or preflight a partly specified operation. Known
values in help/completion are hints; target triples, configured component names,
symbols and paths are open domains. Some combinations require a selected kind,
profile or target: read the command's feature guide for those rules.

Command/index help text is bounded to 16 KiB, help JSON to 32 KiB. The compiled
catalogue works without Python, resources or source fallback. A `feature_guide`
link selects more detail when needed. The private experiment and completion
query remain addressable through explicit help, without appearing in the public
command index. `nex lsp` retains its protocol: use `nex lsp --help --json` for
JSON help, rather than adding `--json` to an actual LSP session.

## Checking and testing 0.30 source

Check the installed compiler with `nex describe --field source_syntax --json`.
Use `nex check --strict --json` to reject dropped results, unread local
definitions and unused pure expressions before synchronizing the graph.
Preview [checked repairs](fixes.md) with `nex fix --all --json`.
Use `--apply` to write the checked candidate. [Project policy](compatibility.md#physical-projects-and-libraries)
explains the default for new and existing projects. To inspect the operands of
a failed test, use [`nex test --show-values --json`](diagnostics.md#assertion-values)
only on data suitable for logs. To generate a test from a function's source
contracts, run [`nex contract --kind boundaries --symbol NAME --directory NEW --json`](source-contracts.md#boundary-tests)
and use the returned `test_argv` inside the exported project.

## Public API reference

Use `nex find` with an operation and its input or output. For example,
`nex find "write the entire text to a file" --limit 1` selects
`file_write_text`, while `nex find "read text from a file" --limit 1`
selects `file_read_text`. The Russian queries `сохранить текст в файл`
and `прочитать текст из файла` work too. For grouping, try
`nex find "group by" --limit 1 --json` to see an executable example using
an immutable map. Signatures come from the compiler selected for the query.

In SDK 2.1, `nex find "скачать из S3" --limit 1` also examines the installed SDK registry. Add `--registry DIR` for a local registry or `--registry https://HOST/registry` for an indexed remote registry. The query stays local. See [native packages](native-packages.md) for `nex bindgen`, `nex dep host`, and `nex openapi`.

Use `nex doc` to render checked public signatures and triple-slash comments
from source. Select one symbol with `--symbol` and add `--json` for agent or
editor integrations. [NEXDoc syntax and examples](nexdoc.md)


## Prepare a coding task before starting the agent

`nex doctor --json` reports `project_language` from the enclosing project
manifest. Its existing `language` field remains the compiler fallback.
The VS Code client enables `initializationOptions.nexProjectLanguage`
and displays the selected language below checked hover signatures.

Run `nex prompt` in the project directory. It writes the assignment and a compact, local project card to stdout. Feed the result to a new Codex session on stdin, paste it into a desktop chat or pass it as the initial message to another harness. The generating command does not contact a model. Point both shells at the SDK used for the project.

```sh
nex prompt 'Write a CSV revenue report. Read orders.csv and write report.csv.' --input orders.csv --output report.csv -- csv.open,next_row,close decimal.parse_i64 file_io.write_all | codex exec --sandbox workspace-write --skip-git-repo-check -
```

Supply the actual task contract and acceptance examples in the assignment. You can also pipe a task file into `nex prompt` in place of its text argument. After `--`, list just the SDK modules or members needed. With no file pair the card includes a project test. An empty project gets an initializer and edit/check template. An existing project gets its manifest entry (up to 6 KiB) and a small text launcher, so the agent can go straight to the edit. For a larger entry the card directs the agent to inspect the affected symbol first. POSIX and Windows hosts emit shell and PowerShell templates respectively. The first tool call fills in the application and its expected examples. The agent can follow up if a check fails. `--json` returns the prompt string in `nex.prompt/1`.

## File examples with a native executable

On SDK 1.1, `nex init` returns the project directory, entry path and a ready
`test_command`. Run that command (`nex test --json`) in the returned directory
to exercise the starter test or tests you add to the project.

From the project directory, pass UTF-8 input and expected output as JSON pairs
on standard input. Use the relative filenames the application opens.

```sh
nex sample --input input.txt --output output.txt <<'JSON'
[["one\r\n","ONE\n"],["",""]]
JSON
```

The command uses the usual project imports, lock and build cache. It builds the
manifest entry (or the specified `.nex` file) in release mode once, then runs
that host executable in a fresh directory for each pair. The directory is both
the working directory and the writable NEX file root. Each run has 30 seconds.
The command compares UTF-8 bytes exactly, reports the first failing case and
byte offset for a mismatch, and removes the fixtures. Success prints `PASS n`.
`--json` returns a `nex.sample/1` record with `ok`, `passed`, and, on a
case failure, the one-based `case` and a diagnostic. Exercise a custom launcher
separately when its behavior is part of the application contract.

## Completion

Print a script, inspect it, and source it in the selected shell. NEX writes no
shell profile and installs nothing automatically.

```sh
nex completion --kind bash > /tmp/nex-completion.bash
source /tmp/nex-completion.bash

# In zsh, initialize its normal completion system first:
autoload -Uz compinit
compinit
nex completion --kind zsh > /tmp/nex-completion.zsh
source /tmp/nex-completion.zsh
```

Fish uses `nex completion --kind fish`; PowerShell 7.3+ uses
`nex completion --kind powershell`. Save the output as a shell script and source
it using that shell's normal mechanism. The PowerShell adapter uses native
argument completion and a literal word array, with no command-line evaluation.
Those two generated adapters still need execution on their actual shells;
generation alone is not platform qualification.

Shell adapters ask the selected `nex` on PATH for candidates each time. This keeps
them aligned with that compiler's catalogue after a toolchain upgrade.

```sh
nex complete --json -- build --profile ''
# candidates: debug, profile, release
nex complete -- build --pr
# --profile
```

Words after the query's `--` are literal completion data; omit the leading `nex`.
The last word is the current prefix, including an explicit empty string after a
space. Put `--json` before `--`; after it, `--json` is completion data. A query
never launches the typed operation or reads the filesystem/project. It suggests
public commands, command-specific flags/aliases and known option values. It
consumes previously typed value arguments, excludes already used options and
stops suggesting NEX flags after an application's `--` separator. It does not
retrieve graph symbols, project components or secrets. File completion is left
to the shell. Empty positional prefixes return no NEX candidate so shell file
completion can take over.

`nex.cli-completion/1` includes `candidates`, `prefix`, `command` and `expects`.
Queries accept up to 128 words of at most 4096 bytes; JSON output is bounded to
16 KiB. `nex completion --kind SHELL --json` returns the generated script as
`nex.cli-completion-script/1` for tools that should not evaluate shell code.

The adapters use the documented interfaces of
[Bash](https://www.gnu.org/software/bash/manual/html_node/Programmable-Completion-Builtins.html),
[zsh](https://zsh.sourceforge.io/Doc/Release/Completion-System.html),
[fish](https://fishshell.com/docs/current/cmds/complete.html) and
[PowerShell](https://learn.microsoft.com/en-us/powershell/module/microsoft.powershell.core/register-argumentcompleter).
Execution evidence is scoped separately from those API references.

## Quiet success status

```sh
nex check src/main.nex --quiet
nex build src/main.nex --quiet
nex check src/main.nex --quiet --json
```

`--quiet` suppresses NEX's own routine successful summaries from `init`, `check`,
`lock`, `build` and `package`. It also applies to non-preview formatting modes,
which are normally silent already. It does not suppress child build-tool output.

Program stdout, data/query results, source/IR output, formatting preview and help
remain available. Errors and unsuccessful output remain visible. With `--json`,
quiet has no effect on the command's response format or diagnostics. It does not
change execution, graph updates, compiler checking or acceptance criteria. It is
not an alternative machine protocol; use the command's `--json` contract.
The capability's `project_opened: false` describes help/completion queries;
ordinary commands with quiet keep their own graph and execution behavior.

Existing raw-output forms retain their own behavior: for example LLVM/MLIR source
emission writes IR or the selected output file, rather than acquiring a new JSON
success wrapper. The help JSON describes options; it does not change those older
output contracts.

The functional group `tests/cli_interface.py` covers bounded per-command help,
literal completion words/value consumption, parser option behavior, quiet
stdout/JSON/error preservation and real available Bash/zsh callbacks. The normal
formatter and core checks also exercise the refactored option parser. Full
platform/SDK acceptance remains a separate milestone.

The local 0.169 functional block passed six CLI methods (15.248 s), seven
formatter methods (9.310 s) and 12 core groups (22.78 s). Available callbacks ran
in Bash 3.2.57, Bash 5.3.9 and zsh 5.9. Fish/PowerShell generation was checked;
execution in those shells is still pending. These single-host observations are
not SDK or wider platform qualification.
The [scoped receipt](evidence/cli-interface-0.169.0-2026-11-11.json) pins the
implementation/compiler and retains the initial failures and later refinements.

For native program arguments, standard streams and the `nex dep` commands, see [CLI and application libraries](stdlib-application.md).
