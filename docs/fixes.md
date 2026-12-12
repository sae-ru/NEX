---
status: current
applies_to: "development compiler, language 0.30"
owner: repository
---

# Compiler-checked diagnostic fixes

A diagnostic can carry a `fixes` array. Each suggestion gives the byte range
in the reported file, replacement text and the checker's reason. Review the
preview before applying an edit that can change behavior.

```sh
nex fix src/main.nex --json
nex fix src/main.nex --all --json
nex fix src/main.nex --all --apply --json
nex test src/main.nex --json
```

The compiler offers the following corrections when the source pattern is
unambiguous.

| Diagnostic | Candidate |
| --- | --- |
| `E_NAME` | Use the unique closest visible name. |
| `E_FIELD` | Use the unique closest field in a selection, named constructor or update. |
| `E_UNUSED_RESULT` | Propagate a dropped call with `?` in a function already returning a result. |
| `E_UNUSED_VALUE` | Assign a standalone `push`, `set` or `with` update back to its mutable input. If a fresh `let` holds the update and the next statement returns its original input, return the new binding. |

No repair inserts `discard:`. Propagation can return early, and keeping a
collection update changes the returned data. The check validates the program
and local usage. Run tests to validate the intended behavior.

Each step checks an in-memory source overlay for the physical project, including
strict local usage even when the manifest normally allows warnings. With no
`--all`, one edit must suffice. With `--all`, the compiler tries up to 16
successive unique edits in the selected file. It stops on ambiguity, an
unsupported change, a different file, an invalid range, a cycle or an exhausted
budget. A rejected batch leaves the original file intact. Only `--apply`
replaces the file after the final check and an unchanged-source check.

The `nex.fix/1` report keeps `diagnostic` and `fix` for the first edit.
The `edits` array is ordered. Its offsets refer to the bytes identified by
that step's `source_hash`, including every earlier edit. The top-level
`source_hash` identifies the file on disk, and `candidate_hash` identifies
the checked proposal. A successful apply includes its revision.

The command accepts physical source only. It rejects `--revision` and leaves
graph synchronization to a later `nex check`. Effect, type and arity rewrites
and LSP application remain outside this command.

[Recorded 0.176 validation](evidence/fixes-0.176.0-2026-11-11.json) describes
the earlier single-edit implementation.
