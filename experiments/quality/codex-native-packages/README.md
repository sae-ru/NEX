# How much context does package lookup save?

On 14 December 2026 six new Codex sessions solved three small tasks in NEX 0.30. With `nex find` the three accepted solutions used **63,523 tokens**. Reading package declarations manually took **102,234 tokens**. The difference was 38,711 tokens (37.9%). Almost the entire difference was cached input.

| Task | Manual lookup | Cached input | `nex find` | Cached input | Accepted attempts |
| --- | ---: | ---: | ---: | ---: | --- |
| [CRC32](crc.nex) | 34,120 | 26,661 | 21,164 | 14,990 | 1/1 each |
| [SHA-256](sha.nex) | 34,015 | 30,252 | 21,189 | 14,993 | 1/1 each |
| [URL component](url.nex) | 34,099 | 26,669 | 21,170 | 14,993 | 1/1 each |
| **Total** | **102,234** | **83,582** | **63,523** | **44,976** | **3/3 each** |

The [comparison data](comparison.json) include every attempt in the paired run. Codex CLI 0.177.4 reported input tokens including cache hits. Total tokens equal input plus output. Manual discovery used 101,820 input and 414 output tokens. Search used 63,201 input and 322 output tokens. Counting uncached input plus output gives 18,652 versus 18,547, a difference of 105 tokens (0.56%). No provider prices were applied. Six discovery commands became three. Elapsed times including setup and external grading totalled 92.44 and 82.47 seconds respectively.

## What was measured

Each read-only session started with a temporary project, ten native packages already pinned and an empty module. Both prompts supplied the same import and call syntax. One requested inspection of `nex.json` and the relevant `vendor/*/bindings.nex`. The other requested a single-result search. The model returned source code. A separate harness ran the same hidden assertions in the interpreter and native backend for each pair. Source hashes matched within each pair. The first method alternated by task. At most two attempts were allowed, including feedback from a rejection.

The model was `gpt-6.3-astra` at low reasoning effort, with web search, plugins, apps and subagents disabled. Only the discovery and answer generation ran in Codex. This small experiment does not measure package installation, dependency selection on a network, large repairs or release work. There was one pair per task and no control over the provider's prompt cache.

## Earlier pilot and total spend

The [pilot](pilot.json) used a different SDK build and lacked the shared import hint. Two manual CRC32 attempts failed (68,219 tokens), as did both search attempts (308,624 tokens). Discovery had tried to use temporary files in a read-only session. The SDK was changed to read installed declarations directly. The follow-up gave both methods the same syntax hint. One pilot SHA-256 search was interrupted before a usage event arrived. Its cost is unknown.

Across both protocols the completed sessions used 170,453 manual and 372,147 search tokens, **542,600 recorded tokens plus the interrupted session**. The pilot involved different tasks and acceptance rates. The 37.9% figure applies only to the paired run. The two changes prevent attributing a pilot-to-final improvement solely to the SDK fix.

## Repeat

Prepare a trusted staged macOS SDK with the [ten native packages](../../../docs/native-packages.md) in `share/nex/registry`. Use an authenticated Codex CLI and an available model. This consumes account quota. The output directory must be new and should remain private because it contains raw session logs.

```sh
python3.12 experiments/quality/codex-native-packages/run.py \
  --nex "$SDK/bin/nex" --model gpt-6.3-astra --out "$HOME/nex-lookup-run"
```
