# Codex repair with and without automatic context

Three new NEX 0.30 applications exercise a calculation several calls deep, an empty input, and an interface shared by two modules. The model receives the same project files, policy, failing test diagnostic and SDK access for both conditions. The brief condition also supplies the source and signatures of the first direct application callee of the failing test (as ordered by the SDK), and commands to inspect its callees. Only the checked program and diagnostic may select this context. The experiment has no access to a known repair location when it selects a function. Either agent can query the installed SDK manually.

The protocol below was fixed before requesting a model repair.

| Block | Sequential trial pairs in execution order |
|---|---|
| 1 | deep plain/brief, empty brief/plain, contract plain/brief |
| 2 | contract brief/plain, empty plain/brief, deep brief/plain |

Use 12 independent, ephemeral ChatGPT Codex sessions, the same model, low reasoning effort, a five-minute limit, and one Mac. Complete all ordinary repair attempts including failures. Report missing provider usage as unknown. If the service cannot start a model turn, record the infrastructure problem separately. Do not choose a successful retry in its place. Generate the private log directory once per campaign.

The primary measure is total elapsed time divided by accepted repairs. Start the clock before obtaining the diagnostic and brief. Stop after running the unchanged visible test and separate held-out test driver against a fresh copy of the submitted production sources; both must pass reference and native execution. Charge failed attempts to their condition. Keep model time, observed total input and output, cache-read input, uncached input and output separately. Count reasoning output once. Compare arms with the same set of tasks and report both replicate pairs. The cache operates at the service and is not reset between trials.

Ship the measured behavior in the SDK if the brief condition preserves acceptance in each project, reduces mean end-to-end time per accepted repair by at least 15% across the campaign and does not increase gross tokens per accepted repair. Report per-project results alongside the aggregate. Use visible source content examined up to the first edit as a secondary explanation, counting the injected production function as an examined file and excluding filename listings.

Run from the repository root with a ChatGPT-authenticated Codex CLI and a built NEX executable:

```sh
python3 -B experiments/quality/codex-repair-brief/campaign.py --nex build/nex --out build/codex-repair-brief-v1
```

The controller saves controls, session transcripts, patches and a protocol under the ignored output directory. Public results contain measurements and hashes.
