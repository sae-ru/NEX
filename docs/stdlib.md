# Checked source standard library

Toolchain 0.170 extends the ordinary 0.28 source modules with linear list construction. These functions compile
through the same checker/reference/native/TypeScript pipeline as application
source. The 0.167 additions remain ordinary source helpers; 0.170 list helpers use
the separately advertised [list constructor](list-construction.md). No authority
or automatic language migration is introduced. Discover the selected compiler before importing:

This capability indexes streaming CSV, file writes, decimal integers, text, lists, math and collections. Network, UI,
compute, model and provider modules retain their separate descriptor sections;
absence from this small index does not disable those libraries.

```sh
nex describe --field standard_library --json
nex guide --kind stdlib --json
```

```nex
import "std/text.nex" as text;
import "std/list.nex" as seq;
import "std/math.nex" as math;
```

Use `seq` or `lists` as the list import alias: `list` is a reserved type keyword.
The module's logical name is `std::lists`. Imports are checked source dependencies,
not implicit globals. The [runnable project](../examples/stdlib/nex.json) includes
its reviewed dependency lock.

## API reference

The [generated reference](stdlib-api.md) lists public declarations, signatures
and source documentation for every installed module. Look up an individual
symbol with `nex doc --kind stdlib --symbol NAME --json`.
[How to write API comments](nexdoc.md)

## Time, paths, formats and system libraries

The [application libraries guide](stdlib-everyday.md) covers clocks and dates,
IANA zones, filesystem discovery, regex, Unicode, exact decimals, archives,
configuration formats, random IDs, logging and process execution.

## Streaming CSV and file I/O

SDK 1.1 provides these imports for ordinary applications. The CSV reader uses typed cells and requires a language 0.30 project.

```nex
import "std/csv.nex" as csv;
import "std/decimal.nex" as decimal;
import "std/file_io.nex" as stream;
```

Open a reader with `csv::open(path) -> result<csv::Reader> !{fs,state}`. Each `csv::next_row(reader) -> result<list<str>> !{fs,state}` returns one record, including the first. The application decides whether that record is a header. An empty list means end of input. A blank record contains one empty string. The reader keeps a 64 KiB input block and the record under construction in memory. Handles copied from one reader share its position. Call `csv::close(reader) -> bool !{fs}` when finished. A read or parse error closes the input and subsequent reads report `E_CSV_CLOSED`.

Fields are UTF-8, separated by commas. Double quotes delimit fields and two consecutive quotes encode a literal quote. Quoted fields may contain line breaks. Records may end in LF, CRLF, CR or end of file. Invalid quoting returns `E_CSV` and invalid UTF-8 propagates the decoder error. Whitespace is part of a field.

`csv::write_row(output, fields) -> result<i64> !{fs}` quotes fields as needed, emits an LF and returns the byte count. Supply at least one field. For arbitrary bytes use `stream::write_all(output, data) -> result<i64> !{fs}`. It retries the unwritten suffix on a short write and reports `E_FILE` on zero or impossible progress. Both calls can leave a prefix in the file on an I/O error. The caller owns the output handle and checks flush and close where needed.

`decimal::parse_i64(value) -> result<i64>` accepts an optional ASCII sign followed by ASCII decimal digits. Leading zeroes are accepted. For example, `"-005"` produces `-5`. Parsing reports the first failure from left to right. A missing digit, whitespace or a non-digit produces `E_INTEGER_FORMAT`. Exceeding the signed 64-bit range produces `E_RANGE`.

## Text

| Function | Behavior |
| --- | --- |
| `starts_with(value,prefix)` / `ends_with(value,suffix)` | Existing exact, case-sensitive checks; empty prefix/suffix matches. |
| `join(list<str>,separator)` | Concatenate in order; empty list gives `""`. |
| `find(value,needle)` | First Unicode scalar index, or `-1`; empty needle gives0. |
| `split(value,separator)` | Left-to-right non-overlapping matches, retaining leading/trailing/adjacent empty fields. |
| `replace(value,needle,replacement)` | Replace all non-overlapping matches; no regex or replacement interpolation. |
| `trim(value)` | Remove leading/trailing Unicode17.0.0 `White_Space`; preserve interior text. |

All comparisons are exact. No normalization, locale or case folding is implied.
An empty split separator returns Unicode scalar strings (`"xЯ🌍"` becomes
`["x","Я","🌍"]`); empty input then returns `[]`. A nonempty separator on empty
input returns `[""]`. An empty replacement needle inserts before, between and
after scalars; on empty input it inserts once. Embedded NUL is ordinary text.
Scalars are not grapheme clusters, so a combining sequence can be split.

