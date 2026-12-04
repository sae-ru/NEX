# Native NEX tokens per accepted CSV change

On 4 December 2026, Codex built a native revenue-reporting utility from an empty folder, then extended it to account for refunds in a fresh session. The second agent received the accepted application from stage one. Both workflows used macOS ARM64, NEX language 0.30, SDK 1.1 development builds and Codex CLI 0.173.0-alpha.4.1 with gpt-6.2-sol at low reasoning effort.

| Workflow | Create | Add refunds | Uncached input | Cached input | Output | Total |
|---|---:|---:|---:|---:|---:|---:|
| Previous workflow, plugin 0.1.8 | 148,081 | 87,378 | 21,430 | 211,456 | 2,573 | 235,459 |
| First task-card design | 34,463 | 51,712 | 10,395 | 73,088 | 2,692 | 86,175 |
| Final task card | 22,819 | 23,651 | 7,866 | 36,352 | 2,252 | 46,470 |

The totals include all attempts, tool calls and final answers. Cached input counts once. Each stage passed on its first submission. The two task-card experiments together consumed 132,645 tokens. The final workflow used 80.3% fewer tokens than the previous workflow on this task.

The baseline loaded skill instructions during the session. In the final workflow the caller ran `nex prompt` before starting Codex. For stage one the caller selected CSV, integer parsing, insertion-ordered map and file write operations. For stage two the card included the accepted entry source and launcher. Plugin auto-loading was disabled in the measured task-card sessions. Each agent filled in a shell template and used a single tool call to write the native source and run examples. Independent acceptance ran the project launcher in a clean copy and compared the output bytes on three cases for creation and six for refunds.

The measurements cover one two-stage run per workflow. Token counts describe this Codex task and include cache hits at their full token count. They do not estimate monetary cost or performance for other models, operating systems or projects. [Task and cases](contract.json) · [Per-stage counters and output hashes](results.json)
