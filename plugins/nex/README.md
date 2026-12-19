# NEX Developer Tools

[Русский](README.ru.md) · [NEX](https://github.com/sae-ru/NEX) · [Publishing](PUBLISHING.md)

An MIT-licensed skill and plugin for writing applications in **NEX — Neural
Execution Language**. It discovers the installed compiler's capabilities,
retrieves focused language guides and symbol context, then checks a coherent
change with the compiler and relevant tests.

**Development plugin 0.1.21.** SDK 2.4 supports batched video extraction alongside external JSON, JetStream and model workflows. The downloads below are for stable 0.1.18. The plugin is versioned separately from the SDK and
source language. The GitHub Releases page lists published distributions. [Releases](https://github.com/sae-ru/NEX/releases)

[Download the catalog ZIP](../releases/nex-developer-tools-0.1.18.zip)
and check its [SHA256](../releases/nex-developer-tools-0.1.18.sha256).

SDK 2.1 development builds support [native packages and generated clients](../../docs/native-packages.md). Search the local catalog before writing a wrapper. Native execution requires a separate trust decision.

## Install the skill from GitHub

In Codex, ask:

```text
Use $skill-installer to install nex-programming from
https://github.com/sae-ru/NEX/tree/main/plugins/nex/skills/nex-programming
```

Then start a task with:

```text
Use $nex-programming to create a small NEX application with source tests.
Use my installed SDK and explain how to run the result.
```

If the new skill is not visible, restart Codex. A manual alternative is to copy
the entire `skills/nex-programming` directory into `.agents/skills/` in an
application repository, or `~/.agents/skills/` for a user-wide installation.
Preserve the references, example and license with `SKILL.md`. Do not install
both a standalone copy and the plugin unless you intend to maintain both.

## DeepSeek Harness

Copy the whole `skills/nex-programming` directory to `.agents/skills/` in the
application repository. Commit it so the team receives the same instructions.
For a user installation, copy it to `~/.dsh/skills/`. Open the application
in Harness and enter `/nex-programming Fix the failing test.` Its shell needs
the selected SDK on PATH. [SDK setup](https://github.com/sae-ru/NEX/blob/main/docs/getting-started.en.md#deepseek-harness)

## Install the GitHub plugin

With a current Codex CLI, add the repository marketplace:

```sh
codex plugin marketplace add sae-ru/NEX --ref main
```

Open the desktop Plugins view, select **NEX Developer Tools** as the marketplace
source, and install **NEX Developer Tools**. Clients exposing `codex plugin add`
can instead run:

```sh
codex plugin add nex-developer-tools@nex-plugins
```

Use `codex plugin --help` to check the commands available in your client. The
GitHub marketplace is separate from the public OpenAI directory. It does not
change workspace/admin installation policies.

For a local checkout, `codex plugin marketplace add /absolute/path/to/NEX` uses
the same `.agents/plugins/marketplace.json`. Installation is opt-in; the
marketplace declares availability, not automatic installation.

SDK 2.1, 2.0, 1.4 and 1.3 report language 0.30. Check `nex describe --field source_syntax --json` before using 1.4 syntax. If several SDKs are installed, pass `--nex /path/to/sdk/bin/nex` to the helper. It reads signatures and caller effects from the compiler's standard library documentation when the SDK has no matching API snapshot.

For a small change, run `python3 <skill-dir>/scripts/api.py --project` to read the entry and the project launcher in one call. This view reads local files and works without starting the SDK.

For a new standalone app, `python3 <skill-dir>/scripts/api.py --start hash_set text.trim` shows the selected SDK calls, their caller realm and effects, and the callbacks needed to construct the set. File-valued signatures include file-handle operations.

For a file-to-file app, include its relative filenames, for example `--start csv.open,next_row --sample orders.csv report.csv`. The lookup prints the check command with those filenames. Feed it your JSON pairs of input and expected output on stdin. For ordinary project tests the lookup prints `nex test --json`.

From an existing project directory, run `python3 <skill-dir>/scripts/api.py --project text.trim,split list.sort_by`
with Python 3.9+ to see the entry and the three checked signatures together.
The helper prints source for entries up to 6 KiB. Omit `--project` for signatures alone.

## Requirements and behavior

- Install a NEX SDK separately using the
  [installation guide](https://github.com/sae-ru/NEX/blob/main/docs/getting-started.en.md).
  The plugin does not bundle a compiler or add commands to PATH.
- Run it where Codex has a local executor and access to the application project.
  The catalog package declares `requires_local_executor: true`.
- Existing projects retain their selected language and dependency pins. The
  skill asks the compiler for exact features instead of assuming a fixed version.
- It supports NEX application work. Contributions to the C++ compiler follow
  the NEX repository's contributor instructions.
- It adds no MCP server, authentication, telemetry or hosted service. Source
  and command output remain subject to the normal data handling of the user's
  chosen coding agent. Running the user's application can have its own effects.
- Backend, GPU/NPU, platform and deployment support depend on the selected SDK
  and its acceptance evidence. No overall token saving is asserted by this package.

## Prepare a catalog ZIP

From the NEX repository root, with Python 3.9 or newer:

```sh
python3 tools/package_codex_plugin.py --output /absolute/path/to/artifacts
```

This creates `nex-developer-tools-0.1.21.zip`, an inventory and a SHA256 file.
The ZIP has `plugin.json` at its root and includes only the explicitly listed
plugin files. See [PUBLISHING.md](PUBLISHING.md) for verification, submission
steps and the remaining publisher-owned actions.

Plugin packaging does not rebuild or qualify the NEX compiler or SDK.