Trim uses the25 code points in the pinned
[Unicode17.0.0 property data](https://www.unicode.org/Public/17.0.0/ucd/PropList.txt).
It preserves U+200B, U+FEFF and Python's extra U+001C..U+001F whitespace.

The search is an independent NEX implementation of the Two-Way algorithm by
[Crochemore and Perrin](https://monge.univ-mlv.fr/~mac/Articles-PDF/CP-1991-jacm.pdf);
the [CPython algorithm notes](https://raw.githubusercontent.com/python/cpython/main/Objects/stringlib/stringlib_find_two_way_notes.txt)
also explain its periodic-memory and critical-factorization rules. Search uses
byte indices internally over already-valid UTF-8. A valid nonempty needle starts
with a leading byte, so a match starts/ends on scalar boundaries. Public `find`
converts the byte position to a scalar index. No arbitrary byte slice is exposed
as unchecked text.

For n input bytes and m needle bytes, search needs O(n+m) comparisons and a
constant number of search indices; UTF-8/bytes conversion still costs storage.
Split searches/counts then constructs balanced field lists: O(n+m+k log(k+1))
work for k fields. Join uses balanced concatenation, O(k+B log(k+1)) copied bytes
for B output bytes; replacement also includes its O(n+m) search work. These
source implementations avoid repeatedly copying a growing prefix. `join` itself
retains that balanced bound. A separate language-level [`str(...)` text
constructor](text-construction.md) (toolchain 0.171) appends pieces to a private
buffer and performs one linear final join; it is not a stdlib function and makes
no measured-throughput claim.

## Lists

| Function | Contract |
| --- | --- |
| `generate<T>(count,fn(i64)->T)` | Generate count elements in index order; negative count traps E_ASSERT. |
| `map<T,U>(values,fn(T)->U)` | One call per input, left-to-right; ordered output. |
| `filter<T>(values,fn(T)->bool)` | One call per input, left-to-right; preserve selected order. |
| `fold<T,U>(values,initial,fn(U,T)->U)` | Left fold; empty input returns initial. |
| `any` / `all` | Short-circuit in input order; empty results false/true respectively. |
| `find_index(values,predicate)` | First matching index, or `-1`. |
| `reverse(values)` | A new reversed list; input/aliases stay unchanged. |
| `sort_by(values,less)` | Stable mergesort; pure `less` must be a strict weak ordering. |
| `sort<T:ordered>(values)` | Ascending i64/f64; use `sort_by` for records or other supported values. |

Map/filter/fold/any/all/find_index use inferred effect parameters; the caller
declares the inferred effects. Sorting retains pure comparators. These are
sequential helpers and create no
worker threads, channels or implicit IO grants. Ordinary instantiated value,
realm, capture and ownership checks still apply. Use the separate `parallel_map`
operation only when its concurrency limits/semantics are intended. The direct
list constructor already infers callback effects, including task suspension.

The constructor appends to one unpublished buffer, then publishes it immutable.
Generate/map/filter/reverse need O(n) source traversal and amortized O(n) native/
reference element construction. TypeScript avoids full-prefix array copies;
its array storage cost is engine-dependent. Fold/any/all/find_index still visit
at most n elements. Stable sort now performs O(n log(n+1)) comparisons and
reference construction: each merge uses an immutable cursor and one bulk output,
with O(log(n+1)) sort recursion. Callback and state/value costs are additional.
The earlier 0.167 balanced-concatenation implementation and its scoped O(n log n)
map / O(n log² n) sort copy bounds remain historical evidence, not current costs.
These structural bounds do not establish C++ vector throughput or token savings.

## Containers

[`std/map.nex`](containers.md) and [`std/set.nex`](containers.md) provide
immutable insertion-ordered `Map<K,V>` and `Set<T>` source containers.
`std/set.nex` includes `union`, `intersection` and `difference` helpers.
[`std/queue.nex`](containers.md), [`std/stack.nex`](containers.md) and
[`std/deque.nex`](containers.md) provide FIFO `Queue<T>`, LIFO `Stack<T>` and
double-ended `Deque<T>` with `E_EMPTY` results, and
[`std/priority_queue.nex`](containers.md) provides an ascending minimum
`PriorityQueue<T: ordered>`. These retained APIs are list-backed; end copying
is O(n), repeated-prefix construction loops can be O(n²), and peeks/counts are
O(1). See
[Container APIs](containers.md) for limits.

Toolchain 0.247 also provides [`std/ordered_map.nex` and
`std/ordered_set.nex`](ordered-containers.md): persistent AVL trees with pure
comparators, O(log(n+1)) lookup/update and O(n) ordered enumeration. Existing
list-backed modules preserve their API and insertion order.

The [insertion-ordered hash map](insertion-ordered-map.md) preserves key order under updates and appends a removed key when reinserted.

Toolchain0.273 adds [hash map/set](hash-containers.md) and stable byte/text/integer
hash helpers as ordinary source modules. A persistent four-bit radix trie uses
all64 hash bits, at most17 path nodes and explicit full-hash collision buckets.
Updates preserve old snapshots; traversal has hash order. Compiled source pins,
custom hash/equality, set algebra and source030 task composition retain their
explicit contracts.

Toolchain0.274 adds [sequence/fifo/lifo/heap](sequence-containers.md): a persistent
indexed AVL deque, worst-case logarithmic FIFO paths, constant-time linked stack
heads and a logarithmic leftist priority heap. Traversal and validation handle
deep stack/left-heap chains iteratively. Existing flat-list APIs retain their
layouts; repeated-prefix copy bounds are now described explicitly.

Toolchain 0.248 adds [`std/java_int.nex`](java-integers.md), an explicit nominal
32-bit Java integer domain with wrapping arithmetic, bits/shifts, narrowing
and typed division errors. Its representation uses checked i64 source arithmetic;
machine i32 and general Java/Python compatibility remain pending. This prepares
language semantics without implementing a project converter.

Toolchain0.266 adds [`std/java_long.nex`](java-long.md), a nominal signed64
domain with exact wrapping arithmetic, bits/shifts, narrowing/sign extension
and typed division errors. Ordinary checked i64 operators remain unchanged.
The implementation uses bounded source arithmetic, rather than a new primitive
type; specialized lowering and Java/Python runtime compatibility remain pending.

`std/list.nex` `generate`, `map`, `filter`, `fold`, `any`, `all`, `find_index` and `sort_by` use inferred effect parameter `?E`:
a callback's effects flow into the named function's result and must be declared
by the caller. Pure callbacks infer the empty set, so existing calls keep their
meaning. See [inferred effect parameters](effect-parameters.md).

## Integer math

`min`, `max`, `clamp` and `abs` keep their existing i64 signatures. `clamp` checks
`lower<=upper`; `abs(MIN)` remains a checked overflow. New functions:

- `sign(value)` returns -1/0/1 without negating MIN.
- `floor_div(a,b)` and `ceil_div(a,b)` round the exact quotient toward negative
  and positive infinity. Divide-by-zero and MIN/-1 retain checked traps.
- `pow_i64(base,exponent)` uses exponentiation by squaring, O(log(exponent+1))
  multiplications. Exponent must be nonnegative (`E_ASSERT`);0⁰ is1. All products
  are checked, and the unnecessary final square is skipped (so MIN¹ is valid).
- `gcd(a,b)` and `lcm(a,b)` return a nonnegative `result<i64>`. Gcd(0,0) is0;
  lcm with either operand0 is0. Negative magnitudes allow MIN inputs without
  overflowing abs. An unrepresentable positive answer returns `E_MATH_OVERFLOW`;
  it is an ordinary result value, distinct from fatal arithmetic traps.

## Pins and validation

The compiled descriptor contains SHA256 pins for every advertised source module. CMake
refreshes them when a library file changes. `nex lock` still uses its existing
content-hash dependency format. A pre-existing project with old pins must fail
until its dependency update is reviewed and `nex lock` is run explicitly. A
retained graph/export keeps its captured old library; no pin is silently rewritten.
Commit the source/manifest and reviewed `nex.lock.json`; keep `.nex/` out of Git.

Focused checks cover the actual algorithms, Unicode/NUL/empty boundaries,
stable ordering/immutability, integer extremes, rejected effects/types and a
guarded dependency update. Reference/native Debug+Release and strict/executed
TypeScript are separate observations. Complete SDK/platform qualification and a
new versioned local-Qwen efficiency study remain pending.

[Recorded0.167 validation](evidence/stdlib-0.167.0-2026-11-11.json) pins the compiler, source commit, test scope and retained failures.
