# NEX Language Tools 0.10.0

## Install the extension

Install the [NEX SDK](https://github.com/sae-ru/NEX#run-your-first-nex-program), then open
**Extensions → Install from VSIX…** in VS Code and select the
[nex-language-tools-0.10.0.vsix](https://github.com/sae-ru/NEX/releases/download/vscode-v0.10.0/nex-language-tools-0.10.0.vsix) file. If you have the VS Code CLI on your
PATH, you can also install the same package with:

```sh
code --install-extension ./nex-language-tools-0.10.0.vsix
```

To build the package from a NEX checkout, run:

```sh
cd editor/vscode
npm ci
npm run package
```

Use the generated VSIX for installation. Set `nex.compilerPath` to the
SDK's `bin/nex` if VS Code cannot find `nex` on its PATH. Browser builds
also need Node.js and npm on the extension host.

## Debug from the editor

For a declared architecture, use **NEX: Debug Project Component** in a trusted
physical workspace with `nex.build.json`. Choose the executable component and
configuration. This uses the project's actual static/shared dependencies.
Save participating source buffers before launching.

```json
{"type":"nex","request":"launch","name":"Debug NEX project",
 "cwd":"${workspaceFolder}",
 "project":{"manifest":"nex.build.json","component":"app","configuration":"debug"}}
```

Choose either `source` or `project` in a launch. Project preparation checks plans
around compilation, pins the entry identity and uses only the fresh compiler's
artifact, adapter and captured sources. Original project/provider breakpoints
retain the workspace path spelling after byte checks. Trust changes and dirty
compiled buffers prevent launch registration. Use the matching installed SDK.
The launch selector supports native executables and servers. Configure any
server runtime arguments and foreign catalogue when preparing the launch.

Open a `.nex` file in a trusted physical workspace. The compiler selected
by `nex.compilerPath` provides `nex lsp` through its SDK resources.
The extension displays unsaved-source diagnostics, type hover, definitions, references and
an outline through that server. **NEX: Restart Language Server** restarts the
connection; `nex.languageServer.enabled` enables editing features per resource.

**Format Document** and saving a `.nex` file use the SDK's `nex fmt` style
on the current editor contents. Format on save is enabled for NEX by default.
To opt out, set `"editor.formatOnSave": false` under `"[nex]"` in your VS Code
settings. Open the Workboard or HTTP file server example as a workspace and
run **Tasks: Run Test Task** for its bundled source test.

## Build from the editor

Open a trusted NEX project folder and run **NEX: Build Project**. Choose a
`debug` or `release` build, then choose the target or build all configured
targets. **Output → NEX Build** lists the paths to the completed artifacts
and reports SDK diagnostics.

For a folder with `nex.build.json`, choose a declared configuration and the
SDK builds the components together with their dependencies. A source
project can set `nex.build.entries` in its `.vscode/settings.json` to use
different entry files for `native`, `server` or `web`. Without that setting,
choose a target for the entry in `nex.json`. Workboard declares `server.nex`
and `client.nex`, and offers **Server and Web**. Save the project files
before building. Web builds use Node.js and npm on the extension host.

## Run a local server and web app

Run **NEX: Run Project** to launch the server from the last successful
**NEX: Build Project** in this workspace. If the workspace has no build
record, the extension offers the build choices first. When the server has
bound a local port, the extension opens the paired web distribution in
the default browser. For a server-only build it opens the health endpoint.
Use **Output → NEX Run** for the launch URL and server output.
**NEX: Stop Project** stops the server. Running again starts the latest build.

Set `nex.run.serverArgs` to pass literal runtime arguments for your
server, such as `--auth` and `--database`. The extension supplies the
loopback address, port and static assets. A project can use
`nex.run.developmentUser` for a fresh local login token and a persistent
development database in VS Code workspace storage. If that mode is
enabled, copy the token with **NEX: Copy Development Token**.
`nex.run.developmentFiles` gives the development server a writable
directory in that same storage. Workboard uses both settings.

## Review comments, bookmarks and function history

Place the cursor inside a function and use **NEX: Add Review Comment** or
**NEX: Add Bookmark**. **NEX Review** in Explorer lists the active project's
annotations. Select one to jump to the function. Each project saves
`comments.json` and `bookmarks.json` next to `nex.json`. Track these files
in Git to share them. Keep documentation comments and explanations that
belong to the code in the source.

Annotations capture a qualified function name, local graph node ID and NEX
revision. Formatting and inserting lines do not change navigation. A retained
local graph can resolve an identity-preserving rename. A fresh checkout without
the author's graph can follow the original qualified name and path.
**NEX: Toggle Review Comments** and **NEX: Toggle Bookmarks** set the folder's
visibility preferences.

**NEX: Show Function History** displays the Git patches for the selected
function in a panel with a commit slider. It locates the function in the
committed source before asking Git for its line history. The panel shows up
to 40 Git commits and looks for changes to the same function in the 20
most recent NEX journal entries. Git and NEX history retain their own authors
and revisions. A review note created while a Git commit was checked out is
shown with that base commit. **NEX: Export Function Review History** saves the
displayed history and the selected function's annotations as JSON. A function
absent from Git HEAD can still have retained NEX history.

Save open NEX buffers before recording annotations or querying history.
Use an SDK with current editor analysis support. The Workboard server uses a
string constructor with a callback and needs the analyzer fix included with
this extension's source update.

References distinguish lexical bindings and nominal fields, using the coverage
and limits in docs/lsp.md. A query flushes all connected open buffers; a reply
from an older document context is discarded.

The client starts one literal executable per workspace/compiler configuration,
uses full document versions and cancels superseded requests. Diagnostic source
ranges use UTF-16. Source analysis does not save files, write graph history or
execute a NEX program. Documents are limited to 1 MiB each, 8 MiB total and128
open documents per connection. Invalid/oversized text gets a local diagnostic
and cannot display an older semantic result. Check/test/task acceptance remains
part of ordinary project development.

This extension uses no runtime npm dependencies. Current source/server coverage
and pending completion/rename and broader reference coverage are in the installed docs/lsp.md guide.
Compiler, installed SDK and actual IDE checks have separate evidence scopes.

The native debugger usage and packaging instructions follow.

# NEX Language Tools for VS Code

Development extension for the installed NEX native debugger. It registers the
`nex` debug type and `.nex` files. Breakpoints, stepping, stack/scopes and pure
NEX watches use the compiler's existing stdio bridge and LLDB backend.

The matching NEX development SDK, LLVM/native compiler, Python and `lldb-dap`
must already be installed on the extension host. Set `nex.compilerPath` to its
`bin/nex` executable, or put it on PATH. A path containing spaces remains one
executable. No tool is downloaded automatically. Native target/platform support
is the compiler's actual support; this package does not add Windows or mobile
execution. Remote development runs tools on the workspace extension host.

Use a trusted physical workspace. Add this to `.vscode/launch.json`:

```json
{
  "version": "0.2.0",
  "configurations": [{
    "type": "nex",
    "request": "launch",
    "name": "Debug NEX",
    "source": "${workspaceFolder}/main.nex",
    "cwd": "${workspaceFolder}",
    "stopOnEntry": false,
    "args": []
  }]
}
```

Start debugging. The extension asks that compiler to build a fresh debug-session
descriptor, then uses its frozen executable, captured formatter, source map and
adapter command together. Original-file breakpoints use exact file mappings only
when the original bytes equal the corresponding frozen projection. Changed or
missing library files retain the frozen source fallback; a changed selected entry
requires a fresh launch. Stop and relaunch after editing a running program.
Verified source mappings use escaped LLDB arguments, including when original
paths contain quotes, backslashes or Unicode characters.
With the matching toolchain 0.57 bridge, native list/byte roots expose indexed
children beyond the text preview. Page requests return at most1000 children;
large named/string expansion retains its separate limits. Native previews are
distinct from exact pure-watch captures.
A `.nex` source is required; a saved manifest alone
cannot launch an arbitrary adapter. Compiler diagnostics are displayed before
launch. Unsaved buffers must be saved before starting the debug session.

Watches are pure NEX expressions over captured stopped values. Missing/unavailable
data remains explicit. An explicit backtick-prefixed debug-console request is an
LLDB command. Native debugger expressions do not add mutation or hot
reload or NEX Studio. Current acceptance status is recorded separately; adapter
tests are not an actual VS Code UI acceptance run.

This extension source has no third-party runtime npm dependencies. Project license
selection and public Marketplace publication remain pending. No publishing or
installation is performed by source generation or packaging.

API references: [debugger extensions](https://code.visualstudio.com/api/extension-guides/debugger-extension),
[workspace trust](https://code.visualstudio.com/api/extension-guides/workspace-trust),
[VSIX packaging](https://code.visualstudio.com/api/working-with-extensions/publishing-extension).

Extension0.5 uses the matching toolchain0.70 analysis/3 source projection. Hover
shows exact source signatures, generic parameters, aliases and trait members;
builtin types/constraints have no invented physical definition. Separate
qualifier components retain separate targets. See the installed language-server
guide for coverage, explicit nulls, output bounds and pending features.
