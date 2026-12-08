# Scoped compiler discovery

Toolchain0.87 adds readonly discovery projections. These are external tooling;
language0.16, canonical identities and graph history remain unchanged. Existing
`nex describe --json` and explicit `--kind full` return the complete existing
`nex.language/1` descriptor, including the additive `scoped_discovery` field.

```sh
nex describe --kind index --json
nex describe --field types --json
nex describe --field project_build.server_workload --json
nex describe --field source_concurrency.status --json
nex guide --kind bootstrap --json
```

The index returns `nex.discovery/1`, language/toolchain/compiler-build identity,
a hash of the complete descriptor, sorted top-level `fields` and lookup commands.
Select an indexed name or a dotted object path. The field response carries the
same envelope plus `field` and the exact untruncated `value` from the full
descriptor. Strings, numbers, booleans, objects, arrays and null retain their
JSON types. A field query neither adds support nor changes a pending capability
into an implemented one. The compiler build and descriptor hash bind the lookup;
neither is an authenticity signature.

Paths contain1..256 ASCII bytes and at most8 identifier components. Each component
starts with a letter or underscore; following characters may include digits.
Only object members can be traversed: there are no array indices, wildcards,
expressions, filesystem paths or graph reads. Unknown/malformed paths and
unsupported/mixed options fail with `E_OPTION`; there is no silent full-output
fallback. `--kind field --field PATH` is the explicit equivalent. `--kind index`
and `--kind full` cannot be combined with a field selection.

Discovery ignores physical project metadata, sources and Store contents. It
opens no graph and writes no files even inside an invalid/stale project. Plain
describe remains compatible; old SDKs may reject index/field options. For an old
SDK, inspect its full descriptor once instead of assuming new commands exist.

Use [BOOTSTRAP.md](../llm/BOOTSTRAP.md) as a short routing prompt, then follow the
model-independent workflow and applicable normative guides. Retrieve only
needed capability sections and graph contexts. Do not repaste the whole pack on
every turn. This reduces a discovery response's measured bytes; actual LLM
token/cost and task-success improvements require the [quality evaluation](quality.md).

## Legacy summary and language-pack consistency

The original `features` array is retained as a partial historical summary. It is
not an exhaustive list of current language support. `features_scope` says so;
current index responses identify legacy and recommended fields. A direct
`--field features` response keeps the original values and adds `value_complete:
false` and a route back to the capability index. Other field projections keep
their exact JSON types and values. These additions introduce no source syntax,
language migration, graph write or runtime authority.

Use scoped sections such as types, numeric_features, generic_features,
trait_features, source_exceptions, source_contracts, source_concurrency and
gpu_codegen for the corresponding current contract. A listed backend/type is
still subject to the placement and delivery limits in that section.

`language_pack_contract` registers every shared top-level capability field.
The maintained read-only check compares all their nested values and JSON types,
requires every registered field and rejects undeclared shared fields. The two
envelope schemas deliberately differ; manifest language_version must equal the
compiled descriptor version. Document indexes have a separate role and are not
pretended to be capability objects.

```sh
python3 tools/llm/language_pack.py --compiler /absolute/path/to/nex \
  --resources /absolute/path/to/resources --check
```

The tools are installed under share/nex/tools/llm. Matching installed delivery
and current platform checks remain separate from source implementation.


## Find an API by task

From a 0.30 project, or outside a project, use the following commands.

```sh
nex find "convert an ISO 8601 timestamp to UTC" --limit 1
nex find "прочитать CSV и разобрать целое число" --json
nex find "persistent background job queue" --limit 1
```

`nex find` searches checked names and comments and scores maintained task
phrases in English and Russian. It runs offline using the selected SDK.
It can also search public functions in the current project's checked imports.
If that project fails checking, the SDK results remain available. The
`project_api` JSON field records whether project discovery succeeded. For
a project pinned to an older language, use `--language-version 0.30` to
look at the current SDK separately from that project's checked APIs.

Each result has import paths and checked signatures. Common tasks include a
complete `demo.nex` with a test. Run it in a language 0.30 project, using
the stated fixtures and environment. In an environment value,
`{project}` means the absolute path to that project. PostgreSQL examples
need a separate test database and libpq. A signature-only match explicitly
has no maintained example. The JSON result uses schema `nex.find/1`.

The SDK ships examples for its two Workboard packages. Search checks those
signatures from the bundled versions and provides the exact installation
command. It leaves package installation to the user or agent. Search uses
the installed catalogue and project imports; it does not crawl public
repositories.
