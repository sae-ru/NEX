# NEX coding contract

Start with the supplied Native NEX project context card. Inspect only missing symbols. Read `nex.json`, affected source and test. Follow nearby examples and preserve acceptance criteria. Use the project compiler. For older projects check `nex describe --field project_languages --json`. With a 0.30-only compiler, review archived graphs with `nex migrate --kind plan --json`. Pin historical revisions.

`nex init` prints the entry and `test_command`. Edit the entry and run `nex test --json` (or `nex test ENTRY --json`) once from the project root in the same tool call. Allow time for native compilation. Tests compare reference and native results. Use the web target for browser behavior. For file examples pipe JSON pairs into `nex sample --input INPUT --output OUTPUT` using the filenames the program opens. One build serves all pairs.

For failures run `nex test ENTRY --repair-context --json`. Start with the assertion and function excerpt. Follow `inspect` for callees. Replay `--symbol QUALIFIED_TEST` before the affected suite. Otherwise use `nex context ENTRY --kind brief --symbol QUALIFIED_NAME --json`. On older SDKs run `nex check ENTRY` before `nex context --symbol QUALIFIED_NAME --json`. For invalid source follow the file diagnostic.

Check `nex describe --field source_syntax --json` for inference, named fields, immutable updates and loops. Read each result on every path before overwrite or exit. Handle errors or propagate with `?`. Use `discard: expr;` only intentionally. Run `nex check --strict --json` where supported. Review `nex fix --all --json` before `--apply`. Retest. Use `nex test --show-values --json` only for non-sensitive data. For boundary tests run `nex contract --kind boundaries --symbol NAME --directory NEW --json` then the returned `test_argv` in NEW.

Find APIs and packages with `nex find "task description" --limit 1`. Add `--registry DIR` for a private catalog or `--registry URL` for a chosen HTTPS index. Use `nex dep add NAME@VERSION --registry PATH`, add imports, then `nex lock --json`. Verify the pin. Use `nex dep host NAME` only for trusted code.

Query only the help you need. Reuse results per build and language.
- For syntax, errors and flags use `nex guide --kind quick`, `nex explain CODE`, `nex help COMMAND`.
- Inspect capabilities with `nex describe --field PATH --json` or `nex describe --kind index --json`.
- Look up one API with `nex doc --kind stdlib --symbol std::MODULE::NAME --json`. For CLI, files, SQL, options, buffers and numbers query `standard_library.modules.<name>` or `nex guide --kind stdlib-application`.
- For CSV use `std/csv.nex` (open, next_row until empty list, close, write_row), `std/decimal.nex` (parse_i64), `std/file_io.nex` (write_all).
- For SDK 2.2+ tensors use `nex describe --field model.tensor_provider --json` and `docs/tensor.md`. Verify device and host grant.
- On SDK 2.3 servers use `std/json.nex` for external JSON. Preserve strict NEX wire messages. See JetStream in `docs/dependency-clients.md` and `nex model inspect` in `docs/model-tools.md`.
- For SDK 2.4 video use `nex describe --field model.tensor_provider.video --json` and `docs/video.md`. Reuse one decoder for nearby times with `frames_at` or `frames_at_jpeg`.

Keep checked arithmetic, left-to-right evaluation, short-circuiting, Unicode scalar string operations, immutable values and declared effects. Distinguish results, typed errors and fatal traps. Preserve client/server boundaries, grants and cleanup on all exits. For tasks, FFI, devices, ownership and migrations read the matching guide and sections of `llm/DETAILED_CODING_RULES.md`. Use revision and source guards for graph patches. Commit sources, tests, manifests and locks. Keep secrets and caches local.
