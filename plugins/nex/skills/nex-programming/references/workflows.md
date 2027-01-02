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

## Packages and generated bindings

SDK 2.1 supports offline `nex find "task" --limit 1 --json`, including installed packages even before import. Supply `--registry DIR` for a local catalog or `--registry https://HOST/registry` for a selected HTTPS index. A remote lookup downloads matching releases. Read the first declaration, import and `package`. For an uninstalled dependency use its `install_argv` from a trusted source, compare the pin with `sha256`, then run `nex dep verify`. Keep exact project pins. The `nex_adapters` CLI package needs a separate, operator-selected subprocess grant per operation. Use the installed `tools/optional_packages/README.md` before requesting any of those adapters. Consume a system or prebuilt package before writing a custom adapter.

Only for explicitly trusted native code, review the platform, bundle and exports, then run `nex dep host NAME` or supply comma-separated names. Use the returned file with `--foreign` for a test or `--nex-foreign` for a standalone app. Execute the focused example and test the actual application. A digest identifies bytes. It cannot establish publisher trust.

For trusted local headers see `nex help bindgen` and the SDK's `examples/native-packages`. Select named functions and explicit byte pairs. The generator accepts C++ strings, string views, byte spans, vectors and fixed byte arrays. For private shared dependencies list only reviewed `bundle_dirs` and check the inventory. For a local JSON service contract use `nex openapi SPEC.json --name NAME --version X.Y.Z --directory REGISTRY`. Both produce immutable local registry entries. Check `nex help COMMAND` on older SDKs and use an existing reviewed adapter if the generator lacks the required type.

## Web SDK discovery

Query only the needed selectors with `python3 <skill-dir>/scripts/api.py --nex PATH SELECTOR`.

| Task | Selector |
|---|---|
| WebSocket, SSE or long polling | `http_file_handlers.realtime` |
| Background jobs with SQLite and retries | `http_file_handlers.durable_jobs` |
| Browser npm dependencies and JS/TS bindings | `browser_bindings` |
| Native OIDC / Keycloak sign-in (SDK 2.9) | `browser_bindings.ui.oidc` |
| Streaming uploads, file replies or browser forms | `http_file_handlers` |

For native sign-in, use `nex ui oidc --directory NEW`. Follow `docs/sdk29.md`
and supply the compiled server with `--oidc /absolute/private/oidc.json`.
Keep the secret, tokens, roles and object permissions on the server. For multiple
instances, apply the generated `oidc-postgres.sql`, configure `session_store`
and use the same private encryption key on each server. Check login on one node,
renewal on another and revocation on both. Use a regular build with libpq.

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

## Numeric code and inference

On SDK 2.2 or newer, read `nex describe --field model.tensor_provider --json` and
`docs/tensor.md` from the selected SDK. Build only the required features
using `bash tools/tensor/build.sh NEW_DIRECTORY` under its resource root.
For example, `NX_FEATURES=opencv` selects direct OpenCV. Use the exact
generated import, opaque Tensor type and matching `--foreign foreign.json`
(`--nex-foreign` for an executable). Pin each authorized model and deploy
it under `NEX_TENSOR_MODEL_DIR`. Keep vendor libraries on the target.

On Windows x64 use tools/tensor/build.ps1 for base and CPU ORT. On Linux
use nvdec for next_cuda_rgb with resident TensorRT inputs. Check telemetry
and explicit transfers. Run providers that may hang in a separate worker under
nex-supervise with a timeout per attempt. Enable retries only if
replaying the operation is safe.

Batch by the leading tensor dimension. Use prepare_shaped for derived output
axes. Use execute for retained inputs and
execute_with to bind new inputs with compatible output shapes. For a pending
inference call use infer_async and collect,
including the error path. Close resources when finished. Check both shape
and values. Measure warmed inference with completed outputs, separately
from transfers. Report the graph, runtime, backend, device, sample counts,
result checks and paired time ratios. Never infer hardware availability
from a compiler descriptor or the presence of an SDK.

## Video batches

For SDK 2.4+, check `nex describe --field model.tensor_provider.video --json`
and the SDK's docs/video.md. Generate `tensor.nex` with NX_FEATURES=ffmpeg.
For adjacent time offsets in microseconds use `frames_at_jpeg` for encoded
bytes or `frames_at` for BGR. For a live source use `decode_batch`.
Read the actual timestamps with `video_batch_pts`. Retained frames, jobs,
decoder leases and batches require `resource_close`. Check the selected
hardware decoder on the target before promising acceleration.

## SDK 2.3 integrations

- For external UTF-8 bytes call `json::decode_bytes<T>`. Optional fields use
  `std::option::Option<T>`. Read a nested field with `json::get<T>` and a JSON Pointer.
- For JetStream use a matching prebuilt kit or `bash tools/jetstream_provider/build.sh NEW_DIR`.
  The operator supplies NEX_JETSTREAM_ENDPOINTS and the foreign host grant.
  A Compose alias requires explicit transport selection. See docs/dependency-clients.md.
- Inspect a trusted graph with `nex model inspect FILE --json`, then check conversion
  with `nex model verify MODEL.onnx --manifest compare.json --json`.
  Bind SafeTensors to matching ONNX initializers or load a named weight with
  the weights provider. Use forward_many for multiple TorchScript inputs and outputs.
  See docs/model-tools.md for the offline preparation dependencies.

Check SDK capabilities before using 2.0 APIs. Query the exact operations you need in
`std/dense.nex`, `std/storage.nex`, `std/mapped.nex` or `std/model.nex`.
For fixed-shape inference, inspect `nex describe --field model.session_provider --json`.
Use the selected SDK's `tools/models/prepare_session.py` under `share/nex`.
Pin the model and prepared module, reuse a session, and verify the requested
provider on the target hardware. For independent frames with one input and
one output, `--batch` adds `infer_batch_bytes`. Respect the reported frame
and aggregate byte limits. Measure single-frame latency separately from
amortized throughput. Use `--benchmark DIR` with two distinct inputs
`x0` and `x1`, then run `bench_session.py` in the generated project.
For GPU chains see `docs/models.md`. Include copies and synchronization
when reporting host-to-host latency. Keep raw timings and model hashes.
