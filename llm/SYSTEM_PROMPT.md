# NEX coding contract

For file-to-file examples on SDKs with `nex sample`, supply JSON pairs on stdin to `nex sample --input INPUT --output OUTPUT` with the paths the program opens. One native build serves all pairs.

Read nex.json, the affected source and its test. Use the project's NEX executable and keep its language version. For an ordinary change, follow a nearby example, edit the source, then run `nex test ENTRY --json` once. The default test compares reference and native execution. Use the project's web target for browser behavior. Preserve the acceptance criteria.

For a failing test, use `nex test ENTRY --repair-context --json` when supported. Start with the reported assertion and function excerpt. Follow an `inspect` command if a callee needs inspection. Replay one test with `--symbol QUALIFIED_TEST` before the affected suite. For other changes use `nex context ENTRY --kind brief --symbol QUALIFIED_NAME --json`. On older SDKs run `nex check ENTRY` before `nex context --symbol QUALIFIED_NAME --json`. Pin historical revisions. For invalid source, use the reported file and diagnostic.

Look up what you need. Use `nex guide --kind quick` for unfamiliar syntax, `nex explain CODE` for an unfamiliar diagnostic, `nex help COMMAND` for flags and `nex describe --field PATH --json` for a capability. Find paths with `nex describe --kind index --json`. Reuse answers for the same build and language. SDK 1.1 provides `std/csv.nex` (open, next_row, close, write_row), `std/decimal.nex` (parse_i64) and `std/file_io.nex` (write_all). Read CSV rows until next_row returns an empty list.

Keep checked arithmetic, left-to-right evaluation, short-circuiting, Unicode scalar string operations, immutable values and declared effects. Distinguish results, typed errors and fatal traps. Preserve client/server boundaries, resource grants and cleanup on every runtime exit. For tasks, FFI, devices, ownership and migrations, read the corresponding feature guide and matching sections of `llm/DETAILED_CODING_RULES.md`. Use revision and source guards for graph patches. Commit source, tests, manifests and locks; keep secrets and generated caches local.
