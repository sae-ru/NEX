# Graph migration to language 0.30

Discover the selected compiler with `nex describe --kind index --json`.
The compiler checks retained source with the original parser and semantic
identity before accepting a 0.30 candidate. Language 0.30 uses
`nex.program/18`, so unchanged source can receive a different revision hash.
Native cohorts bind the source version. Rebuild dependent native libraries
after migrating their source.

From an existing archived project, inspect a read-only plan:

```sh
nex migrate --kind plan --json
```

The only migration target in the current CLI is 0.30. Historic compilers retain
their original migration commands.

Check `origin_language`, `origin_verified`, `expected_revision`, `target_language`
and `target_valid`. Save the returned `candidate` object when source repairs or
new contract clauses are desired. Edit only its `sources`, retaining the origin,
source hash and target guards. A false/non-bool predicate or stale HEAD is refused
before a new graph revision is written.

For origins before0.18, the compiler does not retain their historical semantic
serializers. A plan can report `origin_verified: false` and `target_valid: true`:
the source is valid for the target, while its old semantic revision has not been
independently verified. Review the archived source and its trusted backup, and
exercise migration on a separate copy before updating an original store. Keep
the original graph; changing only a language field cannot establish its history.

Apply the checked candidate against the exact reviewed HEAD:

```sh
nex migrate --candidate reviewed-candidate.json --expected-revision OLD_HEAD_HASH --json
nex eval --revision HEAD --json
nex run --revision HEAD --profile release --json
```

For unchanged compatible source, omit `--candidate`. Migration retains original
revisions, table schema, identity namespace and local IDs. It changes the selected
HEAD and records the checked target. Original physical source, nex.json and locks
are not overwritten. Repeating a current migration does not add another revision.
Use an exported old graph JSON as the positional input when no original store
is available; verified modern origins must match their retained semantic hash.

Export the 0.30 source and dependency lock:

```sh
nex export --revision HEAD --directory ../project030 --json
```

Check and test that exported project before replacing an existing checkout.
Commit its `.nex` sources, nex.json, nex.build.json when present, tests and reviewed
nex.lock.json. `.nex/` is generated local graph/cache state; use `nex snapshot` and
`nex recover` for explicit portable graph backups when history/IDs must travel.
A recovered graph retains its mixed-version history. Build and execution use
the migrated 0.30 revision.

Current installed SDK and platform acceptance remain separate gates. See
[source contracts](source-contracts.md) for exact runtime semantics.
