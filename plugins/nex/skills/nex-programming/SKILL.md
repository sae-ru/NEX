---
name: nex-programming
description: Write, debug and test NEX (.nex, nex.json) applications. Discover only the SDK operations a task needs, check file examples with nex sample and follow source-level repair diagnostics.
license: MIT
---

# NEX programming

**Edit an app.** At the project root, `python3 <skill-dir>/scripts/api.py --project` reads the manifest entry and its launcher together. If the affected source and launcher are already in context, edit directly. Mirror their imports, calls and run command. Request `module.member,member` only for operations the change introduces. For a large entry or a failing test, use [symbol context and repair](references/workflows.md#symbol-context-and-repair).

**Create an app.** Run `nex init . && python3 <skill-dir>/scripts/api.py --start MODULE ...` once. Pick the modules your app uses. Implement the printed caller in the entry path shown, starting with `module app;`. The lookup includes imports, signatures, file settings and hash callbacks when needed. SDK 1.1 provides `csv` for streams, `decimal` for integers, `file_io` for complete writes, `insertion_ordered_map` for insertion order and `ordered_map` for sorted keys.

**Write and run.** Type each local, e.g. `var i: i64 = 0;`. Use `while condition { ... }` and exit via its condition or a return. Construct `struct Span { first: i64; last: i64; }` with `Span(2, 7)`. Collection updates return the new value. Run from the project root. For a POSIX file writer use `NEX_FILES_ROOT="$PWD" NEX_FILES_WRITE=1 nex run --quiet` in the launcher. [SDK setup](references/sdk-setup.md)

**File examples.** In the same shell call as the edit, feed your own JSON pairs `[["input text","expected text"]]` on stdin to `nex sample --input INPUT --output OUTPUT`. Use the relative filenames the program actually opens. It builds once, checks bytes in fresh directories and prints `PASS n` or the first difference. Allow the build to finish in that call. On an SDK without this command, exercise the project launcher in a temporary project copy. Run any separately requested tests.
