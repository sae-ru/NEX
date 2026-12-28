# External JSON

A publisher may send a numeric ID and add keys over time. The native
server library projects the fields the consumer declares. The built-in
`decode_json<T>` still enforces the [NEX wire contract](language.md#typed-json-boundary)
for browser and service peers that use it.

```nex
module shipment;
import "std/json.nex" as json;
import "std/option.nex" as opt;

struct Item {
  id: i64;
  note: opt::Option<str>;
}

server test fn external_message() -> unit {
  let body = utf8_bytes("{\"id\":7,\"new_field\":true}");
  let item = unwrap(json::decode_bytes<Item>(body));
  assert(item.id == 7);
  assert(opt::value_or(item.note, "") == "");
  assert(unwrap(json::encode(item)) == "{\"id\":7,\"note\":null}");
}
```

Run `nex test examples/external-json/main.nex` from a checkout. The
[example](../examples/external-json/main.nex) also exercises nested arrays,
escaped keys, overflow and rejection of malformed messages. Production
handlers should check results before acknowledging a delivery.

| Call | Result |
| --- | --- |
| `decode<T>(text)`, `decode_bytes<T>(data)` | Typed projection. Bytes are parsed from an immutable UTF-8 view. |
| `encode(value)` | JSON text with numeric i64 and finite floats, or an error. |
| `get<T>(text, "/orders/0/id")` | A typed nested value. A missing path gives E_JSON_MISSING. |
| `get_or(text, "/priority", 5)` | A fallback when a path is absent or explicitly null. A type mismatch returns an error. |
| `select(text, pointer)` | The selected value as compact JSON text. |
| `keys(text, pointer)`, `kind(text, pointer)` | Object keys and the JSON type name. |

An empty JSON Pointer selects the whole document. Use `~1` for slash and
`~0` for tilde. Only canonical nonnegative array indices are accepted.
Every call validates the input. Decode one record to read several fields
efficiently. The result of `select` can differ in whitespace and numeric spelling.

Integers accept exact JSON integer tokens or canonical decimal strings in
signed 64-bit range. Fractional tokens, exponents and overflow fail for i64.
JavaScript clients must preserve precision for large JSON integers.
Missing required keys and duplicate names fail. Unknown record fields are
ignored. A missing or null `std::option::Option<T>` field becomes None.
Some encodes as its value and None as null. Avoid nested options when distinct
null states matter. Other enums, results and bytes retain their NEX tags or
base64 representation. Use plain records when interoperating with external tools.

Limits are 1 MiB input or encoded output, depth 64, 10,000 entries per
collection and 100,000 nodes. These operations run in server functions in
the interpreter and native backend. The browser wire format is unchanged.

## Deterministic formatting

Use `nex find "json dumps"` for a runnable example. Both
`json::dumps(text, options)` and `json::dumps_bytes(data, options)` return
`result<str>` for an arbitrary JSON document. The latter takes UTF-8 bytes.

```nex
import "std/json.nex" as json;

server test fn stable() -> unit {
  let input = "{\"z\":1.0,\"a\":true}";
  let options = json::Format(true, false, ",", ":");
  assert(unwrap(json::dumps(input, options)) == "{\"a\":true,\"z\":1.0}");
}
```

The fields in order are `sort_keys`, `ensure_ascii`, `item_separator` and
`key_separator`. Sorting compares Unicode scalar values recursively.
Disabling sorting preserves input order. Arrays keep their order in either
mode. Integer tokens stay integral and floating-point tokens retain a decimal
point or exponent. Use `json::Format(true, true, ", ", ": ")` for sorted
ASCII output with spaces. Each separator accepts its punctuation exactly once
and optional JSON whitespace, up to 64 bytes. Invalid input, duplicate names,
invalid separators or exceeding the document limits above return errors.
Existing typed encoders and their defaults are unchanged.
