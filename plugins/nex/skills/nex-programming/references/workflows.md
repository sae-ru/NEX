# Focused NEX documentation routing

Use the row matching the task to choose a search term. Filter the field or
guide to the operation in question before returning its output. These names route
discovery; they do not assert that every feature is available in an older SDK.

| Task | Descriptor fields | Typical guide kinds |
|---|---|---|
| Local inference, named fields, updates, iteration and unused results | `source_syntax` when listed by `nex describe --kind index --json` | `quick`, `language`, `grammar` |
| Values, generic functions and errors | `types`, `generic_features`, `trait_features`, `result_propagation`, `source_exceptions` | `language`, `grammar`, `trait`, `result`, `exception` |
| Collections and output construction | `standard_library.modules.<module>`, `list_construction`, `text_construction`, `bytes_construction` | `stdlib`, `list-build`, `text-construction`, `bytes-construction` |
| Cells and shared identity | `managed_references`, `project_languages` | `references` |
| Contracts or a language upgrade | `source_contracts`, `project_languages` | `source-contract`, `source-contract-migration` |
| Graph changes and recovery | `graph_features`, `patch_features`, `history_features`, `snapshot_features` | `graph`, `history`, `snapshot` |
| Static/shared libraries and application builds | `project_build`, `native_target_policy`, `native_entry_abi`, `application_package_platforms` | `project`, `build`, `native-entry-abi` |
| HTTP, APIs and browser applications | `api_features`, `browser_workers`, `structured_tasks_runtime` | `web`, `api`, `server`, `browser-worker` |
| Tasks and CPU parallelism | `task_features`, `source_concurrency`, `structured_tasks_runtime` | `task`, `concurrency` |
| GPU/NPU or platform packaging | `compute`, `device`, `gpu_codegen`, `opencl_codegen`, `application_package_platforms` | Follow the returned provider/platform guide |
| Debugging and profiling | `debug_features`, `profile_features`, `task_debugging`, `task_profiling` | `debug`, `profile` |

For a web application, preserve client/server/shared boundaries and check the
generated browser behavior. A native binary, an emitted TypeScript file and an
executed browser UI are separate acceptance results. Use the advertised browser
adapter and the project's authored CSS/assets/components rather than replacing
the requested NEX application with an unrelated stack.

For device work, distinguish source support, a matching provider/SDK and actual
hardware execution. Select a fallback only if it preserves the user's required
behavior and disclose it. Pending platform support is not established by LLVM
supporting the CPU architecture.

For language migrations, read the guide referenced by the selected descriptor
and preserve namespace, history, revisions and physical source until the guarded
operation succeeds. Do not treat changing `nex.json` as a migration.

The maintained [model-independent language pack](https://github.com/sae-ru/NEX/tree/main/llm)
and [language specification](https://github.com/sae-ru/NEX/blob/main/docs/language.md)
are source references. Prefer the corresponding installed compiler's guides
when their versions differ from GitHub main.

## Web SDK discovery

Query only the needed selectors with `python3 <skill-dir>/scripts/api.py --nex PATH SELECTOR`.

| Task | Selector |
|---|---|
| WebSocket, SSE or long polling | `http_file_handlers.realtime` |
| Background jobs with SQLite and retries | `http_file_handlers.durable_jobs` |
| Browser npm dependencies and JS/TS bindings | `browser_bindings` |
| Streaming uploads, file replies or browser forms | `http_file_handlers` |

An older installed SDK may lack these fields. Use the guide and example
reported by the selected SDK. Read `docs/web-realtime.md#durable-background-jobs`
for the job contract and use the job ID or an application key for idempotency.
For a project with both server and browser entries, build each with its own
target and check the browser against the native server. Include the project's
reverse proxy when checking WebSocket upgrades and SSE delivery.

## Symbol context and repair

When the SDK advertises `source_syntax`, check ignored results with
`nex check --strict --json`. Inspect the proposed edits from
`nex fix --all --json`. Preserve error handling and rerun the affected tests
after any change. For non-sensitive examples, `nex test --show-values --json`
can include the actual and expected values. Generate boundary cases for a
supported pure function with `nex contract --kind boundaries --symbol NAME --directory NEW --json`
and run the returned `test_argv` in that directory.

For a larger change, request `nex context ENTRY --kind brief --symbol NAME --json`.
On older SDKs run `nex check ENTRY`, then `nex context --symbol NAME --json`. Expand
to related types, imports or callers when there is a concrete uncertainty.
Bounded context complements the physical source and tests. Graph-local IDs,
content hashes and revisions have different meanings; use the advertised
revision/source guards when applying graph operations.


For a failing source test, run `nex test ENTRY --repair-context --json` from the
project root. Use the requested test entry or the entry from `nex.json`. If an
older SDK rejects the flag and ships the separate
[`nex-repair-context.py` helper](https://github.com/sae-ru/NEX/releases/download/v1.0.0/nex-repair-context.py),
run it there with `python3` (Windows: `py -3`) when the flag is absent.
Read the failed comparison and function excerpt. When the excerpt delegates the
behavior, follow the corresponding named callee in `repair_context.inspect`
before reading more modules.
Recent SDKs follow calls inside lambdas to their source definitions. After the
edit, replay the diagnostic's test entry and symbol against the physical source.

If the failure has no repair context, use its code, span and a brief for the
failing symbol. Query `nex explain CODE --json` for an unfamiliar diagnostic.
Preserve the test's expected behavior.
