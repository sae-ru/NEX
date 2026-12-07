# NEXDoc

Use `///` directly above a declaration to describe its API. The compiler
supplies the signature, types, effects and source location. Use comments for
behavior, units, limits, and error conditions a caller needs to know.

```nex
module billing;

/// Returns the number of whole invoices that fit within a budget.
///
/// @param budget Available budget in cents.
/// @param unit_price Price of one invoice in cents.
/// @returns The count rounded down.
/// @error E_PRICE The price is zero or negative.
/// @error E_BUDGET The budget is negative.
/// @example
/// ```nex
/// assert(unwrap(invoice_count(1200, 450)) == 2);
/// ```
pub fn invoice_count(budget: i64, unit_price: i64) -> result<i64> {
  if unit_price <= 0 { return err("E_PRICE", "expected a positive price"); }
  if budget < 0 { return err("E_BUDGET", "expected a nonnegative budget"); }
  return ok(budget / unit_price);
}
```

The first paragraph is the summary. Use an empty `///` line between
paragraphs. A plain blank line or an ordinary `//` comment breaks the
association with the declaration. For module documentation, put the block
before `module`. The same convention applies to types, fields, enum cases,
traits, trait methods, named implementations and checked HTTP endpoints.

| Tag | Meaning |
| --- | --- |
| `@param name text` | Describe a declared argument or a field of the attached declaration. |
| `@returns text` | Describe the returned value, units or ordering. |
| `@error CODE text` | Explain when an error or trap with this code occurs. Repeat for additional codes. |
| `@example` | Start a Markdown example block. Use a fenced `nex` snippet for source. |
| `@see text` | Point to a related symbol or guide. |
| `@deprecated text` | Explain the supported replacement and any migration details. |

The documentation command diagnoses unknown tags, repeated parameter or
return entries, and parameter names absent from the attached signature.
Examples are documentation. Put executable checks in a `test fn` as well
when they should gate a change.

## Generate and inspect

```sh
nex doc src/main.nex
nex doc src/main.nex --output docs/api-reference.md
nex doc src/main.nex --symbol billing::invoice_count --json
nex doc --kind stdlib --symbol std::time::parse_iso8601 --json
nex doc --kind stdlib --output docs/stdlib-api.md
nex doc --revision HEAD --output docs/released-api.md
```

`nex doc` uses the project entry when the file is omitted. The project
reference includes its loaded modules and their public declarations. A
qualified module or top-level declaration name narrows the output. A short declaration
name works when it identifies a single symbol in the selected scope. A
qualified name can select a public symbol from a loaded dependency. Tests,
private declarations, specializations and function bodies stay outside the
reference.

The JSON envelope is `nex.documentation/1`. It includes the source language,
semantic revision, documentation hash and a list of documented modules. The
full SDK catalog spans multiple checked modules and has no single revision.
Each
declaration has a checked signature, a project-relative location and
structured tags. Fields and methods appear in their containing declaration.
The documentation hash covers the projected modules, including comments and
locations. Comment-only edits can change this hash while retaining the same
semantic revision. For a published reference with exact source comments, retain
the Git revision alongside the generated artifact. The archived mode uses
the source retained for the selected graph revision.

The generator checks the source and dependency lock without opening a writable
graph. SDK mode reads the installed library files and uses language 0.30.
For HTTP request and response schemas, use [the OpenAPI generator](api.md).
The [standard library reference](stdlib-api.md) lists the published signatures
and the [library guides](stdlib.md) show how they work together.
