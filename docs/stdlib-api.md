# NEX standard library API

Generated from checked SDK sources with `nex doc --kind stdlib`. See [NEXDoc](nexdoc.md) for the source comment format and [library guides](stdlib.md) for behavior and examples.

## Modules

- [`std::algorithm`](#stdalgorithm)
- [`std::api`](#stdapi)
- [`std::archive`](#stdarchive)
- [`std::arena`](#stdarena)
- [`std::async_io`](#stdasync_io)
- [`std::bigint`](#stdbigint)
- [`std::binary`](#stdbinary)
- [`std::buffer`](#stdbuffer)
- [`std::cli`](#stdcli)
- [`std::commands`](#stdcommands)
- [`std::compute`](#stdcompute)
- [`std::csv`](#stdcsv)
- [`std::decimal`](#stddecimal)
- [`std::dense`](#stddense)
- [`std::deque`](#stddeque)
- [`std::device`](#stddevice)
- [`std::dns`](#stddns)
- [`std::fifo`](#stdfifo)
- [`std::file_io`](#stdfile_io)
- [`std::fixed_decimal`](#stdfixed_decimal)
- [`std::float32`](#stdfloat32)
- [`std::float_math`](#stdfloat_math)
- [`std::fs`](#stdfs)
- [`std::geo`](#stdgeo)
- [`std::glob`](#stdglob)
- [`std::hash`](#stdhash)
- [`std::hash_map`](#stdhash_map)
- [`std::hash_set`](#stdhash_set)
- [`std::heap`](#stdheap)
- [`std::http`](#stdhttp)
- [`std::http_client`](#stdhttp_client)
- [`std::http_files`](#stdhttp_files)
- [`std::http_stream`](#stdhttp_stream)
- [`std::i18n`](#stdi18n)
- [`std::insertion_ordered_map`](#stdinsertion_ordered_map)
- [`std::integers`](#stdintegers)
- [`std::java_int`](#stdjava_int)
- [`std::java_long`](#stdjava_long)
- [`std::json`](#stdjson)
- [`std::lifo`](#stdlifo)
- [`std::lists`](#stdlists)
- [`std::log`](#stdlog)
- [`std::map`](#stdmap)
- [`std::mapped`](#stdmapped)
- [`std::math`](#stdmath)
- [`std::matrix`](#stdmatrix)
- [`std::mobile`](#stdmobile)
- [`std::model`](#stdmodel)
- [`std::mutable`](#stdmutable)
- [`std::net`](#stdnet)
- [`std::nms`](#stdnms)
- [`std::numeric`](#stdnumeric)
- [`std::option`](#stdoption)
- [`std::ordered_map`](#stdordered_map)
- [`std::ordered_set`](#stdordered_set)
- [`std::packed`](#stdpacked)
- [`std::path`](#stdpath)
- [`std::priority_queue`](#stdpriority_queue)
- [`std::process`](#stdprocess)
- [`std::queue`](#stdqueue)
- [`std::random`](#stdrandom)
- [`std::ranges`](#stdranges)
- [`std::recovery`](#stdrecovery)
- [`std::regex`](#stdregex)
- [`std::sequence`](#stdsequence)
- [`std::set`](#stdset)
- [`std::sql`](#stdsql)
- [`std::stack`](#stdstack)
- [`std::storage`](#stdstorage)
- [`std::tcp`](#stdtcp)
- [`std::text`](#stdtext)
- [`std::time`](#stdtime)
- [`std::time_format`](#stdtime_format)
- [`std::time_zone`](#stdtime_zone)
- [`std::toml`](#stdtoml)
- [`std::ui`](#stdui)
- [`std::unicode`](#stdunicode)
- [`std::uuid`](#stduuid)
- [`std::web`](#stdweb)
- [`std::worker`](#stdworker)
- [`std::xml`](#stdxml)

## `std::algorithm`

Ordered searches and stable selection of user records.

Import from `std/algorithm.nex`.

### `std::algorithm::Bounds`

```nex
pub struct Bounds
```

[Source `@std/algorithm.nex:5`](../lib/algorithm.nex#L5)

#### `std::algorithm::Bounds::first`

```nex
first: i64
```

[Source `@std/algorithm.nex:6`](../lib/algorithm.nex#L6)

#### `std::algorithm::Bounds::end`

```nex
end: i64
```

[Source `@std/algorithm.nex:7`](../lib/algorithm.nex#L7)

### `std::algorithm::equal_range`

```nex
pub fn equal_range<T, K>(items: list<T>, key: K, compare: fn(T, K) -> i64) -> Bounds
```

A half-open interval containing all matching elements in a sorted list.

[Source `@std/algorithm.nex:41`](../lib/algorithm.nex#L41)

### `std::algorithm::lower_bound`

```nex
pub fn lower_bound<T, K>(items: list<T>, key: K, compare: fn(T, K) -> i64) -> i64
```

Find the first position at which compare(element, key) is nonnegative.

[Source `@std/algorithm.nex:11`](../lib/algorithm.nex#L11)

### `std::algorithm::nth_by`

```nex
pub fn nth_by<T>(items: list<T>, rank: i64, before: fn(T, T) -> bool) -> result<T> !{state}
```

Select one zero-based rank without sorting the selected records.

[Source `@std/algorithm.nex:121`](../lib/algorithm.nex#L121)

### `std::algorithm::top_k_by`

```nex
pub fn top_k_by<T>(items: list<T>, k: i64, before: fn(T, T) -> bool) -> result<list<T>> !{state}
```

Best k records in comparator order with stable ties. Uses k scratch indices.

[Source `@std/algorithm.nex:97`](../lib/algorithm.nex#L97)

### `std::algorithm::upper_bound`

```nex
pub fn upper_bound<T, K>(items: list<T>, key: K, compare: fn(T, K) -> i64) -> i64
```

Find the first position strictly greater than the search key.

[Source `@std/algorithm.nex:26`](../lib/algorithm.nex#L26)

## `std::api`

Import from `std/api.nex`.

### `std::api::Context`

```nex
pub struct Context
```

[Source `@std/api.nex:4`](../lib/api.nex#L4)

#### `std::api::Context::user`

```nex
user: str
```

[Source `@std/api.nex:5`](../lib/api.nex#L5)

#### `std::api::Context::request_id`

```nex
request_id: str
```

[Source `@std/api.nex:6`](../lib/api.nex#L6)

## `std::archive`

In-memory ZIP, tar, and gzip operations through native libarchive.

Import from `std/archive.nex`.

### `std::archive::File`

```nex
pub struct File
```

An archive entry containing a relative UTF-8 path and its uncompressed data.

[Source `@std/archive.nex:5`](../lib/archive.nex#L5)

#### `std::archive::File::path`

```nex
path: str
```

[Source `@std/archive.nex:6`](../lib/archive.nex#L6)

#### `std::archive::File::content`

```nex
content: bytes
```

[Source `@std/archive.nex:7`](../lib/archive.nex#L7)

### `std::archive::gunzip`

```nex
pub server fn gunzip(data: bytes, output_limit: i64) -> result<bytes>
```

Expand a gzip stream within the requested byte limit.

[Source `@std/archive.nex:38`](../lib/archive.nex#L38)

### `std::archive::gzip`

```nex
pub server fn gzip(data: bytes, output_limit: i64) -> result<bytes>
```

Compress bytes into a gzip stream within the output byte limit.

[Source `@std/archive.nex:33`](../lib/archive.nex#L33)

### `std::archive::pack`

```nex
pub server fn pack(format: str, files: list<File>, output_limit: i64) -> result<bytes>
```

Pack ordinary files as zip or tar within the output byte limit.

[Source `@std/archive.nex:11`](../lib/archive.nex#L11)

### `std::archive::unpack`

```nex
pub server fn unpack(format: str, data: bytes, output_limit: i64) -> result<list<File>>
```

Read ordinary file entries from zip or tar within the expanded byte limit.

[Source `@std/archive.nex:25`](../lib/archive.nex#L25)

## `std::arena`

Per-invocation typed slices. Reset invalidates every alias and retains capacity.

Import from `std/arena.nex`.

### `std::arena::F32`

```nex
pub struct F32
```

[Source `@std/arena.nex:69`](../lib/arena.nex#L69)

#### `std::arena::F32::owner`

```nex
owner: cell<i64>
```

[Source `@std/arena.nex:70`](../lib/arena.nex#L70)

#### `std::arena::F32::epoch`

```nex
epoch: i64
```

[Source `@std/arena.nex:71`](../lib/arena.nex#L71)

#### `std::arena::F32::start`

```nex
start: i64
```

[Source `@std/arena.nex:72`](../lib/arena.nex#L72)

#### `std::arena::F32::count`

```nex
count: i64
```

[Source `@std/arena.nex:73`](../lib/arena.nex#L73)

### `std::arena::I32`

```nex
pub struct I32
```

[Source `@std/arena.nex:34`](../lib/arena.nex#L34)

#### `std::arena::I32::owner`

```nex
owner: cell<i64>
```

[Source `@std/arena.nex:35`](../lib/arena.nex#L35)

#### `std::arena::I32::epoch`

```nex
epoch: i64
```

[Source `@std/arena.nex:36`](../lib/arena.nex#L36)

#### `std::arena::I32::start`

```nex
start: i64
```

[Source `@std/arena.nex:37`](../lib/arena.nex#L37)

#### `std::arena::I32::count`

```nex
count: i64
```

[Source `@std/arena.nex:38`](../lib/arena.nex#L38)

### `std::arena::Pool`

```nex
pub struct Pool
```

[Source `@std/arena.nex:5`](../lib/arena.nex#L5)

#### `std::arena::Pool::storage`

```nex
storage: std::storage::Arena
```

[Source `@std/arena.nex:6`](../lib/arena.nex#L6)

#### `std::arena::Pool::quota`

```nex
quota: i64
```

[Source `@std/arena.nex:7`](../lib/arena.nex#L7)

### `std::arena::alloc_f32`

```nex
pub fn alloc_f32(pool: Pool, count: i64) -> result<F32> !{state}
```

Allocate zero-initialized f32 elements without a separate backing buffer.

[Source `@std/arena.nex:77`](../lib/arena.nex#L77)

### `std::arena::alloc_i32`

```nex
pub fn alloc_i32(pool: Pool, count: i64) -> result<I32> !{state}
```

Allocate zero-initialized i32 elements without a separate backing buffer.

[Source `@std/arena.nex:42`](../lib/arena.nex#L42)

### `std::arena::close`

```nex
pub fn close(pool: Pool) -> result<bool> !{state}
```

Release capacity and invalidate the owner.

[Source `@std/arena.nex:22`](../lib/arena.nex#L22)

### `std::arena::create`

```nex
pub fn create(quota: i64) -> result<Pool> !{state}
```

Reserve a hard byte budget shared by all views of this pool.

[Source `@std/arena.nex:11`](../lib/arena.nex#L11)

### `std::arena::fill_f32`

```nex
pub fn fill_f32(view: F32, value: f64) -> result<bool> !{state}
```

Fill an entire live slice after checking the scalar range.

[Source `@std/arena.nex:84`](../lib/arena.nex#L84)

### `std::arena::fill_i32`

```nex
pub fn fill_i32(view: I32, value: i64) -> result<bool> !{state}
```

Fill an entire live slice after checking the scalar range.

[Source `@std/arena.nex:49`](../lib/arena.nex#L49)

### `std::arena::get_f32`

```nex
pub fn get_f32(view: F32, index: i64) -> result<f64> !{state}
```

Read one live element relative to its slice.

[Source `@std/arena.nex:89`](../lib/arena.nex#L89)

### `std::arena::get_i32`

```nex
pub fn get_i32(view: I32, index: i64) -> result<i64> !{state}
```

Read one live element relative to its slice.

[Source `@std/arena.nex:54`](../lib/arena.nex#L54)

### `std::arena::put_f32`

```nex
pub fn put_f32(view: F32, index: i64, value: f64) -> result<bool> !{state}
```

Update one element without copying the slice.

[Source `@std/arena.nex:97`](../lib/arena.nex#L97)

### `std::arena::put_i32`

```nex
pub fn put_i32(view: I32, index: i64, value: i64) -> result<bool> !{state}
```

Update one element without copying the slice.

[Source `@std/arena.nex:62`](../lib/arena.nex#L62)

### `std::arena::reset`

```nex
pub fn reset(pool: Pool) -> result<bool> !{state}
```

Invalidate all previously allocated views.

[Source `@std/arena.nex:17`](../lib/arena.nex#L17)

### `std::arena::sum_i32`

```nex
pub fn sum_i32(view: I32) -> result<i64> !{state}
```

Sum a live i32 slice in place.

[Source `@std/arena.nex:105`](../lib/arena.nex#L105)

## `std::async_io`

Common chunks for structured file and HTTP stream tasks.

Import from `std/async_io.nex`.

### `std::async_io::Chunk`

```nex
pub struct Chunk
```

A bounded chunk and the end-of-stream marker. The last chunk may contain data.

[Source `@std/async_io.nex:9`](../lib/async_io.nex#L9)

#### `std::async_io::Chunk::data`

```nex
data: bytes
```

[Source `@std/async_io.nex:10`](../lib/async_io.nex#L10)

#### `std::async_io::Chunk::done`

```nex
done: bool
```

[Source `@std/async_io.nex:11`](../lib/async_io.nex#L11)

### `std::async_io::Database`

```nex
pub enum Database
```

A supported native SQL driver.

[Source `@std/async_io.nex:74`](../lib/async_io.nex#L74)

#### `std::async_io::Database::SQLite`

```nex
SQLite()
```

[Source `@std/async_io.nex:75`](../lib/async_io.nex#L75)

#### `std::async_io::Database::PostgreSQL`

```nex
PostgreSQL()
```

[Source `@std/async_io.nex:76`](../lib/async_io.nex#L76)

### `std::async_io::HttpReader`

```nex
pub struct HttpReader
```

An HTTP body that can be read using the same Chunk contract as a file.

[Source `@std/async_io.nex:15`](../lib/async_io.nex#L15)

#### `std::async_io::HttpReader::provider`

```nex
provider: std::http_stream::Client
```

[Source `@std/async_io.nex:16`](../lib/async_io.nex#L16)

#### `std::async_io::HttpReader::response`

```nex
response: std::http_stream::Response
```

[Source `@std/async_io.nex:17`](../lib/async_io.nex#L17)

### `std::async_io::close_http`

```nex
pub server fn close_http(stream: HttpReader) -> bool !{task, ffi}
```

Release the HTTP stream, cancelling further reads and physical transfer.

[Source `@std/async_io.nex:42`](../lib/async_io.nex#L42)

### `std::async_io::open_http`

```nex
pub server fn open_http(provider: http::Client, request: http::Request) -> result<HttpReader> !{task, ffi}
```

Open an HTTP stream with a total byte limit and provider deadline in milliseconds.

[Source `@std/async_io.nex:21`](../lib/async_io.nex#L21)

### `std::async_io::query`

```nex
pub server fn query(database: Database, statement: str, params: list<sql::Value>, timeout_ms: i64) -> result<list<list<sql::Column>>> !{task, db}
```

Run a read-only query on the same bounded I/O pool as files with an explicit deadline.

[Source `@std/async_io.nex:80`](../lib/async_io.nex#L80)

### `std::async_io::read_file`

```nex
pub server fn read_file(stream: file, maximum: i64) -> result<Chunk> !{task, fs}
```

Read at most maximum bytes from a regular file through the task I/O pool.

[Source `@std/async_io.nex:27`](../lib/async_io.nex#L27)

### `std::async_io::read_http`

```nex
pub server fn read_http(stream: HttpReader, maximum: i64) -> result<Chunk> !{task, ffi}
```

Read at most maximum bytes from an HTTP body through its asynchronous provider.

[Source `@std/async_io.nex:36`](../lib/async_io.nex#L36)

### `std::async_io::row_at`

```nex
pub fn row_at<T>(rows: list<T>, index: i64) -> result<option::Option<T>>
```

Return the next row or the absence of a row from an already materialized SQL result.

[Source `@std/async_io.nex:63`](../lib/async_io.nex#L63)

### `std::async_io::write_file`

```nex
pub server fn write_file(stream: file, data: bytes) -> result<i64> !{task, fs}
```

Write the entire chunk to a file through the task I/O pool, retrying short writes.

[Source `@std/async_io.nex:47`](../lib/async_io.nex#L47)

## `std::bigint`

Exact signed integers with up to 4096 decimal digits.

Import from `std/bigint.nex`.

### `std::bigint::Division`

```nex
pub struct Division
```

A quotient truncated toward zero and a remainder with the dividend sign.

[Source `@std/bigint.nex:12`](../lib/bigint.nex#L12)

#### `std::bigint::Division::quotient`

```nex
quotient: std::bigint::Int
```

[Source `@std/bigint.nex:13`](../lib/bigint.nex#L13)

#### `std::bigint::Division::remainder`

```nex
remainder: std::bigint::Int
```

[Source `@std/bigint.nex:14`](../lib/bigint.nex#L14)

### `std::bigint::Int`

```nex
pub struct Int
```

A signed integer in canonical little-endian limbs.

[Source `@std/bigint.nex:7`](../lib/bigint.nex#L7)

#### `std::bigint::Int::negative`

```nex
negative: bool
```

[Source `@std/bigint.nex:8`](../lib/bigint.nex#L8)

#### `std::bigint::Int::limbs`

```nex
limbs: list<i64>
```

[Source `@std/bigint.nex:9`](../lib/bigint.nex#L9)

### `std::bigint::add`

```nex
pub fn add(left: Int, right: Int) -> result<Int>
```

Add two exact integers.

[Source `@std/bigint.nex:195`](../lib/bigint.nex#L195)

### `std::bigint::compare`

```nex
pub fn compare(left: Int, right: Int) -> result<i64>
```

Return negative, zero or positive according to numeric order.

[Source `@std/bigint.nex:140`](../lib/bigint.nex#L140)

### `std::bigint::divide`

```nex
pub fn divide(left: Int, right: Int) -> result<Division>
```

Return the quotient and remainder. A zero divisor is an error.

[Source `@std/bigint.nex:266`](../lib/bigint.nex#L266)

### `std::bigint::format`

```nex
pub fn format(value: Int) -> result<str>
```

Return the canonical signed decimal representation.

[Source `@std/bigint.nex:97`](../lib/bigint.nex#L97)

### `std::bigint::multiply`

```nex
pub fn multiply(left: Int, right: Int) -> result<Int>
```

Multiply two exact integers within the digit limit.

[Source `@std/bigint.nex:217`](../lib/bigint.nex#L217)

### `std::bigint::parse`

```nex
pub fn parse(value: str) -> result<Int>
```

Parse ASCII decimal digits with an optional leading sign.

[Source `@std/bigint.nex:63`](../lib/bigint.nex#L63)

### `std::bigint::subtract`

```nex
pub fn subtract(left: Int, right: Int) -> result<Int>
```

Subtract the right operand from the left.

[Source `@std/bigint.nex:209`](../lib/bigint.nex#L209)

### `std::bigint::zero`

```nex
pub fn zero() -> Int
```

Return the canonical zero.

[Source `@std/bigint.nex:18`](../lib/bigint.nex#L18)

## `std::binary`

Checked integer fields and bit operations. All bit patterns use signed i64 carriers.

Import from `std/binary.nex`.

### `std::binary::Field`

```nex
pub struct Field
```

[Source `@std/binary.nex:56`](../lib/binary.nex#L56)

#### `std::binary::Field::value`

```nex
value: i64
```

[Source `@std/binary.nex:57`](../lib/binary.nex#L57)

#### `std::binary::Field::next`

```nex
next: std::binary::Reader
```

[Source `@std/binary.nex:58`](../lib/binary.nex#L58)

### `std::binary::Reader`

```nex
pub struct Reader
```

Immutable read position over retained bytes.

[Source `@std/binary.nex:50`](../lib/binary.nex#L50)

#### `std::binary::Reader::data`

```nex
data: bytes
```

[Source `@std/binary.nex:51`](../lib/binary.nex#L51)

#### `std::binary::Reader::position`

```nex
position: i64
```

[Source `@std/binary.nex:52`](../lib/binary.nex#L52)

#### `std::binary::Reader::endian`

```nex
endian: i64
```

[Source `@std/binary.nex:53`](../lib/binary.nex#L53)

### `std::binary::byteswap`

```nex
pub fn byteswap(value: i64) -> result<i64>
```

Reverse byte order in a 64-bit pattern.

[Source `@std/binary.nex:30`](../lib/binary.nex#L30)

### `std::binary::count_bits`

```nex
pub fn count_bits(data: bytes) -> result<i64>
```

Count all set bits, including an incomplete final word.

[Source `@std/binary.nex:40`](../lib/binary.nex#L40)

### `std::binary::countl_zero`

```nex
pub fn countl_zero(value: i64) -> result<i64>
```

Count leading zeros in a 64-bit pattern.

[Source `@std/binary.nex:20`](../lib/binary.nex#L20)

### `std::binary::countr_zero`

```nex
pub fn countr_zero(value: i64) -> result<i64>
```

Count trailing zeros in a 64-bit pattern.

[Source `@std/binary.nex:25`](../lib/binary.nex#L25)

### `std::binary::needed`

```nex
pub fn needed(input: Reader, width: i64) -> result<i64>
```

Number of missing bytes for the next field.

[Source `@std/binary.nex:76`](../lib/binary.nex#L76)

### `std::binary::popcount`

```nex
pub fn popcount(value: i64) -> result<i64>
```

Count set bits in a 64-bit pattern.

[Source `@std/binary.nex:15`](../lib/binary.nex#L15)

### `std::binary::read`

```nex
pub fn read(input: Reader, width: i64) -> result<Field>
```

Return the value and the next position. A short input never advances the reader.

[Source `@std/binary.nex:70`](../lib/binary.nex#L70)

### `std::binary::read_word`

```nex
pub fn read_word(data: bytes, offset: i64, width: i64, endian: i64) -> result<i64>
```

Read 1, 2, 4 or 8 bytes. Use 0 for little endian or 1 for big endian. Eight bytes preserve signed bits.

[Source `@std/binary.nex:5`](../lib/binary.nex#L5)

### `std::binary::reader`

```nex
pub fn reader(data: bytes, endian: i64) -> result<Reader>
```

Begin a packet. Byte order is 0 for little endian and 1 for big endian.

[Source `@std/binary.nex:62`](../lib/binary.nex#L62)

### `std::binary::rotl`

```nex
pub fn rotl(value: i64, shift: i64) -> result<i64>
```

Rotate 64 bits left. Negative counts rotate right.

[Source `@std/binary.nex:35`](../lib/binary.nex#L35)

### `std::binary::swap_words`

```nex
pub fn swap_words(data: bytes, width: i64) -> result<bytes>
```

Reverse each complete field of 1, 2, 4 or 8 bytes.

[Source `@std/binary.nex:45`](../lib/binary.nex#L45)

### `std::binary::write_word`

```nex
pub fn write_word(value: i64, width: i64, endian: i64) -> result<bytes>
```

Encode a checked unsigned field or a signed 64-bit pattern.

[Source `@std/binary.nex:10`](../lib/binary.nex#L10)

## `std::buffer`

A bounded mutable byte buffer owned by one execution context.

Import from `std/buffer.nex`.

### `std::buffer::Buffer`

```nex
pub struct Buffer
```

The storage owner. Copies refer to the same buffer and are invalidated together.

[Source `@std/buffer.nex:5`](../lib/buffer.nex#L5)

#### `std::buffer::Buffer::owner`

```nex
owner: cell<i64>
```

[Source `@std/buffer.nex:6`](../lib/buffer.nex#L6)

### `std::buffer::allocate`

```nex
pub fn allocate(length: i64) -> result<Buffer> !{state}
```

Allocate length zero-initialized bytes. The maximum is 16 MiB.

[Source `@std/buffer.nex:10`](../lib/buffer.nex#L10)

### `std::buffer::at`

```nex
pub fn at(buffer: Buffer, index: i64) -> result<i64> !{state}
```

Read one byte by zero-based index.

[Source `@std/buffer.nex:17`](../lib/buffer.nex#L17)

### `std::buffer::close`

```nex
pub fn close(buffer: Buffer) -> result<bool> !{state}
```

Discard the storage and invalidate every handle.

[Source `@std/buffer.nex:32`](../lib/buffer.nex#L32)

### `std::buffer::freeze`

```nex
pub fn freeze(buffer: Buffer) -> result<bytes> !{state}
```

Publish immutable bytes and invalidate every handle to the mutable storage.

[Source `@std/buffer.nex:27`](../lib/buffer.nex#L27)

### `std::buffer::put`

```nex
pub fn put(buffer: Buffer, index: i64, value: i64) -> result<bool> !{state}
```

Replace one byte in place. Values must be in 0..255.

[Source `@std/buffer.nex:22`](../lib/buffer.nex#L22)

## `std::cli`

Arguments, flags, and standard streams for native command-line applications.

Import from `std/cli.nex`.

### `std::cli::Argument`

```nex
pub struct Argument
```

[Source `@std/cli.nex:14`](../lib/cli.nex#L14)

#### `std::cli::Argument::name`

```nex
name: str
```

[Source `@std/cli.nex:15`](../lib/cli.nex#L15)

#### `std::cli::Argument::value`

```nex
value: str
```

[Source `@std/cli.nex:16`](../lib/cli.nex#L16)

### `std::cli::Flag`

```nex
pub struct Flag
```

[Source `@std/cli.nex:10`](../lib/cli.nex#L10)

#### `std::cli::Flag::name`

```nex
name: str
```

[Source `@std/cli.nex:11`](../lib/cli.nex#L11)

#### `std::cli::Flag::mode`

```nex
mode: std::cli::Mode
```

[Source `@std/cli.nex:12`](../lib/cli.nex#L12)

### `std::cli::Mode`

```nex
pub enum Mode
```

[Source `@std/cli.nex:6`](../lib/cli.nex#L6)

#### `std::cli::Mode::Switch`

```nex
Switch()
```

[Source `@std/cli.nex:7`](../lib/cli.nex#L7)

#### `std::cli::Mode::Value`

```nex
Value()
```

[Source `@std/cli.nex:8`](../lib/cli.nex#L8)

### `std::cli::Parsed`

```nex
pub struct Parsed
```

[Source `@std/cli.nex:18`](../lib/cli.nex#L18)

#### `std::cli::Parsed::options`

```nex
options: list<std::cli::Argument>
```

[Source `@std/cli.nex:19`](../lib/cli.nex#L19)

#### `std::cli::Parsed::positional`

```nex
positional: list<str>
```

[Source `@std/cli.nex:20`](../lib/cli.nex#L20)

### `std::cli::args`

```nex
pub server fn args() -> result<list<str>> !{io}
```

Read the arguments after the program name as strict UTF-8.

[Source `@std/cli.nex:24`](../lib/cli.nex#L24)

### `std::cli::parse`

```nex
pub fn parse(values: list<str>, flags: list<Flag>) -> result<Parsed>
```

Parse declared long flags and preserve their order. -- ends flag parsing.

[Source `@std/cli.nex:55`](../lib/cli.nex#L55)

### `std::cli::read_stdin`

```nex
pub server fn read_stdin(maximum: i64) -> result<bytes> !{io}
```

Read up to maximum bytes from stdin. An empty buffer denotes end of input.

[Source `@std/cli.nex:29`](../lib/cli.nex#L29)

### `std::cli::write_stderr`

```nex
pub server fn write_stderr(value: bytes) -> result<i64> !{io}
```

Write all bytes to stderr, without inserting a line separator.

[Source `@std/cli.nex:39`](../lib/cli.nex#L39)

### `std::cli::write_stdout`

```nex
pub server fn write_stdout(value: bytes) -> result<i64> !{io}
```

Write all bytes to stdout, without inserting a line separator.

[Source `@std/cli.nex:34`](../lib/cli.nex#L34)

## `std::commands`

A bounded, principal-scoped command handler for native HTTP servers.
Use in the authenticated request transaction. Only the server provisions writable objects.

Import from `std/commands.nex`.

### `std::commands::Change`

```nex
pub struct Change
```

[Source `@std/commands.nex:15`](../lib/commands.nex#L15)

#### `std::commands::Change::operation`

```nex
operation: str
```

[Source `@std/commands.nex:16`](../lib/commands.nex#L16)

#### `std::commands::Change::actor`

```nex
actor: str
```

[Source `@std/commands.nex:17`](../lib/commands.nex#L17)

#### `std::commands::Change::target`

```nex
target: str
```

[Source `@std/commands.nex:18`](../lib/commands.nex#L18)

#### `std::commands::Change::expected`

```nex
expected: i64
```

[Source `@std/commands.nex:19`](../lib/commands.nex#L19)

#### `std::commands::Change::value`

```nex
value: str
```

[Source `@std/commands.nex:20`](../lib/commands.nex#L20)

### `std::commands::Listing`

```nex
pub struct Listing
```

[Source `@std/commands.nex:30`](../lib/commands.nex#L30)

#### `std::commands::Listing::records`

```nex
records: list<std::commands::Record>
```

[Source `@std/commands.nex:31`](../lib/commands.nex#L31)

#### `std::commands::Listing::total`

```nex
total: i64
```

[Source `@std/commands.nex:32`](../lib/commands.nex#L32)

### `std::commands::Receipt`

```nex
pub struct Receipt
```

[Source `@std/commands.nex:22`](../lib/commands.nex#L22)

#### `std::commands::Receipt::operation`

```nex
operation: str
```

[Source `@std/commands.nex:23`](../lib/commands.nex#L23)

#### `std::commands::Receipt::target`

```nex
target: str
```

[Source `@std/commands.nex:24`](../lib/commands.nex#L24)

#### `std::commands::Receipt::version`

```nex
version: i64
```

[Source `@std/commands.nex:25`](../lib/commands.nex#L25)

### `std::commands::Record`

```nex
pub struct Record
```

[Source `@std/commands.nex:9`](../lib/commands.nex#L9)

#### `std::commands::Record::id`

```nex
id: str
```

[Source `@std/commands.nex:10`](../lib/commands.nex#L10)

#### `std::commands::Record::version`

```nex
version: i64
```

[Source `@std/commands.nex:11`](../lib/commands.nex#L11)

#### `std::commands::Record::value`

```nex
value: str
```

[Source `@std/commands.nex:12`](../lib/commands.nex#L12)

#### `std::commands::Record::writable`

```nex
writable: bool
```

[Source `@std/commands.nex:13`](../lib/commands.nex#L13)

### `std::commands::Session`

```nex
pub struct Session
```

[Source `@std/commands.nex:27`](../lib/commands.nex#L27)

#### `std::commands::Session::actor`

```nex
actor: str
```

[Source `@std/commands.nex:28`](../lib/commands.nex#L28)

### `std::commands::parse_change`

```nex
pub fn parse_change(request: http::Request) -> result<Change>
```

Strict wire shape. The asserted actor only guards against stale offline sessions.

[Source `@std/commands.nex:88`](../lib/commands.nex#L88)

### `std::commands::provision`

```nex
pub server fn provision(id: str, value: str, writable: bool) -> result<bool> !{db}
```

Initial provisioning in a trusted, offline maintenance command. No HTTP create route.

[Source `@std/commands.nex:72`](../lib/commands.nex#L72)

### `std::commands::serve`

```nex
pub server fn serve(request: http::Request, allow: fn(Record, str) -> bool) -> http::Response !{db}
```

Mount directly as the native HTTP handler. The host supplies identity and commits only 2xx.

[Source `@std/commands.nex:164`](../lib/commands.nex#L164)

## `std::compute`

Import from `std/compute.nex`.

### `std::compute::Capability`

```nex
pub struct Capability
```

[Source `@std/compute.nex:36`](../lib/compute.nex#L36)

#### `std::compute::Capability::operation`

```nex
operation: std::compute::OperationKind
```

[Source `@std/compute.nex:37`](../lib/compute.nex#L37)

#### `std::compute::Capability::input`

```nex
input: std::compute::DType
```

[Source `@std/compute.nex:38`](../lib/compute.nex#L38)

#### `std::compute::Capability::output`

```nex
output: std::compute::DType
```

[Source `@std/compute.nex:39`](../lib/compute.nex#L39)

### `std::compute::Context`

```nex
pub struct Context
```

[Source `@std/compute.nex:66`](../lib/compute.nex#L66)

#### `std::compute::Context::devices`

```nex
devices: list<std::compute::Device>
```

[Source `@std/compute.nex:67`](../lib/compute.nex#L67)

#### `std::compute::Context::invoke`

```nex
invoke: server fn(std::compute::Request,std::compute::Device)->result<std::compute::Response>!{ffi}
```

[Source `@std/compute.nex:68`](../lib/compute.nex#L68)

### `std::compute::DType`

```nex
pub enum DType
```

[Source `@std/compute.nex:3`](../lib/compute.nex#L3)

#### `std::compute::DType::U8`

```nex
U8()
```

[Source `@std/compute.nex:4`](../lib/compute.nex#L4)

#### `std::compute::DType::I8`

```nex
I8()
```

[Source `@std/compute.nex:5`](../lib/compute.nex#L5)

#### `std::compute::DType::I32`

```nex
I32()
```

[Source `@std/compute.nex:6`](../lib/compute.nex#L6)

### `std::compute::Device`

```nex
pub struct Device
```

[Source `@std/compute.nex:41`](../lib/compute.nex#L41)

#### `std::compute::Device::kind`

```nex
kind: std::compute::Kind
```

[Source `@std/compute.nex:42`](../lib/compute.nex#L42)

#### `std::compute::Device::id`

```nex
id: str
```

[Source `@std/compute.nex:43`](../lib/compute.nex#L43)

#### `std::compute::Device::provider`

```nex
provider: str
```

[Source `@std/compute.nex:44`](../lib/compute.nex#L44)

#### `std::compute::Device::version`

```nex
version: str
```

[Source `@std/compute.nex:45`](../lib/compute.nex#L45)

#### `std::compute::Device::provenance`

```nex
provenance: str
```

[Source `@std/compute.nex:46`](../lib/compute.nex#L46)

#### `std::compute::Device::capabilities`

```nex
capabilities: list<std::compute::Capability>
```

[Source `@std/compute.nex:47`](../lib/compute.nex#L47)

### `std::compute::Fallback`

```nex
pub enum Fallback
```

[Source `@std/compute.nex:23`](../lib/compute.nex#L23)

#### `std::compute::Fallback::Deny`

```nex
Deny()
```

[Source `@std/compute.nex:24`](../lib/compute.nex#L24)

#### `std::compute::Fallback::CPU`

```nex
CPU()
```

[Source `@std/compute.nex:25`](../lib/compute.nex#L25)

### `std::compute::Kind`

```nex
pub enum Kind
```

[Source `@std/compute.nex:8`](../lib/compute.nex#L8)

#### `std::compute::Kind::CPU`

```nex
CPU()
```

[Source `@std/compute.nex:9`](../lib/compute.nex#L9)

#### `std::compute::Kind::GPU`

```nex
GPU()
```

[Source `@std/compute.nex:10`](../lib/compute.nex#L10)

#### `std::compute::Kind::NPU`

```nex
NPU()
```

[Source `@std/compute.nex:11`](../lib/compute.nex#L11)

### `std::compute::Operation`

```nex
pub enum Operation
```

[Source `@std/compute.nex:18`](../lib/compute.nex#L18)

#### `std::compute::Operation::Add`

```nex
Add()
```

[Source `@std/compute.nex:19`](../lib/compute.nex#L19)

#### `std::compute::Operation::Affine`

```nex
Affine(scale: i64)
```

[Source `@std/compute.nex:20`](../lib/compute.nex#L20)

#### `std::compute::Operation::Matmul`

```nex
Matmul()
```

[Source `@std/compute.nex:21`](../lib/compute.nex#L21)

### `std::compute::OperationKind`

```nex
pub enum OperationKind
```

[Source `@std/compute.nex:13`](../lib/compute.nex#L13)

#### `std::compute::OperationKind::Add`

```nex
Add()
```

[Source `@std/compute.nex:14`](../lib/compute.nex#L14)

#### `std::compute::OperationKind::Affine`

```nex
Affine()
```

[Source `@std/compute.nex:15`](../lib/compute.nex#L15)

#### `std::compute::OperationKind::Matmul`

```nex
Matmul()
```

[Source `@std/compute.nex:16`](../lib/compute.nex#L16)

### `std::compute::Request`

```nex
pub struct Request
```

[Source `@std/compute.nex:49`](../lib/compute.nex#L49)

#### `std::compute::Request::version`

```nex
version: i64
```

[Source `@std/compute.nex:50`](../lib/compute.nex#L50)

#### `std::compute::Request::id`

```nex
id: str
```

[Source `@std/compute.nex:51`](../lib/compute.nex#L51)

#### `std::compute::Request::operation`

```nex
operation: std::compute::Operation
```

[Source `@std/compute.nex:52`](../lib/compute.nex#L52)

#### `std::compute::Request::inputs`

```nex
inputs: list<std::compute::Tensor>
```

[Source `@std/compute.nex:53`](../lib/compute.nex#L53)

#### `std::compute::Request::device`

```nex
device: std::compute::Selection
```

[Source `@std/compute.nex:54`](../lib/compute.nex#L54)

#### `std::compute::Request::fallback`

```nex
fallback: std::compute::Fallback
```

[Source `@std/compute.nex:55`](../lib/compute.nex#L55)

### `std::compute::Response`

```nex
pub struct Response
```

[Source `@std/compute.nex:57`](../lib/compute.nex#L57)

#### `std::compute::Response::version`

```nex
version: i64
```

[Source `@std/compute.nex:58`](../lib/compute.nex#L58)

#### `std::compute::Response::id`

```nex
id: str
```

[Source `@std/compute.nex:59`](../lib/compute.nex#L59)

#### `std::compute::Response::output`

```nex
output: std::compute::Tensor
```

[Source `@std/compute.nex:60`](../lib/compute.nex#L60)

#### `std::compute::Response::device`

```nex
device: std::compute::Device
```

[Source `@std/compute.nex:61`](../lib/compute.nex#L61)

#### `std::compute::Response::fallback_used`

```nex
fallback_used: bool
```

[Source `@std/compute.nex:62`](../lib/compute.nex#L62)

#### `std::compute::Response::fallback_reason`

```nex
fallback_reason: str
```

[Source `@std/compute.nex:63`](../lib/compute.nex#L63)

### `std::compute::Selection`

```nex
pub struct Selection
```

[Source `@std/compute.nex:32`](../lib/compute.nex#L32)

#### `std::compute::Selection::kind`

```nex
kind: std::compute::Kind
```

[Source `@std/compute.nex:33`](../lib/compute.nex#L33)

#### `std::compute::Selection::id`

```nex
id: str
```

[Source `@std/compute.nex:34`](../lib/compute.nex#L34)

### `std::compute::Tensor`

```nex
pub struct Tensor
```

[Source `@std/compute.nex:27`](../lib/compute.nex#L27)

#### `std::compute::Tensor::dtype`

```nex
dtype: std::compute::DType
```

[Source `@std/compute.nex:28`](../lib/compute.nex#L28)

#### `std::compute::Tensor::shape`

```nex
shape: list<i64>
```

[Source `@std/compute.nex:29`](../lib/compute.nex#L29)

#### `std::compute::Tensor::data`

```nex
data: bytes
```

[Source `@std/compute.nex:30`](../lib/compute.nex#L30)

### `std::compute::context`

```nex
pub server fn context(devices: list<Device>, invoke: server fn(Request, Device) -> result<Response> !{ffi}) -> result<Context>
```

[Source `@std/compute.nex:344`](../lib/compute.nex#L344)

### `std::compute::cpu_device`

```nex
pub fn cpu_device() -> Device
```

[Source `@std/compute.nex:240`](../lib/compute.nex#L240)

### `std::compute::elements`

```nex
pub fn elements(shape: list<i64>) -> result<i64>
```

[Source `@std/compute.nex:78`](../lib/compute.nex#L78)

### `std::compute::execute`

```nex
pub server fn execute(ctx: Context, request: Request) -> result<Response> !{ffi}
```

[Source `@std/compute.nex:397`](../lib/compute.nex#L397)

### `std::compute::execute_cpu`

```nex
pub fn execute_cpu(request: Request) -> result<Response>
```

[Source `@std/compute.nex:309`](../lib/compute.nex#L309)

### `std::compute::from_i32`

```nex
pub fn from_i32(shape: list<i64>, values: list<i64>) -> result<Tensor>
```

[Source `@std/compute.nex:132`](../lib/compute.nex#L132)

### `std::compute::from_i8`

```nex
pub fn from_i8(shape: list<i64>, values: list<i64>) -> result<Tensor>
```

[Source `@std/compute.nex:115`](../lib/compute.nex#L115)

### `std::compute::on`

```nex
pub fn on(value: Request, device: Selection, fallback: Fallback) -> Request
```

[Source `@std/compute.nex:179`](../lib/compute.nex#L179)

### `std::compute::operation_kind`

```nex
pub fn operation_kind(operation: Operation) -> OperationKind
```

[Source `@std/compute.nex:71`](../lib/compute.nex#L71)

### `std::compute::request`

```nex
pub fn request(id: str, operation: Operation, inputs: list<Tensor>, device: Selection, fallback: Fallback) -> Request
```

[Source `@std/compute.nex:176`](../lib/compute.nex#L176)

### `std::compute::tensor`

```nex
pub fn tensor(dtype: DType, shape: list<i64>, data: bytes) -> result<Tensor>
```

[Source `@std/compute.nex:112`](../lib/compute.nex#L112)

### `std::compute::to_i32`

```nex
pub fn to_i32(tensor: Tensor) -> result<list<i64>>
```

[Source `@std/compute.nex:157`](../lib/compute.nex#L157)

### `std::compute::validate_device`

```nex
pub fn validate_device(value: Device) -> result<Device>
```

[Source `@std/compute.nex:317`](../lib/compute.nex#L317)

### `std::compute::validate_request`

```nex
pub fn validate_request(value: Request) -> result<Request>
```

[Source `@std/compute.nex:184`](../lib/compute.nex#L184)

### `std::compute::validate_response`

```nex
pub fn validate_response(request: Request, device: Device, value: Response) -> result<Response>
```

[Source `@std/compute.nex:385`](../lib/compute.nex#L385)

### `std::compute::validate_tensor`

```nex
pub fn validate_tensor(value: Tensor) -> result<Tensor>
```

[Source `@std/compute.nex:101`](../lib/compute.nex#L101)

### `std::compute::width`

```nex
pub fn width(dtype: DType) -> i64
```

[Source `@std/compute.nex:94`](../lib/compute.nex#L94)

## `std::csv`

Import from `std/csv.nex`.

### `std::csv::Cursor`

```nex
pub struct Cursor
```

[Source `@std/csv.nex:6`](../lib/csv.nex#L6)

#### `std::csv::Cursor::block`

```nex
block: bytes
```

[Source `@std/csv.nex:7`](../lib/csv.nex#L7)

#### `std::csv::Cursor::offset`

```nex
offset: i64
```

[Source `@std/csv.nex:8`](../lib/csv.nex#L8)

#### `std::csv::Cursor::skip_lf`

```nex
skip_lf: bool
```

[Source `@std/csv.nex:9`](../lib/csv.nex#L9)

#### `std::csv::Cursor::eof`

```nex
eof: bool
```

[Source `@std/csv.nex:10`](../lib/csv.nex#L10)

### `std::csv::Reader`

```nex
pub struct Reader
```

[Source `@std/csv.nex:12`](../lib/csv.nex#L12)

#### `std::csv::Reader::input`

```nex
input: file
```

[Source `@std/csv.nex:13`](../lib/csv.nex#L13)

#### `std::csv::Reader::cursor`

```nex
cursor: cell<std::csv::Cursor>
```

[Source `@std/csv.nex:14`](../lib/csv.nex#L14)

### `std::csv::close`

```nex
pub server fn close(reader: Reader) -> bool !{fs}
```

[Source `@std/csv.nex:22`](../lib/csv.nex#L22)

### `std::csv::next_row`

```nex
pub server fn next_row(reader: Reader) -> result<list<str>> !{fs, state}
```

[Source `@std/csv.nex:124`](../lib/csv.nex#L124)

### `std::csv::open`

```nex
pub server fn open(path: str) -> result<Reader> !{fs, state}
```

[Source `@std/csv.nex:17`](../lib/csv.nex#L17)

### `std::csv::write_row`

```nex
pub server fn write_row(file_out: file, fields: list<str>) -> result<i64> !{fs}
```

[Source `@std/csv.nex:147`](../lib/csv.nex#L147)

## `std::decimal`

Import from `std/decimal.nex`.

### `std::decimal::parse_i64`

```nex
pub fn parse_i64(value: str) -> result<i64>
```

[Source `@std/decimal.nex:4`](../lib/decimal.nex#L4)

## `std::dense`

Fixed-width, little-endian numeric buffers and bulk operations.

Import from `std/dense.nex`.

### `std::dense::Array2`

```nex
pub struct Array2<T>
```

A fixed pair of values stored in record fields.

[Source `@std/dense.nex:191`](../lib/dense.nex#L191)

#### `std::dense::Array2::a`

```nex
a: $std::dense::Array2::T
```

[Source `@std/dense.nex:192`](../lib/dense.nex#L192)

#### `std::dense::Array2::b`

```nex
b: $std::dense::Array2::T
```

[Source `@std/dense.nex:193`](../lib/dense.nex#L193)

### `std::dense::Array3`

```nex
pub struct Array3<T>
```

A fixed triple of values stored in record fields.

[Source `@std/dense.nex:197`](../lib/dense.nex#L197)

#### `std::dense::Array3::a`

```nex
a: $std::dense::Array3::T
```

[Source `@std/dense.nex:198`](../lib/dense.nex#L198)

#### `std::dense::Array3::b`

```nex
b: $std::dense::Array3::T
```

[Source `@std/dense.nex:199`](../lib/dense.nex#L199)

#### `std::dense::Array3::c`

```nex
c: $std::dense::Array3::T
```

[Source `@std/dense.nex:200`](../lib/dense.nex#L200)

### `std::dense::Array4`

```nex
pub struct Array4<T>
```

A fixed four-element array suitable for nesting inside a record.

[Source `@std/dense.nex:204`](../lib/dense.nex#L204)

#### `std::dense::Array4::a`

```nex
a: $std::dense::Array4::T
```

[Source `@std/dense.nex:205`](../lib/dense.nex#L205)

#### `std::dense::Array4::b`

```nex
b: $std::dense::Array4::T
```

[Source `@std/dense.nex:206`](../lib/dense.nex#L206)

#### `std::dense::Array4::c`

```nex
c: $std::dense::Array4::T
```

[Source `@std/dense.nex:207`](../lib/dense.nex#L207)

#### `std::dense::Array4::d`

```nex
d: $std::dense::Array4::T
```

[Source `@std/dense.nex:208`](../lib/dense.nex#L208)

### `std::dense::F32`

```nex
pub struct F32
```

Immutable F32 array. Use view_f32 to require an exact element count.

[Source `@std/dense.nex:5`](../lib/dense.nex#L5)

#### `std::dense::F32::data`

```nex
data: bytes
```

[Source `@std/dense.nex:6`](../lib/dense.nex#L6)

### `std::dense::I32`

```nex
pub struct I32
```

Immutable I32 array. Use view_i32 to require an exact element count.

[Source `@std/dense.nex:10`](../lib/dense.nex#L10)

#### `std::dense::I32::data`

```nex
data: bytes
```

[Source `@std/dense.nex:11`](../lib/dense.nex#L11)

### `std::dense::I8`

```nex
pub struct I8
```

Immutable I8 array. Use view_i8 to require an exact element count.

[Source `@std/dense.nex:15`](../lib/dense.nex#L15)

#### `std::dense::I8::data`

```nex
data: bytes
```

[Source `@std/dense.nex:16`](../lib/dense.nex#L16)

### `std::dense::Span`

```nex
pub struct Span<T>
```

Borrow a range of an immutable list while retaining its owner.

[Source `@std/dense.nex:212`](../lib/dense.nex#L212)

#### `std::dense::Span::source`

```nex
source: list<$std::dense::Span::T>
```

[Source `@std/dense.nex:213`](../lib/dense.nex#L213)

#### `std::dense::Span::start`

```nex
start: i64
```

[Source `@std/dense.nex:214`](../lib/dense.nex#L214)

#### `std::dense::Span::count`

```nex
count: i64
```

[Source `@std/dense.nex:215`](../lib/dense.nex#L215)

### `std::dense::TextView`

```nex
pub struct TextView
```

A UTF-8 view. Offsets in this API count bytes, never Unicode characters.

[Source `@std/dense.nex:250`](../lib/dense.nex#L250)

#### `std::dense::TextView::data`

```nex
data: bytes
```

[Source `@std/dense.nex:251`](../lib/dense.nex#L251)

### `std::dense::U8`

```nex
pub struct U8
```

Immutable U8 array. Use view_u8 to require an exact element count.

[Source `@std/dense.nex:20`](../lib/dense.nex#L20)

#### `std::dense::U8::data`

```nex
data: bytes
```

[Source `@std/dense.nex:21`](../lib/dense.nex#L21)

### `std::dense::affine_f32`

```nex
pub fn affine_f32(input: F32, scale: f64, bias: f64) -> result<F32>
```

Round scale, bias, each product and sum separately to finite binary32.

[Source `@std/dense.nex:135`](../lib/dense.nex#L135)

### `std::dense::affine_sum_f32`

```nex
pub fn affine_sum_f32(input: F32, scale: f64, bias: f64) -> result<f64>
```

Accumulate checked F32 transforms directly into an ordered binary64 sum.

[Source `@std/dense.nex:245`](../lib/dense.nex#L245)

### `std::dense::dot_f32`

```nex
pub fn dot_f32(left: F32, right: F32) -> result<f64>
```

Multiply binary32 inputs and accumulate in input order in binary64.

**Example**

~~~nex
let a = unwrap(pack_f32([1.0, 2.0, 3.0]));
assert(unwrap(dot_f32(a, a)) == 14.0);
~~~

[Source `@std/dense.nex:130`](../lib/dense.nex#L130)

### `std::dense::f32_at`

```nex
pub fn f32_at(values: F32, index: i64) -> result<f64>
```

Read one F32 element at a checked zero-based index.

[Source `@std/dense.nex:51`](../lib/dense.nex#L51)

### `std::dense::histogram_i64`

```nex
pub fn histogram_i64(values: list<i64>) -> result<list<i64>>
```

Flat key, count pairs in order of first occurrence.

[Source `@std/dense.nex:186`](../lib/dense.nex#L186)

### `std::dense::i32_at`

```nex
pub fn i32_at(values: I32, index: i64) -> result<i64>
```

Read one I32 element at a checked zero-based index.

[Source `@std/dense.nex:74`](../lib/dense.nex#L74)

### `std::dense::i8_at`

```nex
pub fn i8_at(values: I8, index: i64) -> result<i64>
```

Read one I8 element at a checked zero-based index.

[Source `@std/dense.nex:97`](../lib/dense.nex#L97)

### `std::dense::matmul_f32`

```nex
pub fn matmul_f32(a: F32, b: F32, m: i64, k: i64, n: i64) -> result<F32>
```

Row-major M by K times K by N. Sum in binary64 and round once per result.

[Source `@std/dense.nex:140`](../lib/dense.nex#L140)

### `std::dense::matmul_i8`

```nex
pub fn matmul_i8(a: I8, b: I8, m: i64, k: i64, n: i64) -> result<I32>
```

Row-major signed bytes. Return exact checked signed 32-bit results.

[Source `@std/dense.nex:145`](../lib/dense.nex#L145)

### `std::dense::nms_f32`

```nex
pub fn nms_f32(rows: F32, threshold: f64) -> result<list<i64>>
```

Select original row indices from [left, top, right, bottom, score] rows.
Equal scores keep input order. Suppress when IoU is at least threshold.

[Source `@std/dense.nex:156`](../lib/dense.nex#L156)

### `std::dense::nth_f64`

```nex
pub fn nth_f64(keys: list<f64>, rank: i64) -> result<i64>
```

Return the index of the zero-based nth key in stable ascending order.

[Source `@std/dense.nex:308`](../lib/dense.nex#L308)

### `std::dense::nth_i64`

```nex
pub fn nth_i64(keys: list<i64>, rank: i64) -> result<i64>
```

Return the index of the zero-based nth key in stable ascending order.

[Source `@std/dense.nex:293`](../lib/dense.nex#L293)

### `std::dense::nth_str`

```nex
pub fn nth_str(keys: list<str>, rank: i64) -> result<i64>
```

Return the index of the zero-based nth key in stable ascending order.

[Source `@std/dense.nex:323`](../lib/dense.nex#L323)

### `std::dense::order_f64`

```nex
pub fn order_f64(keys: list<f64>) -> result<list<i64>>
```

Return indices in ascending order, preserving ties by input index.

[Source `@std/dense.nex:298`](../lib/dense.nex#L298)

### `std::dense::order_i64`

```nex
pub fn order_i64(keys: list<i64>) -> result<list<i64>>
```

Return indices in ascending order, preserving ties by input index.

[Source `@std/dense.nex:283`](../lib/dense.nex#L283)

### `std::dense::order_str`

```nex
pub fn order_str(keys: list<str>) -> result<list<i64>>
```

Return indices in ascending order, preserving ties by input index.

[Source `@std/dense.nex:313`](../lib/dense.nex#L313)

### `std::dense::pack_f32`

```nex
pub fn pack_f32(values: list<f64>) -> result<F32>
```

Convert checked values into packed F32 storage.

[Source `@std/dense.nex:41`](../lib/dense.nex#L41)

### `std::dense::pack_i32`

```nex
pub fn pack_i32(values: list<i64>) -> result<I32>
```

Convert checked values into packed I32 storage.

[Source `@std/dense.nex:64`](../lib/dense.nex#L64)

### `std::dense::pack_i8`

```nex
pub fn pack_i8(values: list<i64>) -> result<I8>
```

Convert checked values into packed I8 storage.

[Source `@std/dense.nex:87`](../lib/dense.nex#L87)

### `std::dense::pack_u8`

```nex
pub fn pack_u8(values: list<i64>) -> result<U8>
```

Convert checked values into packed U8 storage.

[Source `@std/dense.nex:110`](../lib/dense.nex#L110)

### `std::dense::partial_order_f64`

```nex
pub fn partial_order_f64(keys: list<f64>, k: i64) -> result<list<i64>>
```

Return the first k indices in ascending order without sorting all keys.

[Source `@std/dense.nex:303`](../lib/dense.nex#L303)

### `std::dense::partial_order_i64`

```nex
pub fn partial_order_i64(keys: list<i64>, k: i64) -> result<list<i64>>
```

Return the first k indices in ascending order without sorting all keys.

[Source `@std/dense.nex:288`](../lib/dense.nex#L288)

### `std::dense::partial_order_str`

```nex
pub fn partial_order_str(keys: list<str>, k: i64) -> result<list<i64>>
```

Return the first k indices in ascending order without sorting all keys.

[Source `@std/dense.nex:318`](../lib/dense.nex#L318)

### `std::dense::prefix_i64`

```nex
pub fn prefix_i64(values: list<i64>) -> result<list<i64>>
```

Return all inclusive prefix sums with signed overflow checks.

[Source `@std/dense.nex:181`](../lib/dense.nex#L181)

### `std::dense::slice_f32`

```nex
pub fn slice_f32(values: F32, start: i64, count: i64) -> result<F32>
```

Borrow a contiguous range of elements from immutable storage.

[Source `@std/dense.nex:46`](../lib/dense.nex#L46)

### `std::dense::slice_i32`

```nex
pub fn slice_i32(values: I32, start: i64, count: i64) -> result<I32>
```

Borrow a contiguous range of elements from immutable storage.

[Source `@std/dense.nex:69`](../lib/dense.nex#L69)

### `std::dense::slice_i8`

```nex
pub fn slice_i8(values: I8, start: i64, count: i64) -> result<I8>
```

Borrow a contiguous range of elements from immutable storage.

[Source `@std/dense.nex:92`](../lib/dense.nex#L92)

### `std::dense::slice_u8`

```nex
pub fn slice_u8(values: U8, start: i64, count: i64) -> result<U8>
```

Borrow a contiguous range of elements from immutable storage.

[Source `@std/dense.nex:115`](../lib/dense.nex#L115)

### `std::dense::sorted_i64`

```nex
pub fn sorted_i64(values: list<i64>) -> result<list<i64>>
```

Sort integer values in ascending order without modifying the input.

[Source `@std/dense.nex:161`](../lib/dense.nex#L161)

### `std::dense::span`

```nex
pub fn span<T>(source: list<T>, start: i64, count: i64) -> result<Span<T>>
```

Construct a checked read-only list view in constant space.

[Source `@std/dense.nex:219`](../lib/dense.nex#L219)

### `std::dense::span_at`

```nex
pub fn span_at<T>(view: Span<T>, index: i64) -> result<T>
```

Read an element relative to the view.

[Source `@std/dense.nex:227`](../lib/dense.nex#L227)

### `std::dense::sum_i64`

```nex
pub fn sum_i64(values: list<i64>) -> result<i64>
```

Add in input order and report the first signed overflow.

[Source `@std/dense.nex:176`](../lib/dense.nex#L176)

### `std::dense::text_find`

```nex
pub fn text_find(view: TextView, needle: str, start: i64) -> result<i64>
```

Find a literal UTF-8 string starting at a byte offset. Missing text gives -1.

[Source `@std/dense.nex:273`](../lib/dense.nex#L273)

### `std::dense::text_slice`

```nex
pub fn text_slice(view: TextView, start: i64, count: i64) -> result<TextView>
```

Return a subview on scalar boundaries, including the empty end span.

[Source `@std/dense.nex:260`](../lib/dense.nex#L260)

### `std::dense::text_value`

```nex
pub fn text_value(view: TextView) -> result<str>
```

Validate and materialize the selected range as a string.

[Source `@std/dense.nex:278`](../lib/dense.nex#L278)

### `std::dense::text_view`

```nex
pub fn text_view(value: str) -> TextView
```

Retain the immutable UTF-8 storage of a string.

[Source `@std/dense.nex:255`](../lib/dense.nex#L255)

### `std::dense::top_k_f32`

```nex
pub fn top_k_f32(scores: F32, k: i64) -> result<list<i64>>
```

Return the k greatest indices by score, breaking ties by original position.

[Source `@std/dense.nex:150`](../lib/dense.nex#L150)

### `std::dense::transform_reduce`

```nex
pub fn transform_reduce<T, U, R>(items: list<T>, initial: R, transform: fn(T) -> U, combine: fn(R, U) -> R) -> R
```

Apply a transform and fold each result immediately in input order.

[Source `@std/dense.nex:235`](../lib/dense.nex#L235)

### `std::dense::u8_at`

```nex
pub fn u8_at(values: U8, index: i64) -> result<i64>
```

Read one U8 element at a checked zero-based index.

[Source `@std/dense.nex:120`](../lib/dense.nex#L120)

### `std::dense::unique_i64`

```nex
pub fn unique_i64(values: list<i64>) -> result<list<i64>>
```

Keep the first occurrence of each key in input order.

[Source `@std/dense.nex:166`](../lib/dense.nex#L166)

### `std::dense::view_f32`

```nex
pub fn view_f32(data: bytes, count: i64) -> result<F32>
```

Require exactly count F32 elements. Floating values are checked when read.

[Source `@std/dense.nex:33`](../lib/dense.nex#L33)

### `std::dense::view_i32`

```nex
pub fn view_i32(data: bytes, count: i64) -> result<I32>
```

Require exactly count I32 elements. Floating values are checked when read.

[Source `@std/dense.nex:56`](../lib/dense.nex#L56)

### `std::dense::view_i8`

```nex
pub fn view_i8(data: bytes, count: i64) -> result<I8>
```

Require exactly count I8 elements. Floating values are checked when read.

[Source `@std/dense.nex:79`](../lib/dense.nex#L79)

### `std::dense::view_u8`

```nex
pub fn view_u8(data: bytes, count: i64) -> result<U8>
```

Require exactly count U8 elements. Floating values are checked when read.

[Source `@std/dense.nex:102`](../lib/dense.nex#L102)

### `std::dense::window_max_i64`

```nex
pub fn window_max_i64(values: list<i64>, width: i64) -> result<list<i64>>
```

Maximum of each complete sliding window in linear time.

[Source `@std/dense.nex:171`](../lib/dense.nex#L171)

## `std::deque`

Import from `std/deque.nex`.

### `std::deque::Deque`

```nex
pub struct Deque<T>
```

[Source `@std/deque.nex:6`](../lib/deque.nex#L6)

#### `std::deque::Deque::items`

```nex
items: list<$std::deque::Deque::T>
```

[Source `@std/deque.nex:7`](../lib/deque.nex#L7)

### `std::deque::Popped`

```nex
pub struct Popped<T>
```

[Source `@std/deque.nex:9`](../lib/deque.nex#L9)

#### `std::deque::Popped::deque`

```nex
deque: std::deque::Deque<$std::deque::Popped::T>
```

[Source `@std/deque.nex:10`](../lib/deque.nex#L10)

#### `std::deque::Popped::value`

```nex
value: $std::deque::Popped::T
```

[Source `@std/deque.nex:11`](../lib/deque.nex#L11)

### `std::deque::empty`

```nex
pub fn empty<T>() -> Deque<T>
```

[Source `@std/deque.nex:14`](../lib/deque.nex#L14)

### `std::deque::is_empty`

```nex
pub fn is_empty<T>(deque: Deque<T>) -> bool
```

[Source `@std/deque.nex:77`](../lib/deque.nex#L77)

### `std::deque::peek_back`

```nex
pub fn peek_back<T>(deque: Deque<T>) -> result<T>
```

[Source `@std/deque.nex:66`](../lib/deque.nex#L66)

### `std::deque::peek_front`

```nex
pub fn peek_front<T>(deque: Deque<T>) -> result<T>
```

[Source `@std/deque.nex:59`](../lib/deque.nex#L59)

### `std::deque::pop_back`

```nex
pub fn pop_back<T>(deque: Deque<T>) -> result<Popped<T>>
```

[Source `@std/deque.nex:45`](../lib/deque.nex#L45)

### `std::deque::pop_front`

```nex
pub fn pop_front<T>(deque: Deque<T>) -> result<Popped<T>>
```

[Source `@std/deque.nex:32`](../lib/deque.nex#L32)

### `std::deque::push_back`

```nex
pub fn push_back<T>(deque: Deque<T>, value: T) -> Deque<T>
```

[Source `@std/deque.nex:18`](../lib/deque.nex#L18)

### `std::deque::push_front`

```nex
pub fn push_front<T>(deque: Deque<T>, value: T) -> Deque<T>
```

[Source `@std/deque.nex:22`](../lib/deque.nex#L22)

### `std::deque::size`

```nex
pub fn size<T>(deque: Deque<T>) -> i64
```

[Source `@std/deque.nex:73`](../lib/deque.nex#L73)

## `std::device`

Import from `std/device.nex`.

### `std::device::Buffer`

```nex
pub server resource Buffer
```

[Source `@std/device.nex:5`](../lib/device.nex#L5)

### `std::device::Context`

```nex
pub struct Context
```

[Source `@std/device.nex:13`](../lib/device.nex#L13)

#### `std::device::Context::session`

```nex
session: std::device::Session
```

[Source `@std/device.nex:14`](../lib/device.nex#L14)

#### `std::device::Context::device`

```nex
device: std::compute::Device
```

[Source `@std/device.nex:15`](../lib/device.nex#L15)

#### `std::device::Context::upload`

```nex
upload: server fn(std::device::Session,std::compute::DType,bytes)->result<std::device::Buffer>!{ffi,task}
```

[Source `@std/device.nex:16`](../lib/device.nex#L16)

#### `std::device::Context::dispatch`

```nex
dispatch: server fn(std::device::Session,std::compute::Operation,list<std::device::Tensor>)->result<std::device::Buffer>!{ffi,task}
```

[Source `@std/device.nex:17`](../lib/device.nex#L17)

#### `std::device::Context::download`

```nex
download: server fn(std::device::Buffer)->result<bytes>!{ffi,task}
```

[Source `@std/device.nex:18`](../lib/device.nex#L18)

### `std::device::Session`

```nex
pub server resource Session
```

[Source `@std/device.nex:4`](../lib/device.nex#L4)

### `std::device::Tensor`

```nex
pub struct Tensor
```

[Source `@std/device.nex:6`](../lib/device.nex#L6)

#### `std::device::Tensor::dtype`

```nex
dtype: std::compute::DType
```

[Source `@std/device.nex:7`](../lib/device.nex#L7)

#### `std::device::Tensor::shape`

```nex
shape: list<i64>
```

[Source `@std/device.nex:8`](../lib/device.nex#L8)

#### `std::device::Tensor::buffer`

```nex
buffer: std::device::Buffer
```

[Source `@std/device.nex:9`](../lib/device.nex#L9)

#### `std::device::Tensor::device_id`

```nex
device_id: str
```

[Source `@std/device.nex:10`](../lib/device.nex#L10)

#### `std::device::Tensor::download`

```nex
download: server fn(std::device::Buffer)->result<bytes>!{ffi,task}
```

[Source `@std/device.nex:11`](../lib/device.nex#L11)

### `std::device::byte_count`

```nex
pub fn byte_count(dtype: c::DType, shape: list<i64>) -> result<i64>
```

[Source `@std/device.nex:31`](../lib/device.nex#L31)

### `std::device::close_context`

```nex
pub server fn close_context(value: Context) -> bool !{task, ffi}
```

[Source `@std/device.nex:143`](../lib/device.nex#L143)

### `std::device::close_tensor`

```nex
pub server fn close_tensor(value: Tensor) -> bool !{task, ffi}
```

[Source `@std/device.nex:140`](../lib/device.nex#L140)

### `std::device::context`

```nex
pub server fn context(session: Session, device: c::Device, upload: server fn(Session, c::DType, bytes) -> result<Buffer> !{task, ffi}, dispatch: server fn(Session, c::Operation, list<Tensor>) -> result<Buffer> !{task, ffi}, download: server fn(Buffer) -> result<bytes> !{task, ffi}) -> result<Context>
```

[Source `@std/device.nex:21`](../lib/device.nex#L21)

### `std::device::dispatch`

```nex
pub server fn dispatch(ctx: Context, op: c::Operation, inputs: list<Tensor>) -> result<Tensor> !{task, ffi}
```

[Source `@std/device.nex:111`](../lib/device.nex#L111)

### `std::device::download`

```nex
pub server fn download(value: Tensor) -> result<c::Tensor> !{task, ffi}
```

[Source `@std/device.nex:126`](../lib/device.nex#L126)

### `std::device::execute`

```nex
pub server fn execute(ctx: Context, request: c::Request) -> result<c::Response> !{task, ffi}
```

[Source `@std/device.nex:170`](../lib/device.nex#L170)

### `std::device::upload`

```nex
pub server fn upload(ctx: Context, value: c::Tensor) -> result<Tensor> !{task, ffi}
```

[Source `@std/device.nex:102`](../lib/device.nex#L102)

## `std::dns`

Import from `std/dns.nex`.

### `std::dns::Client`

```nex
pub struct Client
```

[Source `@std/dns.nex:9`](../lib/dns.nex#L9)

#### `std::dns::Client::lookup`

```nex
lookup: server fn(std::dns::Request)->result<list<str>>!{ffi,task}
```

[Source `@std/dns.nex:10`](../lib/dns.nex#L10)

### `std::dns::Request`

```nex
pub struct Request
```

[Source `@std/dns.nex:3`](../lib/dns.nex#L3)

#### `std::dns::Request::authority`

```nex
authority: str
```

[Source `@std/dns.nex:4`](../lib/dns.nex#L4)

#### `std::dns::Request::hostname`

```nex
hostname: str
```

[Source `@std/dns.nex:5`](../lib/dns.nex#L5)

#### `std::dns::Request::answer_limit`

```nex
answer_limit: i64
```

[Source `@std/dns.nex:6`](../lib/dns.nex#L6)

#### `std::dns::Request::timeout_ms`

```nex
timeout_ms: i64
```

[Source `@std/dns.nex:7`](../lib/dns.nex#L7)

### `std::dns::client_context`

```nex
pub server fn client_context(lookup: server fn(Request) -> result<list<str>> !{task, ffi}) -> Client
```

[Source `@std/dns.nex:12`](../lib/dns.nex#L12)

### `std::dns::execute`

```nex
pub server fn execute(ctx: Client, value: Request) -> result<list<str>> !{task, ffi}
```

[Source `@std/dns.nex:70`](../lib/dns.nex#L70)

### `std::dns::lookup`

```nex
pub server fn lookup(ctx: Client, authority: str, hostname: str, timeout_ms: i64) -> result<list<str>> !{task, ffi}
```

[Source `@std/dns.nex:74`](../lib/dns.nex#L74)

### `std::dns::request`

```nex
pub fn request(authority: str, hostname: str, answer_limit: i64, timeout_ms: i64) -> Request
```

[Source `@std/dns.nex:15`](../lib/dns.nex#L15)

### `std::dns::validate`

```nex
pub fn validate(value: Request) -> result<bool>
```

[Source `@std/dns.nex:18`](../lib/dns.nex#L18)

## `std::fifo`

Import from `std/fifo.nex`.

### `std::fifo::Popped`

```nex
pub struct Popped<T>
```

[Source `@std/fifo.nex:9`](../lib/fifo.nex#L9)

#### `std::fifo::Popped::queue`

```nex
queue: std::fifo::Queue<$std::fifo::Popped::T>
```

[Source `@std/fifo.nex:10`](../lib/fifo.nex#L10)

#### `std::fifo::Popped::value`

```nex
value: $std::fifo::Popped::T
```

[Source `@std/fifo.nex:11`](../lib/fifo.nex#L11)

### `std::fifo::Queue`

```nex
pub struct Queue<T>
```

[Source `@std/fifo.nex:6`](../lib/fifo.nex#L6)

#### `std::fifo::Queue::sequence`

```nex
sequence: std::sequence::Sequence<$std::fifo::Queue::T>
```

[Source `@std/fifo.nex:7`](../lib/fifo.nex#L7)

### `std::fifo::dequeue`

```nex
pub fn dequeue<T>(queue: Queue<T>) -> result<Popped<T>>
```

[Source `@std/fifo.nex:19`](../lib/fifo.nex#L19)

### `std::fifo::empty`

```nex
pub fn empty<T>() -> Queue<T>
```

[Source `@std/fifo.nex:13`](../lib/fifo.nex#L13)

### `std::fifo::enqueue`

```nex
pub fn enqueue<T>(queue: Queue<T>, value: T) -> Queue<T>
```

[Source `@std/fifo.nex:16`](../lib/fifo.nex#L16)

### `std::fifo::height`

```nex
pub fn height<T>(queue: Queue<T>) -> i64
```

[Source `@std/fifo.nex:41`](../lib/fifo.nex#L41)

### `std::fifo::is_empty`

```nex
pub fn is_empty<T>(queue: Queue<T>) -> bool
```

[Source `@std/fifo.nex:35`](../lib/fifo.nex#L35)

### `std::fifo::items`

```nex
pub fn items<T>(queue: Queue<T>) -> list<T>
```

[Source `@std/fifo.nex:38`](../lib/fifo.nex#L38)

### `std::fifo::peek`

```nex
pub fn peek<T>(queue: Queue<T>) -> result<T>
```

[Source `@std/fifo.nex:26`](../lib/fifo.nex#L26)

### `std::fifo::size`

```nex
pub fn size<T>(queue: Queue<T>) -> i64
```

[Source `@std/fifo.nex:32`](../lib/fifo.nex#L32)

### `std::fifo::validate`

```nex
pub fn validate<T>(queue: Queue<T>) -> bool
```

[Source `@std/fifo.nex:44`](../lib/fifo.nex#L44)

## `std::file_io`

Import from `std/file_io.nex`.

### `std::file_io::write_all`

```nex
pub server fn write_all(output: file, data: bytes) -> result<i64> !{fs}
```

[Source `@std/file_io.nex:20`](../lib/file_io.nex#L20)

## `std::fixed_decimal`

Exact decimal arithmetic with explicit scales and rounding.

Import from `std/fixed_decimal.nex`.

### `std::fixed_decimal::Decimal`

```nex
pub struct Decimal
```

A signed coefficient and a nonnegative scale in decimal places.

[Source `@std/fixed_decimal.nex:9`](../lib/fixed_decimal.nex#L9)

#### `std::fixed_decimal::Decimal::coefficient`

```nex
coefficient: std::bigint::Int
```

[Source `@std/fixed_decimal.nex:10`](../lib/fixed_decimal.nex#L10)

#### `std::fixed_decimal::Decimal::scale`

```nex
scale: i64
```

[Source `@std/fixed_decimal.nex:11`](../lib/fixed_decimal.nex#L11)

### `std::fixed_decimal::Rounding`

```nex
pub enum Rounding
```

Select truncation, nearest with ties to even, or nearest with ties away from zero.

[Source `@std/fixed_decimal.nex:109`](../lib/fixed_decimal.nex#L109)

#### `std::fixed_decimal::Rounding::TowardZero`

```nex
TowardZero()
```

[Source `@std/fixed_decimal.nex:110`](../lib/fixed_decimal.nex#L110)

#### `std::fixed_decimal::Rounding::HalfEven`

```nex
HalfEven()
```

[Source `@std/fixed_decimal.nex:111`](../lib/fixed_decimal.nex#L111)

#### `std::fixed_decimal::Rounding::HalfAway`

```nex
HalfAway()
```

[Source `@std/fixed_decimal.nex:112`](../lib/fixed_decimal.nex#L112)

### `std::fixed_decimal::add`

```nex
pub fn add(left: Decimal, right: Decimal) -> result<Decimal>
```

Add two decimals at the greater of their input scales.

[Source `@std/fixed_decimal.nex:81`](../lib/fixed_decimal.nex#L81)

### `std::fixed_decimal::compare`

```nex
pub fn compare(left: Decimal, right: Decimal) -> result<i64>
```

Compare numeric values independently of their displayed scale.

[Source `@std/fixed_decimal.nex:95`](../lib/fixed_decimal.nex#L95)

### `std::fixed_decimal::divide`

```nex
pub fn divide(left: Decimal, right: Decimal, scale: i64, rounding: Rounding) -> result<Decimal>
```

Divide at the requested scale with the selected rounding rule.

[Source `@std/fixed_decimal.nex:116`](../lib/fixed_decimal.nex#L116)

### `std::fixed_decimal::format`

```nex
pub fn format(value: Decimal) -> result<str>
```

Format the value while keeping its trailing fractional zeroes.

[Source `@std/fixed_decimal.nex:48`](../lib/fixed_decimal.nex#L48)

### `std::fixed_decimal::multiply`

```nex
pub fn multiply(left: Decimal, right: Decimal) -> result<Decimal>
```

Multiply the coefficients and add the input scales.

[Source `@std/fixed_decimal.nex:101`](../lib/fixed_decimal.nex#L101)

### `std::fixed_decimal::parse`

```nex
pub fn parse(value: str) -> result<Decimal>
```

Parse a signed decimal without floating-point conversion, preserving its scale.

[Source `@std/fixed_decimal.nex:15`](../lib/fixed_decimal.nex#L15)

### `std::fixed_decimal::subtract`

```nex
pub fn subtract(left: Decimal, right: Decimal) -> result<Decimal>
```

Subtract two decimals at the greater of their input scales.

[Source `@std/fixed_decimal.nex:88`](../lib/fixed_decimal.nex#L88)

## `std::float32`

IEEE binary32 values with checked finite arithmetic.

Import from `std/float32.nex`.

### `std::float32::F32`

```nex
pub struct F32
```

A binary32 value held in an exactly representable f64. Use from_f64 to construct it.

[Source `@std/float32.nex:7`](../lib/float32.nex#L7)

#### `std::float32::F32::value`

```nex
value: f64
```

[Source `@std/float32.nex:8`](../lib/float32.nex#L8)

### `std::float32::add`

```nex
pub fn add(left: F32, right: F32) -> result<F32>
```

Round operands and the sum to binary32.

[Source `@std/float32.nex:22`](../lib/float32.nex#L22)

### `std::float32::divide`

```nex
pub fn divide(left: F32, right: F32) -> result<F32>
```

Divide two binary32 values. Zero is reported as a recoverable error.

[Source `@std/float32.nex:43`](../lib/float32.nex#L43)

### `std::float32::from_f64`

```nex
pub fn from_f64(value: f64) -> result<F32>
```

Round to finite binary32. Out-of-range inputs return E_FLOAT_RANGE.

[Source `@std/float32.nex:12`](../lib/float32.nex#L12)

### `std::float32::multiply`

```nex
pub fn multiply(left: F32, right: F32) -> result<F32>
```

Round operands and the product to binary32.

[Source `@std/float32.nex:36`](../lib/float32.nex#L36)

### `std::float32::subtract`

```nex
pub fn subtract(left: F32, right: F32) -> result<F32>
```

Round operands and the difference to binary32.

[Source `@std/float32.nex:29`](../lib/float32.nex#L29)

### `std::float32::to_f64`

```nex
pub fn to_f64(value: F32) -> result<f64>
```

Read the canonical binary32 value as f64.

[Source `@std/float32.nex:17`](../lib/float32.nex#L17)

## `std::float_math`

Binary64 elementary functions and explicit rounding to binary32.

Import from `std/float_math.nex`.

### `std::float_math::cos`

```nex
pub fn cos(value: f64) -> result<f64>
```

Cosine of an angle in radians.

[Source `@std/float_math.nex:25`](../lib/float_math.nex#L25)

### `std::float_math::exp`

```nex
pub fn exp(value: f64) -> result<f64>
```

Exponential with base e.

[Source `@std/float_math.nex:30`](../lib/float_math.nex#L30)

### `std::float_math::log`

```nex
pub fn log(value: f64) -> result<f64>
```

Natural logarithm of a strictly positive number.

[Source `@std/float_math.nex:15`](../lib/float_math.nex#L15)

### `std::float_math::round_f32`

```nex
pub fn round_f32(value: f64) -> result<f64>
```

Round to binary32 and return that value as an exactly representable f64.

[Source `@std/float_math.nex:5`](../lib/float_math.nex#L5)

### `std::float_math::sin`

```nex
pub fn sin(value: f64) -> result<f64>
```

Sine of an angle in radians.

[Source `@std/float_math.nex:20`](../lib/float_math.nex#L20)

### `std::float_math::sqrt`

```nex
pub fn sqrt(value: f64) -> result<f64>
```

Nonnegative square root.

[Source `@std/float_math.nex:10`](../lib/float_math.nex#L10)

## `std::fs`

Read directory entries and metadata under the host-configured filesystem scope.

Import from `std/fs.nex`.

### `std::fs::Entry`

```nex
pub struct Entry
```

Path relative to the scope root, entry kind, regular-file size and modification time in Unix seconds.

[Source `@std/fs.nex:8`](../lib/fs.nex#L8)

#### `std::fs::Entry::path`

```nex
path: str
```

[Source `@std/fs.nex:9`](../lib/fs.nex#L9)

#### `std::fs::Entry::kind`

```nex
kind: str
```

[Source `@std/fs.nex:10`](../lib/fs.nex#L10)

#### `std::fs::Entry::size`

```nex
size: i64
```

[Source `@std/fs.nex:11`](../lib/fs.nex#L11)

#### `std::fs::Entry::modified_unix_seconds`

```nex
modified_unix_seconds: i64
```

[Source `@std/fs.nex:12`](../lib/fs.nex#L12)

### `std::fs::glob`

```nex
pub server fn glob(value: str, depth: i64, scan_limit: i64) -> result<list<Entry>> !{fs}
```

Find paths below the filesystem root that match a portable glob. The scan budget applies before filtering.

[Source `@std/fs.nex:48`](../lib/fs.nex#L48)

### `std::fs::list_dir`

```nex
pub server fn list_dir(path: str, limit: i64) -> result<list<Entry>> !{fs}
```

List immediate children in UTF-8 path order.

[Source `@std/fs.nex:43`](../lib/fs.nex#L43)

### `std::fs::mkdir`

```nex
pub server fn mkdir(path: str) -> result<bool> !{fs}
```

Create one directory under FileScope. An existing directory returns false.

[Source `@std/fs.nex:69`](../lib/fs.nex#L69)

### `std::fs::publish`

```nex
pub server fn publish(path: str, data: bytes) -> result<bool> !{task, fs}
```

Atomically replace a regular file with up to 8 MiB of binary data in a task.
The host writes a private sibling in chunks and flushes it before rename.

**Error `LIMIT`** The input exceeds 8 MiB.

[Source `@std/fs.nex:64`](../lib/fs.nex#L64)

### `std::fs::remove_dir`

```nex
pub server fn remove_dir(path: str) -> result<bool> !{fs}
```

Remove one empty directory. A missing directory returns false.

[Source `@std/fs.nex:84`](../lib/fs.nex#L84)

### `std::fs::remove_file`

```nex
pub server fn remove_file(path: str) -> result<bool> !{fs}
```

Remove an ordinary file. A missing file returns false.

[Source `@std/fs.nex:79`](../lib/fs.nex#L79)

### `std::fs::rename`

```nex
pub server fn rename(source: str, destination: str) -> result<bool> !{fs}
```

Move an entry within FileScope. An existing destination produces an error.

[Source `@std/fs.nex:74`](../lib/fs.nex#L74)

### `std::fs::stat`

```nex
pub server fn stat(path: str) -> result<Entry> !{fs}
```

Read metadata for one path, including the kind of a symbolic link.

[Source `@std/fs.nex:21`](../lib/fs.nex#L21)

### `std::fs::temp_file`

```nex
pub server fn temp_file(directory: str) -> result<str> !{fs}
```

Exclusively reserve an empty temporary file and return its root-relative path.

[Source `@std/fs.nex:89`](../lib/fs.nex#L89)

### `std::fs::walk`

```nex
pub server fn walk(path: str, depth: i64, limit: i64) -> result<list<Entry>> !{fs}
```

Enumerate directory entries in UTF-8 path order without following symbolic links.

**Parameter `path`** Scope-relative directory. Use "." for the scope root.

**Parameter `depth`** Additional directory levels below the immediate children, from zero through 32.

**Parameter `limit`** Maximum number of visited entries, from one through 4096.

**Error `E_DIRECTORY_LIMIT`** The depth or entry budget was exceeded.

[Source `@std/fs.nex:32`](../lib/fs.nex#L32)

## `std::geo`

WGS84 coordinates in longitude, latitude order. Distances use metres.

Import from `std/geo.nex`.

### `std::geo::Point`

```nex
pub struct Point
```

[Source `@std/geo.nex:5`](../lib/geo.nex#L5)

#### `std::geo::Point::lon`

```nex
lon: f64
```

[Source `@std/geo.nex:6`](../lib/geo.nex#L6)

#### `std::geo::Point::lat`

```nex
lat: f64
```

[Source `@std/geo.nex:7`](../lib/geo.nex#L7)

### `std::geo::distance`

```nex
pub server fn distance(a: Point, b: Point) -> result<f64> !{db}
```

Geodesic distance on the WGS84 spheroid using a parameterized PostGIS query.

[Source `@std/geo.nex:25`](../lib/geo.nex#L25)

### `std::geo::params`

```nex
pub fn params(p: Point) -> result<list<sql::Value>>
```

Values for ST_SetSRID(ST_MakePoint($1,$2),4326).

[Source `@std/geo.nex:19`](../lib/geo.nex#L19)

### `std::geo::point`

```nex
pub fn point(lon: f64, lat: f64) -> result<Point>
```

Validate lon/lat before entering a PostGIS query.

[Source `@std/geo.nex:11`](../lib/geo.nex#L11)

### `std::geo::within`

```nex
pub server fn within(a: Point, b: Point, metres: f64) -> result<bool> !{db}
```

True within the given distance, including the boundary.

[Source `@std/geo.nex:36`](../lib/geo.nex#L36)

## `std::glob`

Portable matching of slash-separated paths.

Import from `std/glob.nex`.

### `std::glob::matches`

```nex
pub fn matches(pattern: str, value: str) -> result<bool>
```

Match a path with * and ? within one component and ** across entire components.

[Source `@std/glob.nex:37`](../lib/glob.nex#L37)

## `std::hash`

Import from `std/hash.nex`.

### `std::hash::binary`

```nex
pub fn binary(value: bytes) -> i64
```

[Source `@std/hash.nex:14`](../lib/hash.nex#L14)

### `std::hash::boolean`

```nex
pub fn boolean(value: bool) -> i64
```

[Source `@std/hash.nex:8`](../lib/hash.nex#L8)

### `std::hash::equal`

```nex
pub fn equal<T>(left: T, right: T) -> bool
```

[Source `@std/hash.nex:26`](../lib/hash.nex#L26)

### `std::hash::integer`

```nex
pub fn integer(value: i64) -> i64
```

[Source `@std/hash.nex:5`](../lib/hash.nex#L5)

### `std::hash::text`

```nex
pub fn text(value: str) -> i64
```

[Source `@std/hash.nex:23`](../lib/hash.nex#L23)

## `std::hash_map`

Import from `std/hash_map.nex`.

### `std::hash_map::Entry`

```nex
pub struct Entry<K, V>
```

[Source `@std/hash_map.nex:21`](../lib/hash_map.nex#L21)

#### `std::hash_map::Entry::key`

```nex
key: $std::hash_map::Entry::K
```

[Source `@std/hash_map.nex:22`](../lib/hash_map.nex#L22)

#### `std::hash_map::Entry::value`

```nex
value: $std::hash_map::Entry::V
```

[Source `@std/hash_map.nex:23`](../lib/hash_map.nex#L23)

### `std::hash_map::Item`

```nex
pub struct Item<K, V>
```

[Source `@std/hash_map.nex:5`](../lib/hash_map.nex#L5)

#### `std::hash_map::Item::hash`

```nex
hash: i64
```

[Source `@std/hash_map.nex:6`](../lib/hash_map.nex#L6)

#### `std::hash_map::Item::key`

```nex
key: $std::hash_map::Item::K
```

[Source `@std/hash_map.nex:7`](../lib/hash_map.nex#L7)

#### `std::hash_map::Item::value`

```nex
value: $std::hash_map::Item::V
```

[Source `@std/hash_map.nex:8`](../lib/hash_map.nex#L8)

### `std::hash_map::Map`

```nex
pub struct Map<K, V>
```

[Source `@std/hash_map.nex:16`](../lib/hash_map.nex#L16)

#### `std::hash_map::Map::root`

```nex
root: list<std::hash_map::Node<$std::hash_map::Map::K,$std::hash_map::Map::V>>
```

[Source `@std/hash_map.nex:17`](../lib/hash_map.nex#L17)

#### `std::hash_map::Map::hash`

```nex
hash: fn($std::hash_map::Map::K)->i64
```

[Source `@std/hash_map.nex:18`](../lib/hash_map.nex#L18)

#### `std::hash_map::Map::equal`

```nex
equal: fn($std::hash_map::Map::K,$std::hash_map::Map::K)->bool
```

[Source `@std/hash_map.nex:19`](../lib/hash_map.nex#L19)

### `std::hash_map::Node`

```nex
pub struct Node<K, V>
```

[Source `@std/hash_map.nex:10`](../lib/hash_map.nex#L10)

#### `std::hash_map::Node::items`

```nex
items: list<std::hash_map::Item<$std::hash_map::Node::K,$std::hash_map::Node::V>>
```

[Source `@std/hash_map.nex:11`](../lib/hash_map.nex#L11)

#### `std::hash_map::Node::slots`

```nex
slots: list<i64>
```

[Source `@std/hash_map.nex:12`](../lib/hash_map.nex#L12)

#### `std::hash_map::Node::children`

```nex
children: list<std::hash_map::Node<$std::hash_map::Node::K,$std::hash_map::Node::V>>
```

[Source `@std/hash_map.nex:13`](../lib/hash_map.nex#L13)

#### `std::hash_map::Node::count`

```nex
count: i64
```

[Source `@std/hash_map.nex:14`](../lib/hash_map.nex#L14)

### `std::hash_map::empty`

```nex
pub fn empty<K, V>(hash: fn(K) -> i64, equal: fn(K, K) -> bool) -> Map<K, V>
```

[Source `@std/hash_map.nex:188`](../lib/hash_map.nex#L188)

### `std::hash_map::entries`

```nex
pub fn entries<K, V>(map: Map<K, V>) -> list<Entry<K, V>>
```

[Source `@std/hash_map.nex:270`](../lib/hash_map.nex#L270)

### `std::hash_map::get`

```nex
pub fn get<K, V>(map: Map<K, V>, key: K) -> result<V>
```

[Source `@std/hash_map.nex:199`](../lib/hash_map.nex#L199)

### `std::hash_map::has`

```nex
pub fn has<K, V>(map: Map<K, V>, key: K) -> bool
```

[Source `@std/hash_map.nex:228`](../lib/hash_map.nex#L228)

### `std::hash_map::height`

```nex
pub fn height<K, V>(map: Map<K, V>) -> i64
```

[Source `@std/hash_map.nex:309`](../lib/hash_map.nex#L309)

### `std::hash_map::is_empty`

```nex
pub fn is_empty<K, V>(map: Map<K, V>) -> bool
```

[Source `@std/hash_map.nex:237`](../lib/hash_map.nex#L237)

### `std::hash_map::keys`

```nex
pub fn keys<K, V>(map: Map<K, V>) -> list<K>
```

[Source `@std/hash_map.nex:279`](../lib/hash_map.nex#L279)

### `std::hash_map::put`

```nex
pub fn put<K, V>(map: Map<K, V>, key: K, value: V) -> Map<K, V>
```

[Source `@std/hash_map.nex:191`](../lib/hash_map.nex#L191)

### `std::hash_map::remove`

```nex
pub fn remove<K, V>(map: Map<K, V>, key: K) -> Map<K, V>
```

[Source `@std/hash_map.nex:195`](../lib/hash_map.nex#L195)

### `std::hash_map::size`

```nex
pub fn size<K, V>(map: Map<K, V>) -> i64
```

[Source `@std/hash_map.nex:231`](../lib/hash_map.nex#L231)

### `std::hash_map::validate`

```nex
pub fn validate<K, V>(map: Map<K, V>) -> bool
```

[Source `@std/hash_map.nex:374`](../lib/hash_map.nex#L374)

### `std::hash_map::values`

```nex
pub fn values<K, V>(map: Map<K, V>) -> list<V>
```

[Source `@std/hash_map.nex:288`](../lib/hash_map.nex#L288)

## `std::hash_set`

Import from `std/hash_set.nex`.

### `std::hash_set::Set`

```nex
pub struct Set<T>
```

[Source `@std/hash_set.nex:4`](../lib/hash_set.nex#L4)

#### `std::hash_set::Set::table`

```nex
table: std::hash_map::Map<$std::hash_set::Set::T,bool>
```

[Source `@std/hash_set.nex:5`](../lib/hash_set.nex#L5)

### `std::hash_set::add`

```nex
pub fn add<T>(set: Set<T>, value: T) -> Set<T>
```

[Source `@std/hash_set.nex:10`](../lib/hash_set.nex#L10)

### `std::hash_set::difference`

```nex
pub fn difference<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/hash_set.nex:57`](../lib/hash_set.nex#L57)

### `std::hash_set::empty`

```nex
pub fn empty<T>(hash: fn(T) -> i64, equal: fn(T, T) -> bool) -> Set<T>
```

[Source `@std/hash_set.nex:7`](../lib/hash_set.nex#L7)

### `std::hash_set::has`

```nex
pub fn has<T>(set: Set<T>, value: T) -> bool
```

[Source `@std/hash_set.nex:16`](../lib/hash_set.nex#L16)

### `std::hash_set::height`

```nex
pub fn height<T>(set: Set<T>) -> i64
```

[Source `@std/hash_set.nex:28`](../lib/hash_set.nex#L28)

### `std::hash_set::intersection`

```nex
pub fn intersection<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/hash_set.nex:44`](../lib/hash_set.nex#L44)

### `std::hash_set::is_empty`

```nex
pub fn is_empty<T>(set: Set<T>) -> bool
```

[Source `@std/hash_set.nex:25`](../lib/hash_set.nex#L25)

### `std::hash_set::items`

```nex
pub fn items<T>(set: Set<T>) -> list<T>
```

[Source `@std/hash_set.nex:19`](../lib/hash_set.nex#L19)

### `std::hash_set::remove`

```nex
pub fn remove<T>(set: Set<T>, value: T) -> Set<T>
```

[Source `@std/hash_set.nex:13`](../lib/hash_set.nex#L13)

### `std::hash_set::size`

```nex
pub fn size<T>(set: Set<T>) -> i64
```

[Source `@std/hash_set.nex:22`](../lib/hash_set.nex#L22)

### `std::hash_set::union`

```nex
pub fn union<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/hash_set.nex:34`](../lib/hash_set.nex#L34)

### `std::hash_set::validate`

```nex
pub fn validate<T>(set: Set<T>) -> bool
```

[Source `@std/hash_set.nex:31`](../lib/hash_set.nex#L31)

## `std::heap`

Import from `std/heap.nex`.

### `std::heap::Heap`

```nex
pub struct Heap<T>
```

[Source `@std/heap.nex:13`](../lib/heap.nex#L13)

#### `std::heap::Heap::root`

```nex
root: list<std::heap::Node<$std::heap::Heap::T>>
```

[Source `@std/heap.nex:14`](../lib/heap.nex#L14)

#### `std::heap::Heap::compare`

```nex
compare: fn($std::heap::Heap::T,$std::heap::Heap::T)->i64
```

[Source `@std/heap.nex:15`](../lib/heap.nex#L15)

### `std::heap::Node`

```nex
pub struct Node<T>
```

[Source `@std/heap.nex:6`](../lib/heap.nex#L6)

#### `std::heap::Node::value`

```nex
value: $std::heap::Node::T
```

[Source `@std/heap.nex:7`](../lib/heap.nex#L7)

#### `std::heap::Node::left`

```nex
left: list<std::heap::Node<$std::heap::Node::T>>
```

[Source `@std/heap.nex:8`](../lib/heap.nex#L8)

#### `std::heap::Node::right`

```nex
right: list<std::heap::Node<$std::heap::Node::T>>
```

[Source `@std/heap.nex:9`](../lib/heap.nex#L9)

#### `std::heap::Node::rank`

```nex
rank: i64
```

[Source `@std/heap.nex:10`](../lib/heap.nex#L10)

#### `std::heap::Node::count`

```nex
count: i64
```

[Source `@std/heap.nex:11`](../lib/heap.nex#L11)

### `std::heap::Popped`

```nex
pub struct Popped<T>
```

[Source `@std/heap.nex:17`](../lib/heap.nex#L17)

#### `std::heap::Popped::heap`

```nex
heap: std::heap::Heap<$std::heap::Popped::T>
```

[Source `@std/heap.nex:18`](../lib/heap.nex#L18)

#### `std::heap::Popped::value`

```nex
value: $std::heap::Popped::T
```

[Source `@std/heap.nex:19`](../lib/heap.nex#L19)

### `std::heap::ascending`

```nex
pub fn ascending<T: ordered>() -> Heap<T>
```

[Source `@std/heap.nex:56`](../lib/heap.nex#L56)

### `std::heap::descending`

```nex
pub fn descending<T: ordered>() -> Heap<T>
```

[Source `@std/heap.nex:67`](../lib/heap.nex#L67)

### `std::heap::empty`

```nex
pub fn empty<T>(compare: fn(T, T) -> i64) -> Heap<T>
```

[Source `@std/heap.nex:53`](../lib/heap.nex#L53)

### `std::heap::is_empty`

```nex
pub fn is_empty<T>(heap: Heap<T>) -> bool
```

[Source `@std/heap.nex:81`](../lib/heap.nex#L81)

### `std::heap::items`

```nex
pub fn items<T>(heap: Heap<T>) -> list<T>
```

[Source `@std/heap.nex:114`](../lib/heap.nex#L114)

### `std::heap::merge`

```nex
pub fn merge<T>(left: Heap<T>, right: Heap<T>) -> Heap<T>
```

[Source `@std/heap.nex:136`](../lib/heap.nex#L136)

### `std::heap::peek`

```nex
pub fn peek<T>(heap: Heap<T>) -> result<T>
```

[Source `@std/heap.nex:90`](../lib/heap.nex#L90)

### `std::heap::pop`

```nex
pub fn pop<T>(heap: Heap<T>) -> result<Popped<T>>
```

[Source `@std/heap.nex:96`](../lib/heap.nex#L96)

### `std::heap::push_value`

```nex
pub fn push_value<T>(heap: Heap<T>, value: T) -> Heap<T>
```

[Source `@std/heap.nex:87`](../lib/heap.nex#L87)

### `std::heap::rank`

```nex
pub fn rank<T>(heap: Heap<T>) -> i64
```

[Source `@std/heap.nex:84`](../lib/heap.nex#L84)

### `std::heap::size`

```nex
pub fn size<T>(heap: Heap<T>) -> i64
```

[Source `@std/heap.nex:78`](../lib/heap.nex#L78)

### `std::heap::sorted`

```nex
pub fn sorted<T>(heap: Heap<T>) -> list<T>
```

[Source `@std/heap.nex:127`](../lib/heap.nex#L127)

### `std::heap::validate`

```nex
pub fn validate<T>(heap: Heap<T>) -> bool
```

[Source `@std/heap.nex:148`](../lib/heap.nex#L148)

## `std::http`

Import from `std/http.nex`.

### `std::http::ApiRequest`

```nex
pub struct ApiRequest
```

Opt-in native API handler input. The body contains unmodified bytes.

[Source `@std/http.nex:36`](../lib/http.nex#L36)

#### `std::http::ApiRequest::method`

```nex
method: str
```

[Source `@std/http.nex:37`](../lib/http.nex#L37)

#### `std::http::ApiRequest::path`

```nex
path: str
```

[Source `@std/http.nex:38`](../lib/http.nex#L38)

#### `std::http::ApiRequest::query`

```nex
query: str
```

[Source `@std/http.nex:39`](../lib/http.nex#L39)

#### `std::http::ApiRequest::body`

```nex
body: bytes
```

[Source `@std/http.nex:40`](../lib/http.nex#L40)

#### `std::http::ApiRequest::user`

```nex
user: str
```

[Source `@std/http.nex:41`](../lib/http.nex#L41)

#### `std::http::ApiRequest::request_id`

```nex
request_id: str
```

[Source `@std/http.nex:42`](../lib/http.nex#L42)

#### `std::http::ApiRequest::headers`

```nex
headers: list<std::http::Header>
```

[Source `@std/http.nex:43`](../lib/http.nex#L43)

### `std::http::ApiResponse`

```nex
pub struct ApiResponse
```

An explicit response with binary content and repeatable headers.

[Source `@std/http.nex:47`](../lib/http.nex#L47)

#### `std::http::ApiResponse::status`

```nex
status: i64
```

[Source `@std/http.nex:48`](../lib/http.nex#L48)

#### `std::http::ApiResponse::body`

```nex
body: bytes
```

[Source `@std/http.nex:49`](../lib/http.nex#L49)

#### `std::http::ApiResponse::content_type`

```nex
content_type: str
```

[Source `@std/http.nex:50`](../lib/http.nex#L50)

#### `std::http::ApiResponse::headers`

```nex
headers: list<std::http::Header>
```

[Source `@std/http.nex:51`](../lib/http.nex#L51)

### `std::http::Header`

```nex
pub struct Header
```

A single field. Incoming names are lowercase ASCII and duplicates retain their order.

[Source `@std/http.nex:30`](../lib/http.nex#L30)

#### `std::http::Header::name`

```nex
name: str
```

[Source `@std/http.nex:31`](../lib/http.nex#L31)

#### `std::http::Header::value`

```nex
value: str
```

[Source `@std/http.nex:32`](../lib/http.nex#L32)

### `std::http::Request`

```nex
pub struct Request
```

[Source `@std/http.nex:3`](../lib/http.nex#L3)

#### `std::http::Request::method`

```nex
method: str
```

[Source `@std/http.nex:4`](../lib/http.nex#L4)

#### `std::http::Request::path`

```nex
path: str
```

[Source `@std/http.nex:5`](../lib/http.nex#L5)

#### `std::http::Request::query`

```nex
query: str
```

[Source `@std/http.nex:6`](../lib/http.nex#L6)

#### `std::http::Request::body`

```nex
body: str
```

[Source `@std/http.nex:7`](../lib/http.nex#L7)

#### `std::http::Request::user`

```nex
user: str
```

[Source `@std/http.nex:8`](../lib/http.nex#L8)

#### `std::http::Request::request_id`

```nex
request_id: str
```

[Source `@std/http.nex:9`](../lib/http.nex#L9)

### `std::http::Response`

```nex
pub struct Response
```

[Source `@std/http.nex:11`](../lib/http.nex#L11)

#### `std::http::Response::status`

```nex
status: i64
```

[Source `@std/http.nex:12`](../lib/http.nex#L12)

#### `std::http::Response::body`

```nex
body: str
```

[Source `@std/http.nex:13`](../lib/http.nex#L13)

#### `std::http::Response::content_type`

```nex
content_type: str
```

[Source `@std/http.nex:14`](../lib/http.nex#L14)

### `std::http::cancel_group`

```nex
pub server fn cancel_group(owner: str, group: str) -> result<i64> !{io}
```

Mark the owner's active group, counting each operation only on the first mark.

[Source `@std/http.nex:112`](../lib/http.nex#L112)

### `std::http::cancel_operation`

```nex
pub server fn cancel_operation(owner: str, key: str) -> result<i64> !{io}
```

Mark a matching active operation from an authorized POST, returning the new count.

[Source `@std/http.nex:107`](../lib/http.nex#L107)

### `std::http::finish_operation`

```nex
pub server fn finish_operation() -> result<bool> !{io}
```

Remove the registration and return the final flag atomically before commit.

[Source `@std/http.nex:117`](../lib/http.nex#L117)

### `std::http::header_values`

```nex
pub fn header_values(request: ApiRequest, name: str) -> list<str>
```

Return all matching values. Check their count before trusting singleton credentials.

[Source `@std/http.nex:55`](../lib/http.nex#L55)

### `std::http::json_response`

```nex
pub fn json_response(status: i64, encoded_body: str) -> Response
```

[Source `@std/http.nex:17`](../lib/http.nex#L17)

### `std::http::operation_cancelled`

```nex
pub server fn operation_cancelled() -> result<bool> !{io}
```

Poll the cooperative flag without interrupting the handler or its transaction.

[Source `@std/http.nex:101`](../lib/http.nex#L101)

### `std::http::register_operation`

```nex
pub server fn register_operation(owner: str, key: str, group: str) -> result<bool> !{io}
```

Register one operation on the current API request. An empty group disables grouping.

[Source `@std/http.nex:95`](../lib/http.nex#L95)

### `std::http::text_response`

```nex
pub fn text_response(status: i64, body: str) -> Response
```

[Source `@std/http.nex:20`](../lib/http.nex#L20)

### `std::http::websocket_accept`

```nex
pub fn websocket_accept(principal: str, topic: str) -> ApiResponse
```

Admit a WebSocket principal to one application-selected topic after authorization.

[Source `@std/http.nex:82`](../lib/http.nex#L82)

### `std::http::websocket_publish`

```nex
pub fn websocket_publish(topic: str, message: str) -> ApiResponse
```

Queue a UTF-8 text message for an authorized topic from POST or PG_NOTIFY.

[Source `@std/http.nex:90`](../lib/http.nex#L90)

## `std::http_client`

Import from `std/http_client.nex`.

### `std::http_client::Client`

```nex
pub struct Client
```

[Source `@std/http_client.nex:25`](../lib/http_client.nex#L25)

#### `std::http_client::Client::send`

```nex
send: server fn(std::http_client::Request)->result<std::http_client::Response>!{ffi,task}
```

[Source `@std/http_client.nex:26`](../lib/http_client.nex#L26)

### `std::http_client::Header`

```nex
pub struct Header
```

[Source `@std/http_client.nex:3`](../lib/http_client.nex#L3)

#### `std::http_client::Header::name`

```nex
name: str
```

[Source `@std/http_client.nex:4`](../lib/http_client.nex#L4)

#### `std::http_client::Header::value`

```nex
value: bytes
```

[Source `@std/http_client.nex:5`](../lib/http_client.nex#L5)

### `std::http_client::Request`

```nex
pub struct Request
```

[Source `@std/http_client.nex:7`](../lib/http_client.nex#L7)

#### `std::http_client::Request::authority`

```nex
authority: str
```

[Source `@std/http_client.nex:8`](../lib/http_client.nex#L8)

#### `std::http_client::Request::method`

```nex
method: str
```

[Source `@std/http_client.nex:9`](../lib/http_client.nex#L9)

#### `std::http_client::Request::url`

```nex
url: str
```

[Source `@std/http_client.nex:10`](../lib/http_client.nex#L10)

#### `std::http_client::Request::headers`

```nex
headers: list<std::http_client::Header>
```

[Source `@std/http_client.nex:11`](../lib/http_client.nex#L11)

#### `std::http_client::Request::body`

```nex
body: bytes
```

[Source `@std/http_client.nex:12`](../lib/http_client.nex#L12)

#### `std::http_client::Request::reply_limit`

```nex
reply_limit: i64
```

[Source `@std/http_client.nex:13`](../lib/http_client.nex#L13)

#### `std::http_client::Request::timeout_ms`

```nex
timeout_ms: i64
```

[Source `@std/http_client.nex:14`](../lib/http_client.nex#L14)

#### `std::http_client::Request::redirect_limit`

```nex
redirect_limit: i64
```

[Source `@std/http_client.nex:15`](../lib/http_client.nex#L15)

#### `std::http_client::Request::protocol`

```nex
protocol: str
```

[Source `@std/http_client.nex:16`](../lib/http_client.nex#L16)

### `std::http_client::Response`

```nex
pub struct Response
```

[Source `@std/http_client.nex:18`](../lib/http_client.nex#L18)

#### `std::http_client::Response::status`

```nex
status: i64
```

[Source `@std/http_client.nex:19`](../lib/http_client.nex#L19)

#### `std::http_client::Response::headers`

```nex
headers: list<std::http_client::Header>
```

[Source `@std/http_client.nex:20`](../lib/http_client.nex#L20)

#### `std::http_client::Response::body`

```nex
body: bytes
```

[Source `@std/http_client.nex:21`](../lib/http_client.nex#L21)

#### `std::http_client::Response::protocol`

```nex
protocol: str
```

[Source `@std/http_client.nex:22`](../lib/http_client.nex#L22)

#### `std::http_client::Response::url`

```nex
url: str
```

[Source `@std/http_client.nex:23`](../lib/http_client.nex#L23)

### `std::http_client::client_context`

```nex
pub server fn client_context(send: server fn(Request) -> result<Response> !{task, ffi}) -> Client
```

[Source `@std/http_client.nex:28`](../lib/http_client.nex#L28)

### `std::http_client::execute`

```nex
pub server fn execute(ctx: Client, value: Request) -> result<Response> !{task, ffi}
```

[Source `@std/http_client.nex:166`](../lib/http_client.nex#L166)

### `std::http_client::get`

```nex
pub server fn get(ctx: Client, authority: str, url: str, timeout_ms: i64) -> result<Response> !{task, ffi}
```

[Source `@std/http_client.nex:170`](../lib/http_client.nex#L170)

### `std::http_client::get_json`

```nex
pub server fn get_json<T: wire>(ctx: Client, authority: str, url: str, timeout_ms: i64) -> result<T> !{task, ffi}
```

[Source `@std/http_client.nex:189`](../lib/http_client.nex#L189)

### `std::http_client::header`

```nex
pub fn header(name: str, value: str) -> Header
```

[Source `@std/http_client.nex:31`](../lib/http_client.nex#L31)

### `std::http_client::json`

```nex
pub fn json<T: wire>(value: Response) -> result<T>
```

[Source `@std/http_client.nex:179`](../lib/http_client.nex#L179)

### `std::http_client::limits`

```nex
pub fn limits(value: Request, reply_limit: i64, redirect_limit: i64, protocol: str) -> Request
```

[Source `@std/http_client.nex:40`](../lib/http_client.nex#L40)

### `std::http_client::post`

```nex
pub server fn post(ctx: Client, authority: str, url: str, body: bytes, timeout_ms: i64) -> result<Response> !{task, ffi}
```

[Source `@std/http_client.nex:173`](../lib/http_client.nex#L173)

### `std::http_client::request`

```nex
pub fn request(authority: str, method: str, url: str, body: bytes, timeout_ms: i64) -> Request
```

[Source `@std/http_client.nex:34`](../lib/http_client.nex#L34)

### `std::http_client::require_success`

```nex
pub fn require_success(value: Response) -> result<Response>
```

[Source `@std/http_client.nex:183`](../lib/http_client.nex#L183)

### `std::http_client::text`

```nex
pub fn text(value: Response) -> result<str>
```

[Source `@std/http_client.nex:176`](../lib/http_client.nex#L176)

### `std::http_client::url_component`

```nex
pub fn url_component(value: str) -> str
```

[Source `@std/http_client.nex:61`](../lib/http_client.nex#L61)

### `std::http_client::validate`

```nex
pub fn validate(value: Request) -> result<bool>
```

[Source `@std/http_client.nex:77`](../lib/http_client.nex#L77)

### `std::http_client::with_header`

```nex
pub fn with_header(value: Request, name: str, text: str) -> Request
```

[Source `@std/http_client.nex:37`](../lib/http_client.nex#L37)

## `std::http_files`

Import from `std/http_files.nex`.

### `std::http_files::Event`

```nex
pub struct Event
```

[Source `@std/http_files.nex:32`](../lib/http_files.nex#L32)

#### `std::http_files::Event::kind`

```nex
kind: str
```

[Source `@std/http_files.nex:33`](../lib/http_files.nex#L33)

#### `std::http_files::Event::peer`

```nex
peer: str
```

[Source `@std/http_files.nex:34`](../lib/http_files.nex#L34)

#### `std::http_files::Event::topic`

```nex
topic: str
```

[Source `@std/http_files.nex:35`](../lib/http_files.nex#L35)

#### `std::http_files::Event::text`

```nex
text: str
```

[Source `@std/http_files.nex:36`](../lib/http_files.nex#L36)

#### `std::http_files::Event::data`

```nex
data: bytes
```

[Source `@std/http_files.nex:37`](../lib/http_files.nex#L37)

#### `std::http_files::Event::binary`

```nex
binary: bool
```

[Source `@std/http_files.nex:38`](../lib/http_files.nex#L38)

#### `std::http_files::Event::job_id`

```nex
job_id: str
```

[Source `@std/http_files.nex:39`](../lib/http_files.nex#L39)

#### `std::http_files::Event::attempt`

```nex
attempt: i64
```

[Source `@std/http_files.nex:40`](../lib/http_files.nex#L40)

### `std::http_files::Field`

```nex
pub struct Field
```

[Source `@std/http_files.nex:12`](../lib/http_files.nex#L12)

#### `std::http_files::Field::name`

```nex
name: str
```

[Source `@std/http_files.nex:13`](../lib/http_files.nex#L13)

#### `std::http_files::Field::value`

```nex
value: str
```

[Source `@std/http_files.nex:14`](../lib/http_files.nex#L14)

### `std::http_files::Job`

```nex
pub struct Job
```

[Source `@std/http_files.nex:25`](../lib/http_files.nex#L25)

#### `std::http_files::Job::id`

```nex
id: str
```

[Source `@std/http_files.nex:26`](../lib/http_files.nex#L26)

#### `std::http_files::Job::state`

```nex
state: str
```

[Source `@std/http_files.nex:27`](../lib/http_files.nex#L27)

#### `std::http_files::Job::output`

```nex
output: str
```

[Source `@std/http_files.nex:28`](../lib/http_files.nex#L28)

#### `std::http_files::Job::error`

```nex
error: str
```

[Source `@std/http_files.nex:29`](../lib/http_files.nex#L29)

### `std::http_files::Object`

```nex
pub struct Object
```

[Source `@std/http_files.nex:17`](../lib/http_files.nex#L17)

#### `std::http_files::Object::id`

```nex
id: str
```

[Source `@std/http_files.nex:18`](../lib/http_files.nex#L18)

#### `std::http_files::Object::name`

```nex
name: str
```

[Source `@std/http_files.nex:19`](../lib/http_files.nex#L19)

#### `std::http_files::Object::content_type`

```nex
content_type: str
```

[Source `@std/http_files.nex:20`](../lib/http_files.nex#L20)

#### `std::http_files::Object::sha256`

```nex
sha256: str
```

[Source `@std/http_files.nex:21`](../lib/http_files.nex#L21)

#### `std::http_files::Object::size`

```nex
size: i64
```

[Source `@std/http_files.nex:22`](../lib/http_files.nex#L22)

### `std::http_files::Part`

```nex
pub struct Part
```

[Source `@std/http_files.nex:3`](../lib/http_files.nex#L3)

#### `std::http_files::Part::field`

```nex
field: str
```

[Source `@std/http_files.nex:4`](../lib/http_files.nex#L4)

#### `std::http_files::Part::filename`

```nex
filename: str
```

[Source `@std/http_files.nex:5`](../lib/http_files.nex#L5)

#### `std::http_files::Part::content_type`

```nex
content_type: str
```

[Source `@std/http_files.nex:6`](../lib/http_files.nex#L6)

#### `std::http_files::Part::staged_path`

```nex
staged_path: str
```

[Source `@std/http_files.nex:7`](../lib/http_files.nex#L7)

#### `std::http_files::Part::id`

```nex
id: str
```

[Source `@std/http_files.nex:8`](../lib/http_files.nex#L8)

#### `std::http_files::Part::size`

```nex
size: i64
```

[Source `@std/http_files.nex:9`](../lib/http_files.nex#L9)

### `std::http_files::PublicObject`

```nex
pub struct PublicObject
```

Public file metadata with no ownership, digest or storage path.

[Source `@std/http_files.nex:197`](../lib/http_files.nex#L197)

#### `std::http_files::PublicObject::id`

```nex
id: str
```

[Source `@std/http_files.nex:198`](../lib/http_files.nex#L198)

#### `std::http_files::PublicObject::name`

```nex
name: str
```

[Source `@std/http_files.nex:199`](../lib/http_files.nex#L199)

#### `std::http_files::PublicObject::content_type`

```nex
content_type: str
```

[Source `@std/http_files.nex:200`](../lib/http_files.nex#L200)

#### `std::http_files::PublicObject::size`

```nex
size: i64
```

[Source `@std/http_files.nex:201`](../lib/http_files.nex#L201)

### `std::http_files::Request`

```nex
pub struct Request
```

[Source `@std/http_files.nex:43`](../lib/http_files.nex#L43)

#### `std::http_files::Request::method`

```nex
method: str
```

[Source `@std/http_files.nex:44`](../lib/http_files.nex#L44)

#### `std::http_files::Request::path`

```nex
path: str
```

[Source `@std/http_files.nex:45`](../lib/http_files.nex#L45)

#### `std::http_files::Request::query`

```nex
query: str
```

[Source `@std/http_files.nex:46`](../lib/http_files.nex#L46)

#### `std::http_files::Request::user`

```nex
user: str
```

[Source `@std/http_files.nex:47`](../lib/http_files.nex#L47)

#### `std::http_files::Request::request_id`

```nex
request_id: str
```

[Source `@std/http_files.nex:48`](../lib/http_files.nex#L48)

#### `std::http_files::Request::content_type`

```nex
content_type: str
```

[Source `@std/http_files.nex:49`](../lib/http_files.nex#L49)

#### `std::http_files::Request::parts`

```nex
parts: list<std::http_files::Part>
```

[Source `@std/http_files.nex:50`](../lib/http_files.nex#L50)

#### `std::http_files::Request::headers`

```nex
headers: list<std::http_files::Field>
```

[Source `@std/http_files.nex:51`](../lib/http_files.nex#L51)

#### `std::http_files::Request::cookies`

```nex
cookies: list<std::http_files::Field>
```

[Source `@std/http_files.nex:52`](../lib/http_files.nex#L52)

#### `std::http_files::Request::fields`

```nex
fields: list<std::http_files::Field>
```

[Source `@std/http_files.nex:53`](../lib/http_files.nex#L53)

#### `std::http_files::Request::csrf`

```nex
csrf: str
```

[Source `@std/http_files.nex:54`](../lib/http_files.nex#L54)

#### `std::http_files::Request::objects`

```nex
objects: list<std::http_files::Object>
```

[Source `@std/http_files.nex:55`](../lib/http_files.nex#L55)

#### `std::http_files::Request::jobs`

```nex
jobs: list<std::http_files::Job>
```

[Source `@std/http_files.nex:56`](../lib/http_files.nex#L56)

#### `std::http_files::Request::event`

```nex
event: std::http_files::Event
```

[Source `@std/http_files.nex:57`](../lib/http_files.nex#L57)

### `std::http_files::Response`

```nex
pub struct Response
```

[Source `@std/http_files.nex:60`](../lib/http_files.nex#L60)

#### `std::http_files::Response::status`

```nex
status: i64
```

[Source `@std/http_files.nex:61`](../lib/http_files.nex#L61)

#### `std::http_files::Response::body`

```nex
body: str
```

[Source `@std/http_files.nex:62`](../lib/http_files.nex#L62)

#### `std::http_files::Response::content_type`

```nex
content_type: str
```

[Source `@std/http_files.nex:63`](../lib/http_files.nex#L63)

#### `std::http_files::Response::action`

```nex
action: i64
```

[Source `@std/http_files.nex:64`](../lib/http_files.nex#L64)

#### `std::http_files::Response::object`

```nex
object: str
```

[Source `@std/http_files.nex:65`](../lib/http_files.nex#L65)

#### `std::http_files::Response::location`

```nex
location: str
```

[Source `@std/http_files.nex:66`](../lib/http_files.nex#L66)

#### `std::http_files::Response::cookies`

```nex
cookies: list<std::http_files::Field>
```

[Source `@std/http_files.nex:67`](../lib/http_files.nex#L67)

#### `std::http_files::Response::data`

```nex
data: bytes
```

[Source `@std/http_files.nex:68`](../lib/http_files.nex#L68)

#### `std::http_files::Response::job_key`

```nex
job_key: str
```

[Source `@std/http_files.nex:69`](../lib/http_files.nex#L69)

### `std::http_files::broadcast`

```nex
pub fn broadcast(topic: str, message: str) -> Response
```

[Source `@std/http_files.nex:131`](../lib/http_files.nex#L131)

### `std::http_files::download`

```nex
pub fn download(id: str, content_type: str) -> Response
```

[Source `@std/http_files.nex:95`](../lib/http_files.nex#L95)

### `std::http_files::download_legacy`

```nex
pub fn download_legacy(name: str, content_type: str) -> Response
```

[Source `@std/http_files.nex:99`](../lib/http_files.nex#L99)

### `std::http_files::download_public`

```nex
pub fn download_public(id: str) -> Response
```

[Source `@std/http_files.nex:167`](../lib/http_files.nex#L167)

### `std::http_files::enqueue`

```nex
pub fn enqueue(name: str, key: str, payload: str) -> Response
```

[Source `@std/http_files.nex:143`](../lib/http_files.nex#L143)

### `std::http_files::field`

```nex
pub fn field(values: list<Field>, name: str) -> str
```

[Source `@std/http_files.nex:72`](../lib/http_files.nex#L72)

### `std::http_files::play_media`

```nex
pub fn play_media(id: str) -> Response
```

[Source `@std/http_files.nex:171`](../lib/http_files.nex#L171)

### `std::http_files::play_public_media`

```nex
pub fn play_public_media(id: str) -> Response
```

[Source `@std/http_files.nex:175`](../lib/http_files.nex#L175)

### `std::http_files::prepare_public_video`

```nex
pub fn prepare_public_video(id: str) -> Response
```

Stream a public MP4 or prepare a reusable browser MP4 from an AVI or MKV on GET.

[Source `@std/http_files.nex:222`](../lib/http_files.nex#L222)

### `std::http_files::public_by_id`

```nex
pub server fn public_by_id(id: str) -> result<PublicObject> !{db}
```

Look up public metadata by ID. Private and missing files both return NOT_FOUND.

[Source `@std/http_files.nex:210`](../lib/http_files.nex#L210)

### `std::http_files::public_by_name`

```nex
pub server fn public_by_name(name: str) -> result<PublicObject> !{db}
```

Match the exact public display name. For duplicates, return the entry with the smallest ID.

[Source `@std/http_files.nex:216`](../lib/http_files.nex#L216)

### `std::http_files::public_catalog`

```nex
pub fn public_catalog() -> Response
```

[Source `@std/http_files.nex:155`](../lib/http_files.nex#L155)

### `std::http_files::public_objects`

```nex
pub server fn public_objects(after: str) -> result<list<PublicObject>> !{db}
```

Read up to 100 public files ordered by ID. Pass the last ID for the next page or "" for the first page.

[Source `@std/http_files.nex:205`](../lib/http_files.nex#L205)

### `std::http_files::public_thumbnail`

```nex
pub fn public_thumbnail(id: str) -> Response
```

Serve a public JPEG or GIF, or prepare a reusable JPEG thumbnail from an AVI, MKV or MP4 on GET.

[Source `@std/http_files.nex:232`](../lib/http_files.nex#L232)

### `std::http_files::publish`

```nex
pub fn publish(body: str, content_type: str) -> Response
```

[Source `@std/http_files.nex:87`](../lib/http_files.nex#L87)

### `std::http_files::publish_and_redirect`

```nex
pub fn publish_and_redirect(location: str) -> Response
```

[Source `@std/http_files.nex:91`](../lib/http_files.nex#L91)

### `std::http_files::publish_public`

```nex
pub fn publish_public(body: str, content_type: str) -> Response
```

[Source `@std/http_files.nex:159`](../lib/http_files.nex#L159)

### `std::http_files::publish_public_and_redirect`

```nex
pub fn publish_public_and_redirect(location: str) -> Response
```

[Source `@std/http_files.nex:163`](../lib/http_files.nex#L163)

### `std::http_files::redirect`

```nex
pub fn redirect(location: str) -> Response
```

[Source `@std/http_files.nex:115`](../lib/http_files.nex#L115)

### `std::http_files::remove`

```nex
pub fn remove(id: str) -> Response
```

[Source `@std/http_files.nex:103`](../lib/http_files.nex#L103)

### `std::http_files::remove_and_redirect`

```nex
pub fn remove_and_redirect(id: str, location: str) -> Response
```

[Source `@std/http_files.nex:107`](../lib/http_files.nex#L107)

### `std::http_files::remove_many`

```nex
pub fn remove_many(ids: list<str>) -> Response
```

[Source `@std/http_files.nex:147`](../lib/http_files.nex#L147)

### `std::http_files::remove_many_and_redirect`

```nex
pub fn remove_many_and_redirect(ids: list<str>, location: str) -> Response
```

[Source `@std/http_files.nex:151`](../lib/http_files.nex#L151)

### `std::http_files::respond`

```nex
pub fn respond(status: i64, body: str, content_type: str) -> Response
```

[Source `@std/http_files.nex:83`](../lib/http_files.nex#L83)

### `std::http_files::respond_bytes`

```nex
pub fn respond_bytes(status: i64, body: bytes, content_type: str) -> Response
```

Return an ordinary HTTP body of up to 1 MiB with the supplied MIME type.

[Source `@std/http_files.nex:227`](../lib/http_files.nex#L227)

### `std::http_files::send_bytes`

```nex
pub fn send_bytes(message: bytes) -> Response
```

[Source `@std/http_files.nex:139`](../lib/http_files.nex#L139)

### `std::http_files::send_text`

```nex
pub fn send_text(message: str) -> Response
```

[Source `@std/http_files.nex:135`](../lib/http_files.nex#L135)

### `std::http_files::set_public`

```nex
pub fn set_public(id: str, visible: bool) -> Response
```

[Source `@std/http_files.nex:187`](../lib/http_files.nex#L187)

### `std::http_files::sign_in`

```nex
pub fn sign_in(location: str) -> Response
```

[Source `@std/http_files.nex:111`](../lib/http_files.nex#L111)

### `std::http_files::subscribe`

```nex
pub fn subscribe(topic: str) -> Response
```

[Source `@std/http_files.nex:127`](../lib/http_files.nex#L127)

### `std::http_files::thumbnail`

```nex
pub fn thumbnail(id: str) -> Response
```

[Source `@std/http_files.nex:119`](../lib/http_files.nex#L119)

### `std::http_files::transcode`

```nex
pub fn transcode(id: str) -> Response
```

[Source `@std/http_files.nex:123`](../lib/http_files.nex#L123)

### `std::http_files::transcode_audio`

```nex
pub fn transcode_audio(id: str) -> Response
```

[Source `@std/http_files.nex:183`](../lib/http_files.nex#L183)

### `std::http_files::transcode_video`

```nex
pub fn transcode_video(id: str) -> Response
```

[Source `@std/http_files.nex:179`](../lib/http_files.nex#L179)

### `std::http_files::with_cookie`

```nex
pub fn with_cookie(response: Response, name: str, value: str) -> Response
```

[Source `@std/http_files.nex:191`](../lib/http_files.nex#L191)

## `std::http_stream`

Import from `std/http_stream.nex`.

### `std::http_stream::Body`

```nex
pub server resource Body
```

[Source `@std/http_stream.nex:4`](../lib/http_stream.nex#L4)

### `std::http_stream::Chunk`

```nex
pub struct Chunk
```

[Source `@std/http_stream.nex:23`](../lib/http_stream.nex#L23)

#### `std::http_stream::Chunk::data`

```nex
data: bytes
```

[Source `@std/http_stream.nex:24`](../lib/http_stream.nex#L24)

#### `std::http_stream::Chunk::done`

```nex
done: bool
```

[Source `@std/http_stream.nex:25`](../lib/http_stream.nex#L25)

### `std::http_stream::Client`

```nex
pub struct Client
```

[Source `@std/http_stream.nex:27`](../lib/http_stream.nex#L27)

#### `std::http_stream::Client::open`

```nex
open: server fn(std::http_stream::Request)->result<std::http_stream::Response>!{ffi,task}
```

[Source `@std/http_stream.nex:28`](../lib/http_stream.nex#L28)

#### `std::http_stream::Client::read`

```nex
read: server fn(std::http_stream::Body,i64)->result<std::http_stream::Chunk>!{ffi,task}
```

[Source `@std/http_stream.nex:29`](../lib/http_stream.nex#L29)

### `std::http_stream::Request`

```nex
pub struct Request
```

[Source `@std/http_stream.nex:5`](../lib/http_stream.nex#L5)

#### `std::http_stream::Request::authority`

```nex
authority: str
```

[Source `@std/http_stream.nex:6`](../lib/http_stream.nex#L6)

#### `std::http_stream::Request::method`

```nex
method: str
```

[Source `@std/http_stream.nex:7`](../lib/http_stream.nex#L7)

#### `std::http_stream::Request::url`

```nex
url: str
```

[Source `@std/http_stream.nex:8`](../lib/http_stream.nex#L8)

#### `std::http_stream::Request::headers`

```nex
headers: list<std::http_client::Header>
```

[Source `@std/http_stream.nex:9`](../lib/http_stream.nex#L9)

#### `std::http_stream::Request::body`

```nex
body: bytes
```

[Source `@std/http_stream.nex:10`](../lib/http_stream.nex#L10)

#### `std::http_stream::Request::total_limit`

```nex
total_limit: i64
```

[Source `@std/http_stream.nex:11`](../lib/http_stream.nex#L11)

#### `std::http_stream::Request::timeout_ms`

```nex
timeout_ms: i64
```

[Source `@std/http_stream.nex:12`](../lib/http_stream.nex#L12)

#### `std::http_stream::Request::redirect_limit`

```nex
redirect_limit: i64
```

[Source `@std/http_stream.nex:13`](../lib/http_stream.nex#L13)

#### `std::http_stream::Request::protocol`

```nex
protocol: str
```

[Source `@std/http_stream.nex:14`](../lib/http_stream.nex#L14)

### `std::http_stream::Response`

```nex
pub struct Response
```

[Source `@std/http_stream.nex:16`](../lib/http_stream.nex#L16)

#### `std::http_stream::Response::status`

```nex
status: i64
```

[Source `@std/http_stream.nex:17`](../lib/http_stream.nex#L17)

#### `std::http_stream::Response::headers`

```nex
headers: list<std::http_client::Header>
```

[Source `@std/http_stream.nex:18`](../lib/http_stream.nex#L18)

#### `std::http_stream::Response::body`

```nex
body: std::http_stream::Body
```

[Source `@std/http_stream.nex:19`](../lib/http_stream.nex#L19)

#### `std::http_stream::Response::protocol`

```nex
protocol: str
```

[Source `@std/http_stream.nex:20`](../lib/http_stream.nex#L20)

#### `std::http_stream::Response::url`

```nex
url: str
```

[Source `@std/http_stream.nex:21`](../lib/http_stream.nex#L21)

### `std::http_stream::client_context`

```nex
pub server fn client_context(open: server fn(Request) -> result<Response> !{task, ffi}, read: server fn(Body, i64) -> result<Chunk> !{task, ffi}) -> Client
```

[Source `@std/http_stream.nex:31`](../lib/http_stream.nex#L31)

### `std::http_stream::close`

```nex
pub server fn close(body: Body) -> bool !{task, ffi}
```

[Source `@std/http_stream.nex:59`](../lib/http_stream.nex#L59)

### `std::http_stream::download`

```nex
pub server fn download(ctx: Client, value: Request, path: str) -> result<i64> !{task, ffi, fs}
```

[Source `@std/http_stream.nex:62`](../lib/http_stream.nex#L62)

### `std::http_stream::get`

```nex
pub server fn get(ctx: Client, authority: str, url: str, total_limit: i64, timeout_ms: i64) -> result<Response> !{task, ffi}
```

[Source `@std/http_stream.nex:47`](../lib/http_stream.nex#L47)

### `std::http_stream::open`

```nex
pub server fn open(ctx: Client, value: Request) -> result<Response> !{task, ffi}
```

[Source `@std/http_stream.nex:43`](../lib/http_stream.nex#L43)

### `std::http_stream::read`

```nex
pub server fn read(ctx: Client, body: Body, maximum: i64) -> result<Chunk> !{task, ffi}
```

[Source `@std/http_stream.nex:50`](../lib/http_stream.nex#L50)

### `std::http_stream::request`

```nex
pub fn request(authority: str, method: str, url: str, body: bytes, total_limit: i64, timeout_ms: i64) -> Request
```

[Source `@std/http_stream.nex:34`](../lib/http_stream.nex#L34)

### `std::http_stream::validate`

```nex
pub fn validate(value: Request) -> result<bool>
```

[Source `@std/http_stream.nex:37`](../lib/http_stream.nex#L37)

## `std::i18n`

Pure, offline translation lookup. Locale and message data belong to the application.

Import from `std/i18n.nex`.

### `std::i18n::Message`

```nex
pub struct Message
```

[Source `@std/i18n.nex:4`](../lib/i18n.nex#L4)

#### `std::i18n::Message::locale`

```nex
locale: str
```

[Source `@std/i18n.nex:5`](../lib/i18n.nex#L5)

#### `std::i18n::Message::key`

```nex
key: str
```

[Source `@std/i18n.nex:6`](../lib/i18n.nex#L6)

#### `std::i18n::Message::value`

```nex
value: str
```

[Source `@std/i18n.nex:7`](../lib/i18n.nex#L7)

### `std::i18n::complete`

```nex
pub fn complete(messages: list<Message>, locales: list<str>, keys: list<str>) -> bool
```

Require one nonempty translation for each key and locale.

[Source `@std/i18n.nex:44`](../lib/i18n.nex#L44)

### `std::i18n::select_locale`

```nex
pub fn select_locale(requested: str, allowed: list<str>, fallback: str) -> result<str>
```

Pick a supported locale without changing the application state.

[Source `@std/i18n.nex:27`](../lib/i18n.nex#L27)

### `std::i18n::translate`

```nex
pub fn translate(messages: list<Message>, locale: str, fallback: str, key: str) -> str
```

Resolve exact locale, then fallback. A missing key remains visible.

[Source `@std/i18n.nex:11`](../lib/i18n.nex#L11)

## `std::insertion_ordered_map`

Import from `std/insertion_ordered_map.nex`.

### `std::insertion_ordered_map::Binding`

```nex
pub struct Binding<K, V>
```

[Source `@std/insertion_ordered_map.nex:9`](../lib/insertion_ordered_map.nex#L9)

#### `std::insertion_ordered_map::Binding::position`

```nex
position: i64
```

[Source `@std/insertion_ordered_map.nex:10`](../lib/insertion_ordered_map.nex#L10)

#### `std::insertion_ordered_map::Binding::entry`

```nex
entry: std::insertion_ordered_map::Entry<$std::insertion_ordered_map::Binding::K,$std::insertion_ordered_map::Binding::V>
```

[Source `@std/insertion_ordered_map.nex:11`](../lib/insertion_ordered_map.nex#L11)

### `std::insertion_ordered_map::Entry`

```nex
pub struct Entry<K, V>
```

[Source `@std/insertion_ordered_map.nex:5`](../lib/insertion_ordered_map.nex#L5)

#### `std::insertion_ordered_map::Entry::key`

```nex
key: $std::insertion_ordered_map::Entry::K
```

[Source `@std/insertion_ordered_map.nex:6`](../lib/insertion_ordered_map.nex#L6)

#### `std::insertion_ordered_map::Entry::value`

```nex
value: $std::insertion_ordered_map::Entry::V
```

[Source `@std/insertion_ordered_map.nex:7`](../lib/insertion_ordered_map.nex#L7)

### `std::insertion_ordered_map::Map`

```nex
pub struct Map<K, V>
```

[Source `@std/insertion_ordered_map.nex:13`](../lib/insertion_ordered_map.nex#L13)

#### `std::insertion_ordered_map::Map::by_key`

```nex
by_key: std::hash_map::Map<$std::insertion_ordered_map::Map::K,std::insertion_ordered_map::Binding<$std::insertion_ordered_map::Map::K,$std::insertion_ordered_map::Map::V>>
```

[Source `@std/insertion_ordered_map.nex:14`](../lib/insertion_ordered_map.nex#L14)

#### `std::insertion_ordered_map::Map::by_position`

```nex
by_position: std::ordered_map::Map<i64,std::insertion_ordered_map::Entry<$std::insertion_ordered_map::Map::K,$std::insertion_ordered_map::Map::V>>
```

[Source `@std/insertion_ordered_map.nex:15`](../lib/insertion_ordered_map.nex#L15)

#### `std::insertion_ordered_map::Map::next_position`

```nex
next_position: i64
```

[Source `@std/insertion_ordered_map.nex:16`](../lib/insertion_ordered_map.nex#L16)

### `std::insertion_ordered_map::empty`

```nex
pub fn empty<K, V>(hash: fn(K) -> i64, equal: fn(K, K) -> bool) -> Map<K, V>
```

[Source `@std/insertion_ordered_map.nex:28`](../lib/insertion_ordered_map.nex#L28)

### `std::insertion_ordered_map::entries`

```nex
pub fn entries<K, V>(map: Map<K, V>) -> list<Entry<K, V>>
```

[Source `@std/insertion_ordered_map.nex:49`](../lib/insertion_ordered_map.nex#L49)

### `std::insertion_ordered_map::get`

```nex
pub fn get<K, V>(map: Map<K, V>, key: K) -> result<V>
```

[Source `@std/insertion_ordered_map.nex:42`](../lib/insertion_ordered_map.nex#L42)

### `std::insertion_ordered_map::has`

```nex
pub fn has<K, V>(map: Map<K, V>, key: K) -> bool
```

[Source `@std/insertion_ordered_map.nex:39`](../lib/insertion_ordered_map.nex#L39)

### `std::insertion_ordered_map::is_empty`

```nex
pub fn is_empty<K, V>(map: Map<K, V>) -> bool
```

[Source `@std/insertion_ordered_map.nex:36`](../lib/insertion_ordered_map.nex#L36)

### `std::insertion_ordered_map::keys`

```nex
pub fn keys<K, V>(map: Map<K, V>) -> list<K>
```

[Source `@std/insertion_ordered_map.nex:52`](../lib/insertion_ordered_map.nex#L52)

### `std::insertion_ordered_map::put`

```nex
pub fn put<K, V>(map: Map<K, V>, key: K, value: V) -> Map<K, V>
```

[Source `@std/insertion_ordered_map.nex:80`](../lib/insertion_ordered_map.nex#L80)

### `std::insertion_ordered_map::remove`

```nex
pub fn remove<K, V>(map: Map<K, V>, key: K) -> Map<K, V>
```

[Source `@std/insertion_ordered_map.nex:93`](../lib/insertion_ordered_map.nex#L93)

### `std::insertion_ordered_map::size`

```nex
pub fn size<K, V>(map: Map<K, V>) -> i64
```

[Source `@std/insertion_ordered_map.nex:33`](../lib/insertion_ordered_map.nex#L33)

### `std::insertion_ordered_map::values`

```nex
pub fn values<K, V>(map: Map<K, V>) -> list<V>
```

[Source `@std/insertion_ordered_map.nex:57`](../lib/insertion_ordered_map.nex#L57)

## `std::integers`

Checked conversion and arithmetic for fixed-width integer values.

Import from `std/integers.nex`.

### `std::integers::U64`

```nex
pub struct U64
```

An unsigned 64-bit value stored as two unsigned 32-bit words.

[Source `@std/integers.nex:17`](../lib/integers.nex#L17)

#### `std::integers::U64::high`

```nex
high: i64
```

[Source `@std/integers.nex:18`](../lib/integers.nex#L18)

#### `std::integers::U64::low`

```nex
low: i64
```

[Source `@std/integers.nex:19`](../lib/integers.nex#L19)

### `std::integers::Width`

```nex
pub enum Width
```

Signed and unsigned integer widths below 64 bits.

[Source `@std/integers.nex:7`](../lib/integers.nex#L7)

#### `std::integers::Width::I8`

```nex
I8()
```

[Source `@std/integers.nex:8`](../lib/integers.nex#L8)

#### `std::integers::Width::I16`

```nex
I16()
```

[Source `@std/integers.nex:9`](../lib/integers.nex#L9)

#### `std::integers::Width::I32`

```nex
I32()
```

[Source `@std/integers.nex:10`](../lib/integers.nex#L10)

#### `std::integers::Width::U8`

```nex
U8()
```

[Source `@std/integers.nex:11`](../lib/integers.nex#L11)

#### `std::integers::Width::U16`

```nex
U16()
```

[Source `@std/integers.nex:12`](../lib/integers.nex#L12)

#### `std::integers::Width::U32`

```nex
U32()
```

[Source `@std/integers.nex:13`](../lib/integers.nex#L13)

### `std::integers::add`

```nex
pub fn add(width: Width, left: i64, right: i64) -> result<i64>
```

Add operands and return a range error if either operand or the result does not fit.

[Source `@std/integers.nex:51`](../lib/integers.nex#L51)

### `std::integers::add_u64`

```nex
pub fn add_u64(left: U64, right: U64) -> result<U64>
```

Add two full-range unsigned 64-bit values, rejecting overflow.

[Source `@std/integers.nex:123`](../lib/integers.nex#L123)

### `std::integers::divide`

```nex
pub fn divide(width: Width, left: i64, right: i64) -> result<i64>
```

Divide toward zero. Division by zero and an out-of-range quotient return errors.

[Source `@std/integers.nex:75`](../lib/integers.nex#L75)

### `std::integers::format_u64`

```nex
pub fn format_u64(value: U64) -> result<str>
```

Format an unsigned 64-bit integer exactly in decimal.

[Source `@std/integers.nex:112`](../lib/integers.nex#L112)

### `std::integers::multiply`

```nex
pub fn multiply(width: Width, left: i64, right: i64) -> result<i64>
```

Multiply operands with range checking, including unsigned 32-bit overflow.

[Source `@std/integers.nex:65`](../lib/integers.nex#L65)

### `std::integers::narrow`

```nex
pub fn narrow(width: Width, value: i64) -> result<i64>
```

Check that a value fits the selected width.

[Source `@std/integers.nex:43`](../lib/integers.nex#L43)

### `std::integers::parse_u64`

```nex
pub fn parse_u64(text: str) -> result<U64>
```

Parse the entire unsigned 64-bit decimal range.

[Source `@std/integers.nex:92`](../lib/integers.nex#L92)

### `std::integers::subtract`

```nex
pub fn subtract(width: Width, left: i64, right: i64) -> result<i64>
```

Subtract operands with range checking.

[Source `@std/integers.nex:58`](../lib/integers.nex#L58)

### `std::integers::subtract_u64`

```nex
pub fn subtract_u64(left: U64, right: U64) -> result<U64>
```

Subtract two full-range unsigned 64-bit values, rejecting underflow.

[Source `@std/integers.nex:131`](../lib/integers.nex#L131)

### `std::integers::u64`

```nex
pub fn u64(high: i64, low: i64) -> result<U64>
```

Construct an unsigned 64-bit value from its two words.

[Source `@std/integers.nex:85`](../lib/integers.nex#L85)

## `std::java_int`

Import from `std/java_int.nex`.

### `std::java_int::ArithmeticError`

```nex
pub struct ArithmeticError
```

[Source `@std/java_int.nex:8`](../lib/java_int.nex#L8)

#### `std::java_int::ArithmeticError::operation`

```nex
operation: str
```

[Source `@std/java_int.nex:9`](../lib/java_int.nex#L9)

### `std::java_int::Int32`

```nex
pub struct Int32
```

[Source `@std/java_int.nex:5`](../lib/java_int.nex#L5)

#### `std::java_int::Int32::value`

```nex
value: i64
```

[Source `@std/java_int.nex:6`](../lib/java_int.nex#L6)

### `std::java_int::add`

```nex
pub fn add(left: Int32, right: Int32) -> Int32
```

[Source `@std/java_int.nex:29`](../lib/java_int.nex#L29)

### `std::java_int::bit_and`

```nex
pub fn bit_and(left: Int32, right: Int32) -> Int32
```

[Source `@std/java_int.nex:93`](../lib/java_int.nex#L93)

### `std::java_int::bit_not`

```nex
pub fn bit_not(value: Int32) -> Int32
```

[Source `@std/java_int.nex:102`](../lib/java_int.nex#L102)

### `std::java_int::bit_or`

```nex
pub fn bit_or(left: Int32, right: Int32) -> Int32
```

[Source `@std/java_int.nex:96`](../lib/java_int.nex#L96)

### `std::java_int::bit_xor`

```nex
pub fn bit_xor(left: Int32, right: Int32) -> Int32
```

[Source `@std/java_int.nex:99`](../lib/java_int.nex#L99)

### `std::java_int::divide`

```nex
pub fn divide(left: Int32, right: Int32) -> Int32 !{throw}
```

[Source `@std/java_int.nex:41`](../lib/java_int.nex#L41)

### `std::java_int::from_i64`

```nex
pub fn from_i64(value: i64) -> Int32
```

[Source `@std/java_int.nex:16`](../lib/java_int.nex#L16)

### `std::java_int::multiply`

```nex
pub fn multiply(left: Int32, right: Int32) -> Int32
```

[Source `@std/java_int.nex:35`](../lib/java_int.nex#L35)

### `std::java_int::narrow_byte`

```nex
pub fn narrow_byte(value: Int32) -> Int32
```

[Source `@std/java_int.nex:132`](../lib/java_int.nex#L132)

### `std::java_int::narrow_char`

```nex
pub fn narrow_char(value: Int32) -> Int32
```

[Source `@std/java_int.nex:146`](../lib/java_int.nex#L146)

### `std::java_int::narrow_short`

```nex
pub fn narrow_short(value: Int32) -> Int32
```

[Source `@std/java_int.nex:139`](../lib/java_int.nex#L139)

### `std::java_int::negate`

```nex
pub fn negate(value: Int32) -> Int32
```

[Source `@std/java_int.nex:38`](../lib/java_int.nex#L38)

### `std::java_int::remainder`

```nex
pub fn remainder(left: Int32, right: Int32) -> Int32 !{throw}
```

[Source `@std/java_int.nex:49`](../lib/java_int.nex#L49)

### `std::java_int::shift_left`

```nex
pub fn shift_left(value: Int32, distance: i64) -> Int32
```

[Source `@std/java_int.nex:117`](../lib/java_int.nex#L117)

### `std::java_int::shift_right`

```nex
pub fn shift_right(value: Int32, distance: i64) -> Int32
```

[Source `@std/java_int.nex:120`](../lib/java_int.nex#L120)

### `std::java_int::subtract`

```nex
pub fn subtract(left: Int32, right: Int32) -> Int32
```

[Source `@std/java_int.nex:32`](../lib/java_int.nex#L32)

### `std::java_int::to_i64`

```nex
pub fn to_i64(value: Int32) -> i64
```

[Source `@std/java_int.nex:26`](../lib/java_int.nex#L26)

### `std::java_int::unsigned_shift_right`

```nex
pub fn unsigned_shift_right(value: Int32, distance: i64) -> Int32
```

[Source `@std/java_int.nex:129`](../lib/java_int.nex#L129)

## `std::java_long`

Import from `std/java_long.nex`.

### `std::java_long::ArithmeticError`

```nex
pub struct ArithmeticError
```

[Source `@std/java_long.nex:8`](../lib/java_long.nex#L8)

#### `std::java_long::ArithmeticError::operation`

```nex
operation: str
```

[Source `@std/java_long.nex:9`](../lib/java_long.nex#L9)

### `std::java_long::Int64`

```nex
pub struct Int64
```

[Source `@std/java_long.nex:5`](../lib/java_long.nex#L5)

#### `std::java_long::Int64::value`

```nex
value: i64
```

[Source `@std/java_long.nex:6`](../lib/java_long.nex#L6)

### `std::java_long::add`

```nex
pub fn add(left: Int64, right: Int64) -> Int64
```

[Source `@std/java_long.nex:34`](../lib/java_long.nex#L34)

### `std::java_long::bit_and`

```nex
pub fn bit_and(left: Int64, right: Int64) -> Int64
```

[Source `@std/java_long.nex:116`](../lib/java_long.nex#L116)

### `std::java_long::bit_not`

```nex
pub fn bit_not(value: Int64) -> Int64
```

[Source `@std/java_long.nex:125`](../lib/java_long.nex#L125)

### `std::java_long::bit_or`

```nex
pub fn bit_or(left: Int64, right: Int64) -> Int64
```

[Source `@std/java_long.nex:119`](../lib/java_long.nex#L119)

### `std::java_long::bit_xor`

```nex
pub fn bit_xor(left: Int64, right: Int64) -> Int64
```

[Source `@std/java_long.nex:122`](../lib/java_long.nex#L122)

### `std::java_long::compare`

```nex
pub fn compare(left: Int64, right: Int64) -> i64
```

[Source `@std/java_long.nex:171`](../lib/java_long.nex#L171)

### `std::java_long::divide`

```nex
pub fn divide(left: Int64, right: Int64) -> Int64 !{throw}
```

[Source `@std/java_long.nex:98`](../lib/java_long.nex#L98)

### `std::java_long::from_i64`

```nex
pub fn from_i64(value: i64) -> Int64
```

[Source `@std/java_long.nex:12`](../lib/java_long.nex#L12)

### `std::java_long::from_int`

```nex
pub fn from_int(value: ints::Int32) -> Int64
```

[Source `@std/java_long.nex:18`](../lib/java_long.nex#L18)

### `std::java_long::multiply`

```nex
pub fn multiply(left: Int64, right: Int64) -> Int64
```

[Source `@std/java_long.nex:83`](../lib/java_long.nex#L83)

### `std::java_long::narrow_byte`

```nex
pub fn narrow_byte(value: Int64) -> ints::Int32
```

[Source `@std/java_long.nex:24`](../lib/java_long.nex#L24)

### `std::java_long::narrow_char`

```nex
pub fn narrow_char(value: Int64) -> ints::Int32
```

[Source `@std/java_long.nex:30`](../lib/java_long.nex#L30)

### `std::java_long::narrow_int`

```nex
pub fn narrow_int(value: Int64) -> ints::Int32
```

[Source `@std/java_long.nex:21`](../lib/java_long.nex#L21)

### `std::java_long::narrow_short`

```nex
pub fn narrow_short(value: Int64) -> ints::Int32
```

[Source `@std/java_long.nex:27`](../lib/java_long.nex#L27)

### `std::java_long::negate`

```nex
pub fn negate(value: Int64) -> Int64
```

[Source `@std/java_long.nex:45`](../lib/java_long.nex#L45)

### `std::java_long::remainder`

```nex
pub fn remainder(left: Int64, right: Int64) -> Int64 !{throw}
```

[Source `@std/java_long.nex:107`](../lib/java_long.nex#L107)

### `std::java_long::shift_left`

```nex
pub fn shift_left(value: Int64, amount: i64) -> Int64
```

[Source `@std/java_long.nex:135`](../lib/java_long.nex#L135)

### `std::java_long::shift_right`

```nex
pub fn shift_right(value: Int64, amount: i64) -> Int64
```

[Source `@std/java_long.nex:147`](../lib/java_long.nex#L147)

### `std::java_long::subtract`

```nex
pub fn subtract(left: Int64, right: Int64) -> Int64
```

[Source `@std/java_long.nex:51`](../lib/java_long.nex#L51)

### `std::java_long::to_i64`

```nex
pub fn to_i64(value: Int64) -> i64
```

[Source `@std/java_long.nex:15`](../lib/java_long.nex#L15)

### `std::java_long::unsigned_shift_right`

```nex
pub fn unsigned_shift_right(value: Int64, amount: i64) -> Int64
```

[Source `@std/java_long.nex:159`](../lib/java_long.nex#L159)

## `std::json`

External JSON for service and file boundaries. NEX wire encoding is unchanged.

Import from `std/json.nex`.

### `std::json::Format`

```nex
pub struct Format
```

Formatting options for an untyped JSON document. Separators contain a comma or colon and JSON whitespace.

[Source `@std/json.nex:45`](../lib/json.nex#L45)

#### `std::json::Format::sort_keys`

```nex
sort_keys: bool
```

[Source `@std/json.nex:46`](../lib/json.nex#L46)

#### `std::json::Format::ensure_ascii`

```nex
ensure_ascii: bool
```

[Source `@std/json.nex:47`](../lib/json.nex#L47)

#### `std::json::Format::item_separator`

```nex
item_separator: str
```

[Source `@std/json.nex:48`](../lib/json.nex#L48)

#### `std::json::Format::key_separator`

```nex
key_separator: str
```

[Source `@std/json.nex:49`](../lib/json.nex#L49)

### `std::json::decode`

```nex
pub server fn decode<T: wire>(text: str) -> result<T>
```

Read a typed projection. Unknown record fields are ignored, missing Option fields are None.

[Source `@std/json.nex:5`](../lib/json.nex#L5)

### `std::json::decode_bytes`

```nex
pub server fn decode_bytes<T: wire>(data: bytes) -> result<T>
```

Parse directly from the UTF-8 input buffer.

[Source `@std/json.nex:10`](../lib/json.nex#L10)

### `std::json::dumps`

```nex
pub server fn dumps(text: str, options: Format) -> result<str>
```

Serialize an external document recursively without changing the typed wire protocol.

[Source `@std/json.nex:53`](../lib/json.nex#L53)

### `std::json::dumps_bytes`

```nex
pub server fn dumps_bytes(data: bytes, options: Format) -> result<str>
```

Parse UTF-8 bytes and serialize the document with the same options as dumps.

[Source `@std/json.nex:58`](../lib/json.nex#L58)

### `std::json::encode`

```nex
pub server fn encode<T: wire>(value: T) -> result<str>
```

Emit JSON numbers for integers and null or the contained value for Option.

[Source `@std/json.nex:15`](../lib/json.nex#L15)

### `std::json::get`

```nex
pub server fn get<T: wire>(text: str, pointer: str) -> result<T>
```

Read a typed value at a pointer.

[Source `@std/json.nex:35`](../lib/json.nex#L35)

### `std::json::get_or`

```nex
pub server fn get_or<T: wire>(text: str, pointer: str, fallback: T) -> result<T>
```

Use the supplied default only for absent paths or explicit null.

[Source `@std/json.nex:40`](../lib/json.nex#L40)

### `std::json::keys`

```nex
pub server fn keys(text: str, pointer: str) -> result<list<str>>
```

List object keys at a pointer.

[Source `@std/json.nex:30`](../lib/json.nex#L30)

### `std::json::kind`

```nex
pub server fn kind(text: str, pointer: str) -> result<str>
```

Inspect the JSON kind at a pointer without a schema.

[Source `@std/json.nex:25`](../lib/json.nex#L25)

### `std::json::select`

```nex
pub server fn select(text: str, pointer: str) -> result<str>
```

Select JSON by RFC 6901 pointer. An empty pointer selects the entire document.

[Source `@std/json.nex:20`](../lib/json.nex#L20)

## `std::lifo`

Import from `std/lifo.nex`.

### `std::lifo::Node`

```nex
pub struct Node<T>
```

[Source `@std/lifo.nex:5`](../lib/lifo.nex#L5)

#### `std::lifo::Node::value`

```nex
value: $std::lifo::Node::T
```

[Source `@std/lifo.nex:6`](../lib/lifo.nex#L6)

#### `std::lifo::Node::next`

```nex
next: list<std::lifo::Node<$std::lifo::Node::T>>
```

[Source `@std/lifo.nex:7`](../lib/lifo.nex#L7)

#### `std::lifo::Node::count`

```nex
count: i64
```

[Source `@std/lifo.nex:8`](../lib/lifo.nex#L8)

### `std::lifo::Popped`

```nex
pub struct Popped<T>
```

[Source `@std/lifo.nex:13`](../lib/lifo.nex#L13)

#### `std::lifo::Popped::stack`

```nex
stack: std::lifo::Stack<$std::lifo::Popped::T>
```

[Source `@std/lifo.nex:14`](../lib/lifo.nex#L14)

#### `std::lifo::Popped::value`

```nex
value: $std::lifo::Popped::T
```

[Source `@std/lifo.nex:15`](../lib/lifo.nex#L15)

### `std::lifo::Stack`

```nex
pub struct Stack<T>
```

[Source `@std/lifo.nex:10`](../lib/lifo.nex#L10)

#### `std::lifo::Stack::root`

```nex
root: list<std::lifo::Node<$std::lifo::Stack::T>>
```

[Source `@std/lifo.nex:11`](../lib/lifo.nex#L11)

### `std::lifo::empty`

```nex
pub fn empty<T>() -> Stack<T>
```

[Source `@std/lifo.nex:17`](../lib/lifo.nex#L17)

### `std::lifo::is_empty`

```nex
pub fn is_empty<T>(stack: Stack<T>) -> bool
```

[Source `@std/lifo.nex:26`](../lib/lifo.nex#L26)

### `std::lifo::items`

```nex
pub fn items<T>(stack: Stack<T>) -> list<T>
```

[Source `@std/lifo.nex:45`](../lib/lifo.nex#L45)

### `std::lifo::peek`

```nex
pub fn peek<T>(stack: Stack<T>) -> result<T>
```

[Source `@std/lifo.nex:32`](../lib/lifo.nex#L32)

### `std::lifo::pop`

```nex
pub fn pop<T>(stack: Stack<T>) -> result<Popped<T>>
```

[Source `@std/lifo.nex:38`](../lib/lifo.nex#L38)

### `std::lifo::push_value`

```nex
pub fn push_value<T>(stack: Stack<T>, value: T) -> Stack<T>
```

[Source `@std/lifo.nex:29`](../lib/lifo.nex#L29)

### `std::lifo::size`

```nex
pub fn size<T>(stack: Stack<T>) -> i64
```

[Source `@std/lifo.nex:20`](../lib/lifo.nex#L20)

### `std::lifo::validate`

```nex
pub fn validate<T>(stack: Stack<T>) -> bool
```

[Source `@std/lifo.nex:54`](../lib/lifo.nex#L54)

## `std::lists`

Import from `std/list.nex`.

### `std::lists::all`

```nex
pub fn all<T>(values: list<T>, predicate: fn(T) -> bool !{? E}) -> bool !{? E}
```

[Source `@std/list.nex:35`](../lib/list.nex#L35)

### `std::lists::any`

```nex
pub fn any<T>(values: list<T>, predicate: fn(T) -> bool !{? E}) -> bool !{? E}
```

[Source `@std/list.nex:25`](../lib/list.nex#L25)

### `std::lists::filter`

```nex
pub fn filter<T>(values: list<T>, predicate: fn(T) -> bool !{? E}) -> list<T> !{? E}
```

[Source `@std/list.nex:10`](../lib/list.nex#L10)

### `std::lists::find_index`

```nex
pub fn find_index<T>(values: list<T>, predicate: fn(T) -> bool !{? E}) -> i64 !{? E}
```

[Source `@std/list.nex:45`](../lib/list.nex#L45)

### `std::lists::fold`

```nex
pub fn fold<T, U>(values: list<T>, initial: U, combine: fn(U, T) -> U !{? E}) -> U !{? E}
```

[Source `@std/list.nex:16`](../lib/list.nex#L16)

### `std::lists::generate`

```nex
pub fn generate<T>(count: i64, make: fn(i64) -> T !{? E}) -> list<T> !{? E}
```

[Source `@std/list.nex:4`](../lib/list.nex#L4)

### `std::lists::map`

```nex
pub fn map<T, U>(values: list<T>, transform: fn(T) -> U !{? E}) -> list<U> !{? E}
```

[Source `@std/list.nex:7`](../lib/list.nex#L7)

### `std::lists::reverse`

```nex
pub fn reverse<T>(values: list<T>) -> list<T>
```

[Source `@std/list.nex:56`](../lib/list.nex#L56)

### `std::lists::sort`

```nex
pub fn sort<T: ordered>(values: list<T>) -> list<T>
```

[Source `@std/list.nex:111`](../lib/list.nex#L111)

### `std::lists::sort_by`

```nex
pub fn sort_by<T>(values: list<T>, less: fn(T, T) -> bool !{? E}) -> list<T> !{? E}
```

[Source `@std/list.nex:105`](../lib/list.nex#L105)

## `std::log`

Structured logging as UTC-stamped JSON records.

Import from `std/log.nex`.

### `std::log::Event`

```nex
pub struct Event
```

A timestamp, severity label, message and fields.

[Source `@std/log.nex:19`](../lib/log.nex#L19)

#### `std::log::Event::timestamp`

```nex
timestamp: str
```

[Source `@std/log.nex:20`](../lib/log.nex#L20)

#### `std::log::Event::level`

```nex
level: str
```

[Source `@std/log.nex:21`](../lib/log.nex#L21)

#### `std::log::Event::message`

```nex
message: str
```

[Source `@std/log.nex:22`](../lib/log.nex#L22)

#### `std::log::Event::fields`

```nex
fields: list<std::log::Field>
```

[Source `@std/log.nex:23`](../lib/log.nex#L23)

### `std::log::Field`

```nex
pub struct Field
```

A named text field attached to an event.

[Source `@std/log.nex:14`](../lib/log.nex#L14)

#### `std::log::Field::name`

```nex
name: str
```

[Source `@std/log.nex:15`](../lib/log.nex#L15)

#### `std::log::Field::value`

```nex
value: str
```

[Source `@std/log.nex:16`](../lib/log.nex#L16)

### `std::log::Level`

```nex
pub enum Level
```

The severity of an event.

[Source `@std/log.nex:7`](../lib/log.nex#L7)

#### `std::log::Level::Debug`

```nex
Debug()
```

[Source `@std/log.nex:8`](../lib/log.nex#L8)

#### `std::log::Level::Info`

```nex
Info()
```

[Source `@std/log.nex:9`](../lib/log.nex#L9)

#### `std::log::Level::Warning`

```nex
Warning()
```

[Source `@std/log.nex:10`](../lib/log.nex#L10)

#### `std::log::Level::Error`

```nex
Error()
```

[Source `@std/log.nex:11`](../lib/log.nex#L11)

### `std::log::event`

```nex
pub fn event(at: time::Instant, level: Level, message: str, fields: list<Field>) -> result<Event>
```

Build a structured event from an explicit timestamp.

[Source `@std/log.nex:27`](../lib/log.nex#L27)

### `std::log::json`

```nex
pub fn json(value: Event) -> str
```

Encode an event as JSON using the typed wire format.

[Source `@std/log.nex:38`](../lib/log.nex#L38)

### `std::log::write`

```nex
pub fn write(level: Level, message: str, fields: list<Field>) -> result<bool> !{io}
```

Sample the current UTC time and print one JSON event to standard output.

[Source `@std/log.nex:43`](../lib/log.nex#L43)

## `std::map`

Import from `std/map.nex`.

### `std::map::Entry`

```nex
pub struct Entry<K, V>
```

[Source `@std/map.nex:5`](../lib/map.nex#L5)

#### `std::map::Entry::key`

```nex
key: $std::map::Entry::K
```

[Source `@std/map.nex:6`](../lib/map.nex#L6)

#### `std::map::Entry::value`

```nex
value: $std::map::Entry::V
```

[Source `@std/map.nex:7`](../lib/map.nex#L7)

### `std::map::Map`

```nex
pub struct Map<K, V>
```

[Source `@std/map.nex:9`](../lib/map.nex#L9)

#### `std::map::Map::entries`

```nex
entries: list<std::map::Entry<$std::map::Map::K,$std::map::Map::V>>
```

[Source `@std/map.nex:10`](../lib/map.nex#L10)

### `std::map::empty`

```nex
pub fn empty<K, V>() -> Map<K, V>
```

[Source `@std/map.nex:13`](../lib/map.nex#L13)

### `std::map::get`

```nex
pub fn get<K, V>(map: Map<K, V>, key: K) -> result<V>
```

[Source `@std/map.nex:40`](../lib/map.nex#L40)

### `std::map::has`

```nex
pub fn has<K, V>(map: Map<K, V>, key: K) -> bool
```

[Source `@std/map.nex:52`](../lib/map.nex#L52)

### `std::map::keys`

```nex
pub fn keys<K, V>(map: Map<K, V>) -> list<K>
```

[Source `@std/map.nex:56`](../lib/map.nex#L56)

### `std::map::put`

```nex
pub fn put<K, V>(map: Map<K, V>, key: K, value: V) -> Map<K, V>
```

[Source `@std/map.nex:17`](../lib/map.nex#L17)

### `std::map::remove`

```nex
pub fn remove<K, V>(map: Map<K, V>, key: K) -> Map<K, V>
```

[Source `@std/map.nex:30`](../lib/map.nex#L30)

### `std::map::size`

```nex
pub fn size<K, V>(map: Map<K, V>) -> i64
```

[Source `@std/map.nex:68`](../lib/map.nex#L68)

### `std::map::values`

```nex
pub fn values<K, V>(map: Map<K, V>) -> list<V>
```

[Source `@std/map.nex:62`](../lib/map.nex#L62)

## `std::mapped`

Direct read-only file mappings on the server.

Import from `std/mapped.nex`.

### `std::mapped::region`

```nex
pub server fn region(path: str, offset: i64, count: i64) -> result<bytes> !{fs}
```

Map exactly count bytes starting at offset in an immutable regular file.
The byte view owns the mapping. Offset need not be page-aligned.
A single window is limited to 1 MiB. There is no snapshot fallback.

[Source `@std/mapped.nex:7`](../lib/mapped.nex#L7)

## `std::math`

Import from `std/math.nex`.

### `std::math::abs`

```nex
pub fn abs(value: i64) -> i64
```

[Source `@std/math.nex:22`](../lib/math.nex#L22)

### `std::math::ceil_div`

```nex
pub fn ceil_div(value: i64, divisor: i64) -> i64
```

[Source `@std/math.nex:45`](../lib/math.nex#L45)

### `std::math::clamp`

```nex
pub fn clamp(value: i64, lower: i64, upper: i64) -> i64
```

[Source `@std/math.nex:17`](../lib/math.nex#L17)

### `std::math::floor_div`

```nex
pub fn floor_div(value: i64, divisor: i64) -> i64
```

[Source `@std/math.nex:38`](../lib/math.nex#L38)

### `std::math::gcd`

```nex
pub fn gcd(a: i64, b: i64) -> result<i64>
```

[Source `@std/math.nex:68`](../lib/math.nex#L68)

### `std::math::lcm`

```nex
pub fn lcm(a: i64, b: i64) -> result<i64>
```

[Source `@std/math.nex:91`](../lib/math.nex#L91)

### `std::math::max`

```nex
pub fn max(a: i64, b: i64) -> i64
```

[Source `@std/math.nex:10`](../lib/math.nex#L10)

### `std::math::min`

```nex
pub fn min(a: i64, b: i64) -> i64
```

[Source `@std/math.nex:3`](../lib/math.nex#L3)

### `std::math::pow_i64`

```nex
pub fn pow_i64(base: i64, exponent: i64) -> i64
```

[Source `@std/math.nex:52`](../lib/math.nex#L52)

### `std::math::sign`

```nex
pub fn sign(value: i64) -> i64
```

[Source `@std/math.nex:29`](../lib/math.nex#L29)

## `std::matrix`

Checked arbitrary-rank views over dense CPU storage. All offsets count elements.

Import from `std/matrix.nex`.

### `std::matrix::View`

```nex
pub struct View
```

Immutable view. The backing bytes remain live while any view references them.

[Source `@std/matrix.nex:7`](../lib/matrix.nex#L7)

#### `std::matrix::View::data`

```nex
data: bytes
```

[Source `@std/matrix.nex:8`](../lib/matrix.nex#L8)

#### `std::matrix::View::width`

```nex
width: i64
```

[Source `@std/matrix.nex:9`](../lib/matrix.nex#L9)

#### `std::matrix::View::origin`

```nex
origin: i64
```

[Source `@std/matrix.nex:10`](../lib/matrix.nex#L10)

#### `std::matrix::View::shape`

```nex
shape: list<i64>
```

[Source `@std/matrix.nex:11`](../lib/matrix.nex#L11)

#### `std::matrix::View::strides`

```nex
strides: list<i64>
```

[Source `@std/matrix.nex:12`](../lib/matrix.nex#L12)

### `std::matrix::f32_at`

```nex
pub fn f32_at(v: View, indices: list<i64>) -> result<f64>
```

Read a finite little-endian binary32 element.

[Source `@std/matrix.nex:106`](../lib/matrix.nex#L106)

### `std::matrix::i32_at`

```nex
pub fn i32_at(v: View, indices: list<i64>) -> result<i64>
```

Read a little-endian i32.

[Source `@std/matrix.nex:97`](../lib/matrix.nex#L97)

### `std::matrix::narrow`

```nex
pub fn narrow(v: View, axis: i64, start: i64, length: i64) -> result<View>
```

Borrow a section of one dimension.

[Source `@std/matrix.nex:71`](../lib/matrix.nex#L71)

### `std::matrix::offset`

```nex
pub fn offset(v: View, indices: list<i64>) -> result<i64>
```

Return an absolute element position. Also validates manually constructed records.

[Source `@std/matrix.nex:49`](../lib/matrix.nex#L49)

### `std::matrix::sum_i32`

```nex
pub fn sum_i32(v: View) -> result<i64>
```

Reduce a two-dimensional i32 view with contiguous columns and optional row padding.

[Source `@std/matrix.nex:115`](../lib/matrix.nex#L115)

### `std::matrix::transpose`

```nex
pub fn transpose(v: View, a: i64, b: i64) -> result<View>
```

Swap axes without moving elements.

[Source `@std/matrix.nex:87`](../lib/matrix.nex#L87)

### `std::matrix::view`

```nex
pub fn view(data: bytes, width: i64, origin: i64, shape: list<i64>, strides: list<i64>) -> result<View>
```

Construct a strided view. Zero strides broadcast the corresponding dimension.

[Source `@std/matrix.nex:16`](../lib/matrix.nex#L16)

## `std::mobile`

Import from `std/mobile.nex`.

### `std::mobile::Compute`

```nex
pub struct Compute
```

[Source `@std/mobile.nex:29`](../lib/mobile.nex#L29)

#### `std::mobile::Compute::backend`

```nex
backend: str
```

[Source `@std/mobile.nex:30`](../lib/mobile.nex#L30)

#### `std::mobile::Compute::renderer`

```nex
renderer: str
```

[Source `@std/mobile.nex:31`](../lib/mobile.nex#L31)

#### `std::mobile::Compute::values`

```nex
values: list<f64>
```

[Source `@std/mobile.nex:32`](../lib/mobile.nex#L32)

### `std::mobile::Contact`

```nex
pub struct Contact
```

[Source `@std/mobile.nex:38`](../lib/mobile.nex#L38)

#### `std::mobile::Contact::name`

```nex
name: str
```

[Source `@std/mobile.nex:39`](../lib/mobile.nex#L39)

#### `std::mobile::Contact::phone`

```nex
phone: str
```

[Source `@std/mobile.nex:40`](../lib/mobile.nex#L40)

### `std::mobile::Device`

```nex
pub struct Device
```

[Source `@std/mobile.nex:16`](../lib/mobile.nex#L16)

#### `std::mobile::Device::platform`

```nex
platform: str
```

[Source `@std/mobile.nex:17`](../lib/mobile.nex#L17)

#### `std::mobile::Device::brand`

```nex
brand: str
```

[Source `@std/mobile.nex:18`](../lib/mobile.nex#L18)

#### `std::mobile::Device::model`

```nex
model: str
```

[Source `@std/mobile.nex:19`](../lib/mobile.nex#L19)

#### `std::mobile::Device::version`

```nex
version: str
```

[Source `@std/mobile.nex:20`](../lib/mobile.nex#L20)

#### `std::mobile::Device::battery`

```nex
battery: f64
```

[Source `@std/mobile.nex:21`](../lib/mobile.nex#L21)

#### `std::mobile::Device::online`

```nex
online: bool
```

[Source `@std/mobile.nex:22`](../lib/mobile.nex#L22)

### `std::mobile::Envelope`

```nex
pub struct Envelope
```

[Source `@std/mobile.nex:46`](../lib/mobile.nex#L46)

#### `std::mobile::Envelope::id`

```nex
id: str
```

[Source `@std/mobile.nex:47`](../lib/mobile.nex#L47)

#### `std::mobile::Envelope::code`

```nex
code: str
```

[Source `@std/mobile.nex:48`](../lib/mobile.nex#L48)

#### `std::mobile::Envelope::data`

```nex
data: str
```

[Source `@std/mobile.nex:49`](../lib/mobile.nex#L49)

### `std::mobile::Media`

```nex
pub struct Media
```

[Source `@std/mobile.nex:12`](../lib/mobile.nex#L12)

#### `std::mobile::Media::handle`

```nex
handle: str
```

[Source `@std/mobile.nex:13`](../lib/mobile.nex#L13)

#### `std::mobile::Media::mime`

```nex
mime: str
```

[Source `@std/mobile.nex:14`](../lib/mobile.nex#L14)

### `std::mobile::Notice`

```nex
pub struct Notice
```

[Source `@std/mobile.nex:42`](../lib/mobile.nex#L42)

#### `std::mobile::Notice::title`

```nex
title: str
```

[Source `@std/mobile.nex:43`](../lib/mobile.nex#L43)

#### `std::mobile::Notice::body`

```nex
body: str
```

[Source `@std/mobile.nex:44`](../lib/mobile.nex#L44)

### `std::mobile::Peripheral`

```nex
pub struct Peripheral
```

[Source `@std/mobile.nex:34`](../lib/mobile.nex#L34)

#### `std::mobile::Peripheral::id`

```nex
id: str
```

[Source `@std/mobile.nex:35`](../lib/mobile.nex#L35)

#### `std::mobile::Peripheral::name`

```nex
name: str
```

[Source `@std/mobile.nex:36`](../lib/mobile.nex#L36)

### `std::mobile::Position`

```nex
pub struct Position
```

[Source `@std/mobile.nex:7`](../lib/mobile.nex#L7)

#### `std::mobile::Position::latitude`

```nex
latitude: f64
```

[Source `@std/mobile.nex:8`](../lib/mobile.nex#L8)

#### `std::mobile::Position::longitude`

```nex
longitude: f64
```

[Source `@std/mobile.nex:9`](../lib/mobile.nex#L9)

#### `std::mobile::Position::accuracy`

```nex
accuracy: f64
```

[Source `@std/mobile.nex:10`](../lib/mobile.nex#L10)

### `std::mobile::Vector`

```nex
pub struct Vector
```

[Source `@std/mobile.nex:24`](../lib/mobile.nex#L24)

#### `std::mobile::Vector::x`

```nex
x: f64
```

[Source `@std/mobile.nex:25`](../lib/mobile.nex#L25)

#### `std::mobile::Vector::y`

```nex
y: f64
```

[Source `@std/mobile.nex:26`](../lib/mobile.nex#L26)

#### `std::mobile::Vector::z`

```nex
z: f64
```

[Source `@std/mobile.nex:27`](../lib/mobile.nex#L27)

### `std::mobile::acceleration`

```nex
pub fn acceleration(id: str) -> net::Command
```

[Source `@std/mobile.nex:180`](../lib/mobile.nex#L180)

### `std::mobile::authenticate`

```nex
pub fn authenticate(id: str, reason: str) -> net::Command
```

[Source `@std/mobile.nex:168`](../lib/mobile.nex#L168)

### `std::mobile::background`

```nex
pub fn background(id: str, delay_seconds: i64) -> net::Command
```

[Source `@std/mobile.nex:150`](../lib/mobile.nex#L150)

### `std::mobile::ble_read`

```nex
pub fn ble_read(id: str, device_id: str, service: str, characteristic: str) -> net::Command
```

Read one GATT characteristic. The byte payload is represented as Base64.

[Source `@std/mobile.nex:239`](../lib/mobile.nex#L239)

### `std::mobile::ble_scan`

```nex
pub fn ble_scan(id: str) -> net::Command
```

[Source `@std/mobile.nex:159`](../lib/mobile.nex#L159)

### `std::mobile::ble_write`

```nex
pub fn ble_write(id: str, device_id: str, service: str, characteristic: str, payload: str) -> net::Command
```

Write one acknowledged GATT value. Use a device returned by ble_scan.

[Source `@std/mobile.nex:244`](../lib/mobile.nex#L244)

### `std::mobile::bluetooth`

```nex
pub fn bluetooth(id: str) -> net::Command
```

[Source `@std/mobile.nex:156`](../lib/mobile.nex#L156)

### `std::mobile::calendar`

```nex
pub fn calendar(id: str, title: str, start_ms: i64, end_ms: i64) -> net::Command
```

[Source `@std/mobile.nex:195`](../lib/mobile.nex#L195)

### `std::mobile::cancel`

```nex
pub fn cancel(id: str) -> net::Command
```

[Source `@std/mobile.nex:94`](../lib/mobile.nex#L94)

### `std::mobile::compass`

```nex
pub fn compass(id: str) -> net::Command
```

[Source `@std/mobile.nex:186`](../lib/mobile.nex#L186)

### `std::mobile::completed`

```nex
pub fn completed(id: str, task_id: str) -> net::Command
```

[Source `@std/mobile.nex:153`](../lib/mobile.nex#L153)

### `std::mobile::contact`

```nex
pub fn contact(id: str) -> net::Command
```

[Source `@std/mobile.nex:192`](../lib/mobile.nex#L192)

### `std::mobile::device`

```nex
pub fn device(id: str) -> net::Command
```

Query host device metadata, battery fraction (-1 when unknown) and connectivity.

[Source `@std/mobile.nex:98`](../lib/mobile.nex#L98)

### `std::mobile::gallery`

```nex
pub fn gallery(id: str) -> net::Command
```

[Source `@std/mobile.nex:116`](../lib/mobile.nex#L116)

### `std::mobile::geocode`

```nex
pub fn geocode(id: str, address: str) -> net::Command
```

[Source `@std/mobile.nex:204`](../lib/mobile.nex#L204)

### `std::mobile::gpu_affine`

```nex
pub fn gpu_affine(id: str, values: list<f64>, scale: f64, bias: f64) -> net::Command
```

Run a bounded f32 vector operation on the active graphics API. Inspect Compute.backend.

**Example**

~~~nex
let job = gpu_affine("probe", [1.0, -2.0, 3.0], 2.0, 1.0);
assert(job.path == "gpu.affine");
assert(cancel(job.id).kind == "mobile_cancel");
~~~

[Source `@std/mobile.nex:214`](../lib/mobile.nex#L214)

### `std::mobile::gpu_matmul`

```nex
pub fn gpu_matmul(id: str, rows: i64, inner: i64, cols: i64, left: list<f64>, right: list<f64>) -> net::Command
```

Multiply row-major f32 matrices [rows,inner] and [inner,cols] on the graphics device.

[Source `@std/mobile.nex:227`](../lib/mobile.nex#L227)

### `std::mobile::gyroscope`

```nex
pub fn gyroscope(id: str) -> net::Command
```

[Source `@std/mobile.nex:183`](../lib/mobile.nex#L183)

### `std::mobile::location`

```nex
pub fn location(id: str) -> net::Command
```

Request one foreground fix. Decode the event as a Position.

[Source `@std/mobile.nex:102`](../lib/mobile.nex#L102)

### `std::mobile::map`

```nex
pub fn map(id: str, latitude: f64, longitude: f64) -> net::Command
```

[Source `@std/mobile.nex:198`](../lib/mobile.nex#L198)

### `std::mobile::nfc_read`

```nex
pub fn nfc_read(id: str) -> net::Command
```

[Source `@std/mobile.nex:162`](../lib/mobile.nex#L162)

### `std::mobile::notify`

```nex
pub fn notify(id: str, notice: Notice, delay_seconds: i64) -> net::Command
```

[Source `@std/mobile.nex:141`](../lib/mobile.nex#L141)

### `std::mobile::photo`

```nex
pub fn photo(id: str) -> net::Command
```

Present the system camera. A successful response contains a Media handle.

[Source `@std/mobile.nex:110`](../lib/mobile.nex#L110)

### `std::mobile::pick_file`

```nex
pub fn pick_file(id: str) -> net::Command
```

[Source `@std/mobile.nex:128`](../lib/mobile.nex#L128)

### `std::mobile::play`

```nex
pub fn play(id: str, media: Media) -> net::Command
```

[Source `@std/mobile.nex:125`](../lib/mobile.nex#L125)

### `std::mobile::push_next`

```nex
pub fn push_next(id: str) -> net::Command
```

[Source `@std/mobile.nex:147`](../lib/mobile.nex#L147)

### `std::mobile::push_token`

```nex
pub fn push_token(id: str) -> net::Command
```

[Source `@std/mobile.nex:144`](../lib/mobile.nex#L144)

### `std::mobile::read_chunk`

```nex
pub fn read_chunk(id: str, media: Media, offset: i64, count: i64) -> net::Command
```

Read up to 65536 bytes as Base64. Empty string means end of file.

[Source `@std/mobile.nex:135`](../lib/mobile.nex#L135)

### `std::mobile::record`

```nex
pub fn record(id: str, seconds: i64) -> net::Command
```

[Source `@std/mobile.nex:122`](../lib/mobile.nex#L122)

### `std::mobile::release`

```nex
pub fn release(id: str, media: Media) -> net::Command
```

[Source `@std/mobile.nex:138`](../lib/mobile.nex#L138)

### `std::mobile::reply`

```nex
pub fn reply<T: wire>(event: web::Event, request: net::Command) -> result<T>
```

[Source `@std/mobile.nex:80`](../lib/mobile.nex#L80)

### `std::mobile::route`

```nex
pub fn route(id: str, latitude: f64, longitude: f64) -> net::Command
```

[Source `@std/mobile.nex:201`](../lib/mobile.nex#L201)

### `std::mobile::scan`

```nex
pub fn scan(id: str) -> net::Command
```

[Source `@std/mobile.nex:119`](../lib/mobile.nex#L119)

### `std::mobile::secret_get`

```nex
pub fn secret_get(id: str, key: str) -> net::Command
```

[Source `@std/mobile.nex:174`](../lib/mobile.nex#L174)

### `std::mobile::secret_put`

```nex
pub fn secret_put(id: str, key: str, value: str) -> net::Command
```

[Source `@std/mobile.nex:171`](../lib/mobile.nex#L171)

### `std::mobile::secret_remove`

```nex
pub fn secret_remove(id: str, key: str) -> net::Command
```

[Source `@std/mobile.nex:177`](../lib/mobile.nex#L177)

### `std::mobile::share`

```nex
pub fn share(id: str, media: Media) -> net::Command
```

[Source `@std/mobile.nex:131`](../lib/mobile.nex#L131)

### `std::mobile::track`

```nex
pub fn track(id: str, interval_ms: i64) -> net::Command
```

Sample foreground position every 1000..3600000 ms until cancel(id).

[Source `@std/mobile.nex:106`](../lib/mobile.nex#L106)

### `std::mobile::usb`

```nex
pub fn usb(id: str) -> net::Command
```

[Source `@std/mobile.nex:165`](../lib/mobile.nex#L165)

### `std::mobile::usb_read`

```nex
pub fn usb_read(id: str, device_id: str, interface_index: i64, endpoint: i64, count: i64) -> net::Command
```

Android USB host. Select a bulk IN endpoint by its address.

[Source `@std/mobile.nex:257`](../lib/mobile.nex#L257)

### `std::mobile::usb_write`

```nex
pub fn usb_write(id: str, device_id: str, interface_index: i64, endpoint: i64, payload: str) -> net::Command
```

Android USB host. Returns the actual byte count so callers can handle short writes.

[Source `@std/mobile.nex:262`](../lib/mobile.nex#L262)

### `std::mobile::vibrate`

```nex
pub fn vibrate(id: str) -> net::Command
```

[Source `@std/mobile.nex:189`](../lib/mobile.nex#L189)

### `std::mobile::video`

```nex
pub fn video(id: str) -> net::Command
```

[Source `@std/mobile.nex:113`](../lib/mobile.nex#L113)

## `std::model`

Import from `std/model.nex`.

### `std::model::Context`

```nex
pub struct Context
```

[Source `@std/model.nex:59`](../lib/model.nex#L59)

#### `std::model::Context::devices`

```nex
devices: list<std::model::Device>
```

[Source `@std/model.nex:60`](../lib/model.nex#L60)

#### `std::model::Context::invoke`

```nex
invoke: server fn(std::model::Request,std::model::Device)->result<std::model::Response>!{ffi}
```

[Source `@std/model.nex:61`](../lib/model.nex#L61)

### `std::model::DType`

```nex
pub enum DType
```

[Source `@std/model.nex:5`](../lib/model.nex#L5)

#### `std::model::DType::F32`

```nex
F32()
```

[Source `@std/model.nex:6`](../lib/model.nex#L6)

#### `std::model::DType::U8`

```nex
U8()
```

[Source `@std/model.nex:7`](../lib/model.nex#L7)

#### `std::model::DType::I8`

```nex
I8()
```

[Source `@std/model.nex:8`](../lib/model.nex#L8)

#### `std::model::DType::I32`

```nex
I32()
```

[Source `@std/model.nex:9`](../lib/model.nex#L9)

### `std::model::Device`

```nex
pub struct Device
```

[Source `@std/model.nex:33`](../lib/model.nex#L33)

#### `std::model::Device::kind`

```nex
kind: std::compute::Kind
```

[Source `@std/model.nex:34`](../lib/model.nex#L34)

#### `std::model::Device::id`

```nex
id: str
```

[Source `@std/model.nex:35`](../lib/model.nex#L35)

#### `std::model::Device::provider`

```nex
provider: str
```

[Source `@std/model.nex:36`](../lib/model.nex#L36)

#### `std::model::Device::version`

```nex
version: str
```

[Source `@std/model.nex:37`](../lib/model.nex#L37)

#### `std::model::Device::provenance`

```nex
provenance: str
```

[Source `@std/model.nex:38`](../lib/model.nex#L38)

#### `std::model::Device::models`

```nex
models: list<std::model::Model>
```

[Source `@std/model.nex:39`](../lib/model.nex#L39)

### `std::model::Model`

```nex
pub struct Model
```

[Source `@std/model.nex:26`](../lib/model.nex#L26)

#### `std::model::Model::id`

```nex
id: str
```

[Source `@std/model.nex:27`](../lib/model.nex#L27)

#### `std::model::Model::sha256`

```nex
sha256: str
```

[Source `@std/model.nex:28`](../lib/model.nex#L28)

#### `std::model::Model::precision`

```nex
precision: std::model::Precision
```

[Source `@std/model.nex:29`](../lib/model.nex#L29)

#### `std::model::Model::inputs`

```nex
inputs: list<std::model::Port>
```

[Source `@std/model.nex:30`](../lib/model.nex#L30)

#### `std::model::Model::outputs`

```nex
outputs: list<std::model::Port>
```

[Source `@std/model.nex:31`](../lib/model.nex#L31)

### `std::model::Port`

```nex
pub struct Port
```

[Source `@std/model.nex:11`](../lib/model.nex#L11)

#### `std::model::Port::name`

```nex
name: str
```

[Source `@std/model.nex:12`](../lib/model.nex#L12)

#### `std::model::Port::dtype`

```nex
dtype: std::model::DType
```

[Source `@std/model.nex:13`](../lib/model.nex#L13)

#### `std::model::Port::shape`

```nex
shape: list<i64>
```

[Source `@std/model.nex:14`](../lib/model.nex#L14)

### `std::model::Precision`

```nex
pub enum Precision
```

[Source `@std/model.nex:22`](../lib/model.nex#L22)

#### `std::model::Precision::MatchCPU`

```nex
MatchCPU()
```

[Source `@std/model.nex:23`](../lib/model.nex#L23)

#### `std::model::Precision::Vendor`

```nex
Vendor()
```

[Source `@std/model.nex:24`](../lib/model.nex#L24)

### `std::model::Request`

```nex
pub struct Request
```

[Source `@std/model.nex:41`](../lib/model.nex#L41)

#### `std::model::Request::version`

```nex
version: i64
```

[Source `@std/model.nex:42`](../lib/model.nex#L42)

#### `std::model::Request::id`

```nex
id: str
```

[Source `@std/model.nex:43`](../lib/model.nex#L43)

#### `std::model::Request::model`

```nex
model: std::model::Model
```

[Source `@std/model.nex:44`](../lib/model.nex#L44)

#### `std::model::Request::inputs`

```nex
inputs: list<std::model::Tensor>
```

[Source `@std/model.nex:45`](../lib/model.nex#L45)

#### `std::model::Request::device`

```nex
device: std::compute::Selection
```

[Source `@std/model.nex:46`](../lib/model.nex#L46)

#### `std::model::Request::fallback`

```nex
fallback: std::compute::Fallback
```

[Source `@std/model.nex:47`](../lib/model.nex#L47)

### `std::model::Response`

```nex
pub struct Response
```

[Source `@std/model.nex:49`](../lib/model.nex#L49)

#### `std::model::Response::version`

```nex
version: i64
```

[Source `@std/model.nex:50`](../lib/model.nex#L50)

#### `std::model::Response::id`

```nex
id: str
```

[Source `@std/model.nex:51`](../lib/model.nex#L51)

#### `std::model::Response::model_sha256`

```nex
model_sha256: str
```

[Source `@std/model.nex:52`](../lib/model.nex#L52)

#### `std::model::Response::precision`

```nex
precision: std::model::Precision
```

[Source `@std/model.nex:53`](../lib/model.nex#L53)

#### `std::model::Response::outputs`

```nex
outputs: list<std::model::Tensor>
```

[Source `@std/model.nex:54`](../lib/model.nex#L54)

#### `std::model::Response::device`

```nex
device: std::model::Device
```

[Source `@std/model.nex:55`](../lib/model.nex#L55)

#### `std::model::Response::fallback_used`

```nex
fallback_used: bool
```

[Source `@std/model.nex:56`](../lib/model.nex#L56)

#### `std::model::Response::fallback_reason`

```nex
fallback_reason: str
```

[Source `@std/model.nex:57`](../lib/model.nex#L57)

### `std::model::Tensor`

```nex
pub struct Tensor
```

[Source `@std/model.nex:16`](../lib/model.nex#L16)

#### `std::model::Tensor::name`

```nex
name: str
```

[Source `@std/model.nex:17`](../lib/model.nex#L17)

#### `std::model::Tensor::dtype`

```nex
dtype: std::model::DType
```

[Source `@std/model.nex:18`](../lib/model.nex#L18)

#### `std::model::Tensor::shape`

```nex
shape: list<i64>
```

[Source `@std/model.nex:19`](../lib/model.nex#L19)

#### `std::model::Tensor::data`

```nex
data: bytes
```

[Source `@std/model.nex:20`](../lib/model.nex#L20)

### `std::model::context`

```nex
pub server fn context(devices: list<Device>, invoke: server fn(Request, Device) -> result<Response> !{ffi}) -> result<Context>
```

[Source `@std/model.nex:227`](../lib/model.nex#L227)

### `std::model::elements`

```nex
pub fn elements(shape: list<i64>) -> result<i64>
```

[Source `@std/model.nex:101`](../lib/model.nex#L101)

### `std::model::execute`

```nex
pub server fn execute(ctx: Context, request: Request) -> result<Response> !{ffi}
```

[Source `@std/model.nex:300`](../lib/model.nex#L300)

### `std::model::from_exact_i32`

```nex
pub fn from_exact_i32(name: str, shape: list<i64>, values: list<i64>) -> result<Tensor>
```

[Source `@std/model.nex:319`](../lib/model.nex#L319)

### `std::model::is_sha256`

```nex
pub fn is_sha256(value: str) -> bool
```

[Source `@std/model.nex:78`](../lib/model.nex#L78)

### `std::model::on`

```nex
pub fn on(value: Request, device: c::Selection, fallback: c::Fallback) -> Request
```

[Source `@std/model.nex:195`](../lib/model.nex#L195)

### `std::model::request`

```nex
pub fn request(id: str, model: Model, inputs: list<Tensor>, device: c::Selection, fallback: c::Fallback) -> Request
```

[Source `@std/model.nex:192`](../lib/model.nex#L192)

### `std::model::size`

```nex
pub fn size(port: Port) -> result<i64>
```

[Source `@std/model.nex:117`](../lib/model.nex#L117)

### `std::model::tensor`

```nex
pub fn tensor(name: str, dtype: DType, shape: list<i64>, data: bytes) -> result<Tensor>
```

[Source `@std/model.nex:140`](../lib/model.nex#L140)

### `std::model::to_exact_i32`

```nex
pub fn to_exact_i32(value: Tensor) -> result<list<i64>>
```

[Source `@std/model.nex:363`](../lib/model.nex#L363)

### `std::model::validate_device`

```nex
pub fn validate_device(value: Device) -> result<Device>
```

[Source `@std/model.nex:209`](../lib/model.nex#L209)

### `std::model::validate_model`

```nex
pub fn validate_model(value: Model) -> result<Model>
```

[Source `@std/model.nex:166`](../lib/model.nex#L166)

### `std::model::validate_request`

```nex
pub fn validate_request(value: Request) -> result<Request>
```

[Source `@std/model.nex:198`](../lib/model.nex#L198)

### `std::model::validate_response`

```nex
pub fn validate_response(request: Request, device: Device, value: Response) -> result<Response>
```

[Source `@std/model.nex:276`](../lib/model.nex#L276)

### `std::model::validate_tensor`

```nex
pub fn validate_tensor(value: Tensor) -> result<Tensor>
```

[Source `@std/model.nex:124`](../lib/model.nex#L124)

### `std::model::width`

```nex
pub fn width(dtype: DType) -> i64
```

[Source `@std/model.nex:93`](../lib/model.nex#L93)

## `std::mutable`

Mutable collections for application-defined values in the current owner context.

Import from `std/mutable.nex`.

### `std::mutable::Map`

```nex
pub struct Map<K, V>
```

A mutable table with explicit pure hashing and equality.

[Source `@std/mutable.nex:11`](../lib/mutable.nex#L11)

#### `std::mutable::Map::root`

```nex
root: cell<list<list<std::hash_map::Entry<$std::mutable::Map::K,$std::mutable::Map::V>>>>
```

[Source `@std/mutable.nex:12`](../lib/mutable.nex#L12)

#### `std::mutable::Map::count`

```nex
count: cell<i64>
```

[Source `@std/mutable.nex:13`](../lib/mutable.nex#L13)

#### `std::mutable::Map::hash`

```nex
hash: fn($std::mutable::Map::K)->i64
```

[Source `@std/mutable.nex:14`](../lib/mutable.nex#L14)

#### `std::mutable::Map::equal`

```nex
equal: fn($std::mutable::Map::K,$std::mutable::Map::K)->bool
```

[Source `@std/mutable.nex:15`](../lib/mutable.nex#L15)

### `std::mutable::Vector`

```nex
pub struct Vector<T>
```

A growable indexed sequence and deque. Copies of this handle share writes.

[Source `@std/mutable.nex:6`](../lib/mutable.nex#L6)

#### `std::mutable::Vector::root`

```nex
root: cell<list<$std::mutable::Vector::T>>
```

[Source `@std/mutable.nex:7`](../lib/mutable.nex#L7)

### `std::mutable::at`

```nex
pub fn at<T>(v: Vector<T>, index: i64) -> result<T> !{state}
```

Read by zero-based position.

[Source `@std/mutable.nex:50`](../lib/mutable.nex#L50)

### `std::mutable::clear`

```nex
pub fn clear<T>(v: Vector<T>) -> unit !{state}
```

Release the current root without changing previous snapshots.

[Source `@std/mutable.nex:65`](../lib/mutable.nex#L65)

### `std::mutable::entries`

```nex
pub fn entries<K, V>(m: Map<K, V>) -> list<dict::Entry<K, V>> !{state}
```

Snapshot the table in its deterministic traversal order.

[Source `@std/mutable.nex:156`](../lib/mutable.nex#L156)

### `std::mutable::length`

```nex
pub fn length<T>(v: Vector<T>) -> i64 !{state}
```

Read the current number of elements.

[Source `@std/mutable.nex:25`](../lib/mutable.nex#L25)

### `std::mutable::map_get`

```nex
pub fn map_get<K, V>(m: Map<K, V>, key: K) -> result<V> !{state}
```

Look up one key.

[Source `@std/mutable.nex:116`](../lib/mutable.nex#L116)

### `std::mutable::map_has`

```nex
pub fn map_has<K, V>(m: Map<K, V>, key: K) -> bool !{state}
```

Test key membership.

[Source `@std/mutable.nex:127`](../lib/mutable.nex#L127)

### `std::mutable::map_length`

```nex
pub fn map_length<K, V>(m: Map<K, V>) -> i64 !{state}
```

Number of distinct keys.

[Source `@std/mutable.nex:76`](../lib/mutable.nex#L76)

### `std::mutable::map_put`

```nex
pub fn map_put<K, V>(m: Map<K, V>, key: K, value: V) -> unit !{state}
```

Insert or replace a value using the supplied key policy.

[Source `@std/mutable.nex:101`](../lib/mutable.nex#L101)

### `std::mutable::map_remove`

```nex
pub fn map_remove<K, V>(m: Map<K, V>, key: K) -> unit !{state}
```

Remove a key if present.

[Source `@std/mutable.nex:132`](../lib/mutable.nex#L132)

### `std::mutable::pop_back`

```nex
pub fn pop_back<T>(v: Vector<T>) -> result<T> !{state}
```

Remove the last element or return E_EMPTY.

[Source `@std/mutable.nex:45`](../lib/mutable.nex#L45)

### `std::mutable::pop_front`

```nex
pub fn pop_front<T>(v: Vector<T>) -> result<T> !{state}
```

Remove the first element or return E_EMPTY.

[Source `@std/mutable.nex:40`](../lib/mutable.nex#L40)

### `std::mutable::push_back`

```nex
pub fn push_back<T>(v: Vector<T>, item: T) -> unit !{state}
```

Append one value.

[Source `@std/mutable.nex:30`](../lib/mutable.nex#L30)

### `std::mutable::push_front`

```nex
pub fn push_front<T>(v: Vector<T>, item: T) -> unit !{state}
```

Prepend one value.

[Source `@std/mutable.nex:35`](../lib/mutable.nex#L35)

### `std::mutable::put`

```nex
pub fn put<T>(v: Vector<T>, index: i64, value: T) -> result<bool> !{state}
```

Replace one element. A failed operation leaves the old sequence intact.

[Source `@std/mutable.nex:55`](../lib/mutable.nex#L55)

### `std::mutable::snapshot`

```nex
pub fn snapshot<T>(v: Vector<T>) -> list<T> !{state}
```

Take an immutable list snapshot in logical order.

[Source `@std/mutable.nex:60`](../lib/mutable.nex#L60)

### `std::mutable::table`

```nex
pub fn table<K, V>(hash: fn(K) -> i64, equal: fn(K, K) -> bool) -> Map<K, V> !{state}
```

Keys considered equal must produce the same hash.

[Source `@std/mutable.nex:70`](../lib/mutable.nex#L70)

### `std::mutable::vector`

```nex
pub fn vector<T>() -> Vector<T> !{state}
```

Start with an empty sequence.

[Source `@std/mutable.nex:19`](../lib/mutable.nex#L19)

## `std::net`

Import from `std/net.nex`.

### `std::net::Command`

```nex
pub struct Command
```

[Source `@std/net.nex:5`](../lib/net.nex#L5)

#### `std::net::Command::kind`

```nex
kind: str
```

[Source `@std/net.nex:6`](../lib/net.nex#L6)

#### `std::net::Command::id`

```nex
id: str
```

[Source `@std/net.nex:7`](../lib/net.nex#L7)

#### `std::net::Command::method`

```nex
method: str
```

[Source `@std/net.nex:8`](../lib/net.nex#L8)

#### `std::net::Command::path`

```nex
path: str
```

[Source `@std/net.nex:9`](../lib/net.nex#L9)

#### `std::net::Command::body`

```nex
body: str
```

[Source `@std/net.nex:10`](../lib/net.nex#L10)

#### `std::net::Command::token`

```nex
token: str
```

[Source `@std/net.nex:11`](../lib/net.nex#L11)

#### `std::net::Command::action`

```nex
action: str
```

[Source `@std/net.nex:12`](../lib/net.nex#L12)

#### `std::net::Command::timeout_ms`

```nex
timeout_ms: i64
```

[Source `@std/net.nex:13`](../lib/net.nex#L13)

### `std::net::Response`

```nex
pub struct Response
```

[Source `@std/net.nex:15`](../lib/net.nex#L15)

#### `std::net::Response::id`

```nex
id: str
```

[Source `@std/net.nex:16`](../lib/net.nex#L16)

#### `std::net::Response::status`

```nex
status: i64
```

[Source `@std/net.nex:17`](../lib/net.nex#L17)

#### `std::net::Response::body`

```nex
body: result<str>
```

[Source `@std/net.nex:18`](../lib/net.nex#L18)

### `std::net::TypedPayload`

```nex
pub struct TypedPayload
```

[Source `@std/net.nex:20`](../lib/net.nex#L20)

#### `std::net::TypedPayload::body`

```nex
body: str
```

[Source `@std/net.nex:21`](../lib/net.nex#L21)

#### `std::net::TypedPayload::schema`

```nex
schema: str
```

[Source `@std/net.nex:22`](../lib/net.nex#L22)

### `std::net::cancel`

```nex
pub fn cancel(id: str) -> Command
```

[Source `@std/net.nex:31`](../lib/net.nex#L31)

### `std::net::cancel_all`

```nex
pub fn cancel_all() -> Command
```

[Source `@std/net.nex:34`](../lib/net.nex#L34)

### `std::net::request`

```nex
pub fn request(id: str, method: str, path: str, body: str, token: str, action: str, timeout_ms: i64) -> Command
```

[Source `@std/net.nex:25`](../lib/net.nex#L25)

### `std::net::response`

```nex
pub fn response(event: web::Event) -> result<Response>
```

[Source `@std/net.nex:37`](../lib/net.nex#L37)

### `std::net::typed_request`

```nex
pub fn typed_request(id: str, method: str, path: str, body: str, token: str, action: str, timeout_ms: i64, schema: str) -> Command
```

[Source `@std/net.nex:28`](../lib/net.nex#L28)

## `std::nms`

Greedy non-maximum suppression for scored, axis-aligned rectangles.

Import from `std/nms.nex`.

### `std::nms::Candidate`

```nex
pub struct Candidate
```

bbox holds left, top, right and bottom in that order. IDs need not be consecutive.

[Source `@std/nms.nex:8`](../lib/nms.nex#L8)

#### `std::nms::Candidate::id`

```nex
id: i64
```

[Source `@std/nms.nex:9`](../lib/nms.nex#L9)

#### `std::nms::Candidate::score`

```nex
score: f64
```

[Source `@std/nms.nex:10`](../lib/nms.nex#L10)

#### `std::nms::Candidate::bbox`

```nex
bbox: list<f64>
```

[Source `@std/nms.nex:11`](../lib/nms.nex#L11)

### `std::nms::select`

```nex
pub fn select(items: list<Candidate>, threshold: f64) -> list<i64>
```

Return IDs in descending score order. Equal scores preserve input order.
Suppress when IoU >= threshold. Round coordinates and side lengths to binary32.

**Example**

~~~nex
let a = Candidate(7, 0.9, [0.0, 0.0, 3.0, 1.0]);
let b = Candidate(9, 0.8, [1.0, 0.0, 4.0, 1.0]);
assert(select([b, a], 0.5) == [7]);
~~~

[Source `@std/nms.nex:74`](../lib/nms.nex#L74)

## `std::numeric`

Finite binary64 math, strict ASCII conversion and bounded formatting.

Import from `std/numeric.nex`.

### `std::numeric::atan2`

```nex
pub fn atan2(y: f64, x: f64) -> result<f64>
```

Angle in radians from positive x, with y first.

[Source `@std/numeric.nex:5`](../lib/numeric.nex#L5)

### `std::numeric::ceil`

```nex
pub fn ceil(value: f64) -> result<f64>
```

Finite binary64 ceil.

[Source `@std/numeric.nex:35`](../lib/numeric.nex#L35)

### `std::numeric::expm1`

```nex
pub fn expm1(value: f64) -> result<f64>
```

Finite binary64 expm1.

[Source `@std/numeric.nex:20`](../lib/numeric.nex#L20)

### `std::numeric::floor`

```nex
pub fn floor(value: f64) -> result<f64>
```

Finite binary64 floor.

[Source `@std/numeric.nex:30`](../lib/numeric.nex#L30)

### `std::numeric::format_f64`

```nex
pub fn format_f64(value: f64, precision: i64, width: i64) -> result<bytes>
```

Fixed point ASCII with 0 through 17 decimal places, ties to even, width 0 through 256.

[Source `@std/numeric.nex:65`](../lib/numeric.nex#L65)

### `std::numeric::format_i64`

```nex
pub fn format_i64(value: i64, base: i64, width: i64) -> result<bytes>
```

Lowercase integer digits in base 2 through 36, left padded with spaces to width 0 through 256.

[Source `@std/numeric.nex:60`](../lib/numeric.nex#L60)

### `std::numeric::hypot`

```nex
pub fn hypot(x: f64, y: f64) -> result<f64>
```

Euclidean length without spurious intermediate overflow.

[Source `@std/numeric.nex:10`](../lib/numeric.nex#L10)

### `std::numeric::log1p`

```nex
pub fn log1p(value: f64) -> result<f64>
```

Finite binary64 log1p.

[Source `@std/numeric.nex:15`](../lib/numeric.nex#L15)

### `std::numeric::log2`

```nex
pub fn log2(value: f64) -> result<f64>
```

Finite binary64 log2.

[Source `@std/numeric.nex:25`](../lib/numeric.nex#L25)

### `std::numeric::parse_f64`

```nex
pub fn parse_f64(data: bytes) -> result<f64>
```

Read a complete finite decimal number with an optional exponent. No whitespace.

[Source `@std/numeric.nex:55`](../lib/numeric.nex#L55)

### `std::numeric::parse_radix_i64`

```nex
pub fn parse_radix_i64(data: bytes, base: i64) -> result<i64>
```

Read a complete signed integer in base 2 through 36 from an ASCII byte slice.

[Source `@std/numeric.nex:50`](../lib/numeric.nex#L50)

### `std::numeric::round_even`

```nex
pub fn round_even(value: f64) -> result<f64>
```

Nearest integer with ties to even.

[Source `@std/numeric.nex:45`](../lib/numeric.nex#L45)

### `std::numeric::trunc`

```nex
pub fn trunc(value: f64) -> result<f64>
```

Finite binary64 trunc.

[Source `@std/numeric.nex:40`](../lib/numeric.nex#L40)

## `std::option`

Optional values without a sentinel or a nullable reference.

Import from `std/option.nex`.

### `std::option::Option`

```nex
pub enum Option<T>
```

Either an absent value or one value of type T.

[Source `@std/option.nex:5`](../lib/option.nex#L5)

#### `std::option::Option::None`

```nex
None()
```

[Source `@std/option.nex:6`](../lib/option.nex#L6)

#### `std::option::Option::Some`

```nex
Some(value: $std::option::Option::T)
```

[Source `@std/option.nex:7`](../lib/option.nex#L7)

### `std::option::and_then`

```nex
pub fn and_then<T, U>(value: Option<T>, transform: fn(T) -> Option<U> !{? E}) -> Option<U> !{? E}
```

Apply a function that may itself produce an absent value.

[Source `@std/option.nex:35`](../lib/option.nex#L35)

### `std::option::is_some`

```nex
pub fn is_some<T>(value: Option<T>) -> bool
```

Whether the option supplies a value.

[Source `@std/option.nex:11`](../lib/option.nex#L11)

### `std::option::map`

```nex
pub fn map<T, U>(value: Option<T>, transform: fn(T) -> U !{? E}) -> Option<U> !{? E}
```

Apply a function to a present value.

[Source `@std/option.nex:27`](../lib/option.nex#L27)

### `std::option::to_result`

```nex
pub fn to_result<T>(value: Option<T>, code: str, message: str) -> result<T>
```

Convert an absent value into a recoverable error.

[Source `@std/option.nex:43`](../lib/option.nex#L43)

### `std::option::value_or`

```nex
pub fn value_or<T>(value: Option<T>, fallback: T) -> T
```

Return the present value or the caller-supplied fallback.

[Source `@std/option.nex:19`](../lib/option.nex#L19)

## `std::ordered_map`

Import from `std/ordered_map.nex`.

### `std::ordered_map::Entry`

```nex
pub struct Entry<K, V>
```

[Source `@std/ordered_map.nex:17`](../lib/ordered_map.nex#L17)

#### `std::ordered_map::Entry::key`

```nex
key: $std::ordered_map::Entry::K
```

[Source `@std/ordered_map.nex:18`](../lib/ordered_map.nex#L18)

#### `std::ordered_map::Entry::value`

```nex
value: $std::ordered_map::Entry::V
```

[Source `@std/ordered_map.nex:19`](../lib/ordered_map.nex#L19)

### `std::ordered_map::Map`

```nex
pub struct Map<K, V>
```

[Source `@std/ordered_map.nex:13`](../lib/ordered_map.nex#L13)

#### `std::ordered_map::Map::root`

```nex
root: list<std::ordered_map::Node<$std::ordered_map::Map::K,$std::ordered_map::Map::V>>
```

[Source `@std/ordered_map.nex:14`](../lib/ordered_map.nex#L14)

#### `std::ordered_map::Map::compare`

```nex
compare: fn($std::ordered_map::Map::K,$std::ordered_map::Map::K)->i64
```

[Source `@std/ordered_map.nex:15`](../lib/ordered_map.nex#L15)

### `std::ordered_map::Node`

```nex
pub struct Node<K, V>
```

[Source `@std/ordered_map.nex:5`](../lib/ordered_map.nex#L5)

#### `std::ordered_map::Node::key`

```nex
key: $std::ordered_map::Node::K
```

[Source `@std/ordered_map.nex:6`](../lib/ordered_map.nex#L6)

#### `std::ordered_map::Node::value`

```nex
value: $std::ordered_map::Node::V
```

[Source `@std/ordered_map.nex:7`](../lib/ordered_map.nex#L7)

#### `std::ordered_map::Node::left`

```nex
left: list<std::ordered_map::Node<$std::ordered_map::Node::K,$std::ordered_map::Node::V>>
```

[Source `@std/ordered_map.nex:8`](../lib/ordered_map.nex#L8)

#### `std::ordered_map::Node::right`

```nex
right: list<std::ordered_map::Node<$std::ordered_map::Node::K,$std::ordered_map::Node::V>>
```

[Source `@std/ordered_map.nex:9`](../lib/ordered_map.nex#L9)

#### `std::ordered_map::Node::height`

```nex
height: i64
```

[Source `@std/ordered_map.nex:10`](../lib/ordered_map.nex#L10)

#### `std::ordered_map::Node::count`

```nex
count: i64
```

[Source `@std/ordered_map.nex:11`](../lib/ordered_map.nex#L11)

### `std::ordered_map::empty`

```nex
pub fn empty<K, V>(compare: fn(K, K) -> i64) -> Map<K, V>
```

[Source `@std/ordered_map.nex:122`](../lib/ordered_map.nex#L122)

### `std::ordered_map::entries`

```nex
pub fn entries<K, V>(map: Map<K, V>) -> list<Entry<K, V>>
```

[Source `@std/ordered_map.nex:174`](../lib/ordered_map.nex#L174)

### `std::ordered_map::get`

```nex
pub fn get<K, V>(map: Map<K, V>, key: K) -> result<V>
```

[Source `@std/ordered_map.nex:131`](../lib/ordered_map.nex#L131)

### `std::ordered_map::has`

```nex
pub fn has<K, V>(map: Map<K, V>, key: K) -> bool
```

[Source `@std/ordered_map.nex:147`](../lib/ordered_map.nex#L147)

### `std::ordered_map::height`

```nex
pub fn height<K, V>(map: Map<K, V>) -> i64
```

[Source `@std/ordered_map.nex:156`](../lib/ordered_map.nex#L156)

### `std::ordered_map::is_empty`

```nex
pub fn is_empty<K, V>(map: Map<K, V>) -> bool
```

[Source `@std/ordered_map.nex:153`](../lib/ordered_map.nex#L153)

### `std::ordered_map::keys`

```nex
pub fn keys<K, V>(map: Map<K, V>) -> list<K>
```

[Source `@std/ordered_map.nex:184`](../lib/ordered_map.nex#L184)

### `std::ordered_map::put`

```nex
pub fn put<K, V>(map: Map<K, V>, key: K, value: V) -> Map<K, V>
```

[Source `@std/ordered_map.nex:125`](../lib/ordered_map.nex#L125)

### `std::ordered_map::remove`

```nex
pub fn remove<K, V>(map: Map<K, V>, key: K) -> Map<K, V>
```

[Source `@std/ordered_map.nex:128`](../lib/ordered_map.nex#L128)

### `std::ordered_map::size`

```nex
pub fn size<K, V>(map: Map<K, V>) -> i64
```

[Source `@std/ordered_map.nex:150`](../lib/ordered_map.nex#L150)

### `std::ordered_map::validate`

```nex
pub fn validate<K, V>(map: Map<K, V>) -> bool
```

[Source `@std/ordered_map.nex:254`](../lib/ordered_map.nex#L254)

### `std::ordered_map::values`

```nex
pub fn values<K, V>(map: Map<K, V>) -> list<V>
```

[Source `@std/ordered_map.nex:194`](../lib/ordered_map.nex#L194)

## `std::ordered_set`

Import from `std/ordered_set.nex`.

### `std::ordered_set::Set`

```nex
pub struct Set<T>
```

[Source `@std/ordered_set.nex:4`](../lib/ordered_set.nex#L4)

#### `std::ordered_set::Set::tree`

```nex
tree: std::ordered_map::Map<$std::ordered_set::Set::T,bool>
```

[Source `@std/ordered_set.nex:5`](../lib/ordered_set.nex#L5)

### `std::ordered_set::add`

```nex
pub fn add<T>(set: Set<T>, value: T) -> Set<T>
```

[Source `@std/ordered_set.nex:10`](../lib/ordered_set.nex#L10)

### `std::ordered_set::difference`

```nex
pub fn difference<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/ordered_set.nex:57`](../lib/ordered_set.nex#L57)

### `std::ordered_set::empty`

```nex
pub fn empty<T>(compare: fn(T, T) -> i64) -> Set<T>
```

[Source `@std/ordered_set.nex:7`](../lib/ordered_set.nex#L7)

### `std::ordered_set::has`

```nex
pub fn has<T>(set: Set<T>, value: T) -> bool
```

[Source `@std/ordered_set.nex:16`](../lib/ordered_set.nex#L16)

### `std::ordered_set::height`

```nex
pub fn height<T>(set: Set<T>) -> i64
```

[Source `@std/ordered_set.nex:28`](../lib/ordered_set.nex#L28)

### `std::ordered_set::intersection`

```nex
pub fn intersection<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/ordered_set.nex:44`](../lib/ordered_set.nex#L44)

### `std::ordered_set::is_empty`

```nex
pub fn is_empty<T>(set: Set<T>) -> bool
```

[Source `@std/ordered_set.nex:25`](../lib/ordered_set.nex#L25)

### `std::ordered_set::items`

```nex
pub fn items<T>(set: Set<T>) -> list<T>
```

[Source `@std/ordered_set.nex:19`](../lib/ordered_set.nex#L19)

### `std::ordered_set::remove`

```nex
pub fn remove<T>(set: Set<T>, value: T) -> Set<T>
```

[Source `@std/ordered_set.nex:13`](../lib/ordered_set.nex#L13)

### `std::ordered_set::size`

```nex
pub fn size<T>(set: Set<T>) -> i64
```

[Source `@std/ordered_set.nex:22`](../lib/ordered_set.nex#L22)

### `std::ordered_set::union`

```nex
pub fn union<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/ordered_set.nex:34`](../lib/ordered_set.nex#L34)

### `std::ordered_set::validate`

```nex
pub fn validate<T>(set: Set<T>) -> bool
```

[Source `@std/ordered_set.nex:31`](../lib/ordered_set.nex#L31)

## `std::packed`

Bulk operations on immutable little-endian signed 32-bit columns.

Import from `std/packed.nex`.

### `std::packed::format_lines_i32`

```nex
pub fn format_lines_i32(data: bytes) -> result<bytes>
```

Format packed i32 as newline-terminated decimal records.

[Source `@std/packed.nex:30`](../lib/packed.nex#L30)

### `std::packed::log1p_sum_f32`

```nex
pub fn log1p_sum_f32(data: bytes) -> result<f64>
```

Ordered f64 sum of log1p over finite little-endian f32 inputs.

[Source `@std/packed.nex:40`](../lib/packed.nex#L40)

### `std::packed::lower_bounds_i32`

```nex
pub fn lower_bounds_i32(sorted: bytes, keys: bytes) -> result<bytes>
```

For every key return its first insertion index as packed i32. Input must be ascending.

[Source `@std/packed.nex:25`](../lib/packed.nex#L25)

### `std::packed::nth_i32`

```nex
pub fn nth_i32(data: bytes, rank: i64) -> result<i64>
```

Index at a zero-based descending rank with stable ties.

[Source `@std/packed.nex:20`](../lib/packed.nex#L20)

### `std::packed::parse_lines_i32`

```nex
pub fn parse_lines_i32(data: bytes) -> result<bytes>
```

Parse newline-delimited signed decimal i32 values, accepting a final unterminated record.

[Source `@std/packed.nex:35`](../lib/packed.nex#L35)

### `std::packed::rows_sum_i32`

```nex
pub fn rows_sum_i32(data: bytes, rows: i64, columns: i64, pitch: i64) -> result<i64>
```

Sum rows with optional padding. Pitch counts i32 elements.

[Source `@std/packed.nex:5`](../lib/packed.nex#L5)

### `std::packed::sum_above_i32`

```nex
pub fn sum_above_i32(data: bytes, threshold: i64, limit: i64) -> result<i64>
```

Sum up to limit values strictly above threshold, then stop reading.

[Source `@std/packed.nex:10`](../lib/packed.nex#L10)

### `std::packed::top_k_i32`

```nex
pub fn top_k_i32(data: bytes, k: i64) -> result<list<i64>>
```

Indices of the largest k values, highest first. Ties use the earlier input.

[Source `@std/packed.nex:15`](../lib/packed.nex#L15)

## `std::path`

Lexical paths with slash-separated components.

Import from `std/path.nex`.

### `std::path::basename`

```nex
pub fn basename(value: str) -> result<str>
```

Return the last component after lexical normalization.

[Source `@std/path.nex:59`](../lib/path.nex#L59)

### `std::path::dirname`

```nex
pub fn dirname(value: str) -> result<str>
```

Return the normalized parent path.

[Source `@std/path.nex:69`](../lib/path.nex#L69)

### `std::path::extension`

```nex
pub fn extension(value: str) -> result<str>
```

Return the final extension with its dot. A leading dot alone does not create an extension.

[Source `@std/path.nex:87`](../lib/path.nex#L87)

### `std::path::is_absolute`

```nex
pub fn is_absolute(value: str) -> bool
```

Check whether the path starts at the slash root.

[Source `@std/path.nex:7`](../lib/path.nex#L7)

### `std::path::join`

```nex
pub fn join(parent: str, child: str) -> result<str>
```

Join two path fragments and normalize them. A rooted child selects its own root.

[Source `@std/path.nex:51`](../lib/path.nex#L51)

### `std::path::normalize`

```nex
pub fn normalize(value: str) -> result<str>
```

Collapse duplicate separators and lexical dot segments without opening the filesystem.

[Source `@std/path.nex:12`](../lib/path.nex#L12)

## `std::priority_queue`

Import from `std/priority_queue.nex`.

### `std::priority_queue::Popped`

```nex
pub struct Popped<T>
```

[Source `@std/priority_queue.nex:9`](../lib/priority_queue.nex#L9)

#### `std::priority_queue::Popped::queue`

```nex
queue: std::priority_queue::PriorityQueue<$std::priority_queue::Popped::T>
```

[Source `@std/priority_queue.nex:10`](../lib/priority_queue.nex#L10)

#### `std::priority_queue::Popped::value`

```nex
value: $std::priority_queue::Popped::T
```

[Source `@std/priority_queue.nex:11`](../lib/priority_queue.nex#L11)

### `std::priority_queue::PriorityQueue`

```nex
pub struct PriorityQueue<T>
```

[Source `@std/priority_queue.nex:6`](../lib/priority_queue.nex#L6)

#### `std::priority_queue::PriorityQueue::items`

```nex
items: list<$std::priority_queue::PriorityQueue::T>
```

[Source `@std/priority_queue.nex:7`](../lib/priority_queue.nex#L7)

### `std::priority_queue::empty`

```nex
pub fn empty<T: ordered>() -> PriorityQueue<T>
```

[Source `@std/priority_queue.nex:14`](../lib/priority_queue.nex#L14)

### `std::priority_queue::is_empty`

```nex
pub fn is_empty<T: ordered>(queue: PriorityQueue<T>) -> bool
```

[Source `@std/priority_queue.nex:61`](../lib/priority_queue.nex#L61)

### `std::priority_queue::peek`

```nex
pub fn peek<T: ordered>(queue: PriorityQueue<T>) -> result<T>
```

[Source `@std/priority_queue.nex:50`](../lib/priority_queue.nex#L50)

### `std::priority_queue::pop`

```nex
pub fn pop<T: ordered>(queue: PriorityQueue<T>) -> result<Popped<T>>
```

[Source `@std/priority_queue.nex:37`](../lib/priority_queue.nex#L37)

### `std::priority_queue::push_value`

```nex
pub fn push_value<T: ordered>(queue: PriorityQueue<T>, value: T) -> PriorityQueue<T>
```

[Source `@std/priority_queue.nex:18`](../lib/priority_queue.nex#L18)

### `std::priority_queue::size`

```nex
pub fn size<T: ordered>(queue: PriorityQueue<T>) -> i64
```

[Source `@std/priority_queue.nex:57`](../lib/priority_queue.nex#L57)

## `std::process`

Native subprocess execution using explicit operator grants.

Import from `std/process.nex`.

### `std::process::Child`

```nex
pub server resource Child
```

A running child and its three bounded operating-system streams.

[Source `@std/process.nex:29`](../lib/process.nex#L29)

### `std::process::Output`

```nex
pub struct Output
```

An exit code and separate byte buffers for standard output and standard error.

[Source `@std/process.nex:7`](../lib/process.nex#L7)

#### `std::process::Output::exit_code`

```nex
exit_code: i64
```

[Source `@std/process.nex:8`](../lib/process.nex#L8)

#### `std::process::Output::stdout`

```nex
stdout: bytes
```

[Source `@std/process.nex:9`](../lib/process.nex#L9)

#### `std::process::Output::stderr`

```nex
stderr: bytes
```

[Source `@std/process.nex:10`](../lib/process.nex#L10)

### `std::process::OutputChunk`

```nex
pub struct OutputChunk
```

A chunk from stdout or stderr. Done marks EOF on both streams.

[Source `@std/process.nex:32`](../lib/process.nex#L32)

#### `std::process::OutputChunk::data`

```nex
data: bytes
```

[Source `@std/process.nex:33`](../lib/process.nex#L33)

#### `std::process::OutputChunk::stderr_stream`

```nex
stderr_stream: bool
```

[Source `@std/process.nex:34`](../lib/process.nex#L34)

#### `std::process::OutputChunk::done`

```nex
done: bool
```

[Source `@std/process.nex:35`](../lib/process.nex#L35)

### `std::process::Supervisor`

```nex
pub struct Supervisor
```

Callbacks for an operator-prepared streaming process provider.

[Source `@std/process.nex:39`](../lib/process.nex#L39)

#### `std::process::Supervisor::launch`

```nex
launch: server fn(str,list<str>)->result<std::process::Child>!{ffi,task}
```

[Source `@std/process.nex:40`](../lib/process.nex#L40)

#### `std::process::Supervisor::read`

```nex
read: server fn(std::process::Child,bool,i64,i64)->result<bytes>!{ffi,task}
```

[Source `@std/process.nex:41`](../lib/process.nex#L41)

#### `std::process::Supervisor::read_output`

```nex
read_output: server fn(std::process::Child,i64,i64)->result<std::process::OutputChunk>!{ffi,task}
```

[Source `@std/process.nex:42`](../lib/process.nex#L42)

#### `std::process::Supervisor::write`

```nex
write: server fn(std::process::Child,bytes,i64)->result<i64>!{ffi,task}
```

[Source `@std/process.nex:43`](../lib/process.nex#L43)

#### `std::process::Supervisor::close_input`

```nex
close_input: server fn(std::process::Child,i64)->result<bool>!{ffi,task}
```

[Source `@std/process.nex:44`](../lib/process.nex#L44)

#### `std::process::Supervisor::wait`

```nex
wait: server fn(std::process::Child,bool,i64)->result<i64>!{ffi,task}
```

[Source `@std/process.nex:45`](../lib/process.nex#L45)

### `std::process::close`

```nex
pub server fn close(child: Child) -> bool !{task, ffi}
```

Release the child resource. Its destructor terminates a still-running child.

[Source `@std/process.nex:84`](../lib/process.nex#L84)

### `std::process::close_input`

```nex
pub server fn close_input(supervisor: Supervisor, child: Child, timeout_ms: i64) -> result<bool> !{task, ffi}
```

Close stdin so the child observes EOF.

[Source `@std/process.nex:69`](../lib/process.nex#L69)

### `std::process::read`

```nex
pub server fn read(supervisor: Supervisor, child: Child, stderr_stream: bool, maximum: i64, timeout_ms: i64) -> result<bytes> !{task, ffi}
```

Read at most maximum bytes from stdout or stderr. Empty bytes indicate EOF.

[Source `@std/process.nex:54`](../lib/process.nex#L54)

### `std::process::read_output`

```nex
pub server fn read_output(supervisor: Supervisor, child: Child, maximum: i64, timeout_ms: i64) -> result<OutputChunk> !{task, ffi}
```

Read whichever output stream is ready using a single I/O worker.

[Source `@std/process.nex:59`](../lib/process.nex#L59)

### `std::process::run`

```nex
pub server fn run(tool: str, arguments: list<str>, timeout_ms: i64, output_limit: i64) -> result<Output> !{io}
```

Run a granted executable directly with literal arguments.

**Parameter `tool`** Uppercase tool ID configured by the operator as NEX_PROCESS_TOOL_<ID>.

**Parameter `arguments`** Argument strings passed to the executable.

**Parameter `timeout_ms`** Maximum elapsed execution time in milliseconds.

**Parameter `output_limit`** Maximum combined output in bytes.

**Error `CAPABILITY`** The tool is unconfigured or the invocation has no grant.

**Error `E_PROCESS_TIMEOUT`** The child exceeded the deadline.

**Error `E_PROCESS_OUTPUT`** The child exceeded the output limit.

[Source `@std/process.nex:22`](../lib/process.nex#L22)

### `std::process::start`

```nex
pub server fn start(supervisor: Supervisor, tool: str, arguments: list<str>) -> result<Child> !{task, ffi}
```

Start an explicitly granted executable with literal arguments.

[Source `@std/process.nex:49`](../lib/process.nex#L49)

### `std::process::stop`

```nex
pub server fn stop(supervisor: Supervisor, child: Child, timeout_ms: i64) -> result<i64> !{task, ffi}
```

Terminate the child process group, reap the child and return its exit status.

[Source `@std/process.nex:79`](../lib/process.nex#L79)

### `std::process::wait`

```nex
pub server fn wait(supervisor: Supervisor, child: Child, timeout_ms: i64) -> result<i64> !{task, ffi}
```

Wait for the child's exit status after draining its output.

[Source `@std/process.nex:74`](../lib/process.nex#L74)

### `std::process::write`

```nex
pub server fn write(supervisor: Supervisor, child: Child, data: bytes, timeout_ms: i64) -> result<i64> !{task, ffi}
```

Write to stdin and return the number of bytes accepted. A write may be partial.

[Source `@std/process.nex:64`](../lib/process.nex#L64)

## `std::queue`

Import from `std/queue.nex`.

### `std::queue::Popped`

```nex
pub struct Popped<T>
```

[Source `@std/queue.nex:9`](../lib/queue.nex#L9)

#### `std::queue::Popped::queue`

```nex
queue: std::queue::Queue<$std::queue::Popped::T>
```

[Source `@std/queue.nex:10`](../lib/queue.nex#L10)

#### `std::queue::Popped::value`

```nex
value: $std::queue::Popped::T
```

[Source `@std/queue.nex:11`](../lib/queue.nex#L11)

### `std::queue::Queue`

```nex
pub struct Queue<T>
```

[Source `@std/queue.nex:6`](../lib/queue.nex#L6)

#### `std::queue::Queue::items`

```nex
items: list<$std::queue::Queue::T>
```

[Source `@std/queue.nex:7`](../lib/queue.nex#L7)

### `std::queue::dequeue`

```nex
pub fn dequeue<T>(queue: Queue<T>) -> result<Popped<T>>
```

[Source `@std/queue.nex:22`](../lib/queue.nex#L22)

### `std::queue::empty`

```nex
pub fn empty<T>() -> Queue<T>
```

[Source `@std/queue.nex:14`](../lib/queue.nex#L14)

### `std::queue::enqueue`

```nex
pub fn enqueue<T>(queue: Queue<T>, value: T) -> Queue<T>
```

[Source `@std/queue.nex:18`](../lib/queue.nex#L18)

### `std::queue::is_empty`

```nex
pub fn is_empty<T>(queue: Queue<T>) -> bool
```

[Source `@std/queue.nex:46`](../lib/queue.nex#L46)

### `std::queue::peek`

```nex
pub fn peek<T>(queue: Queue<T>) -> result<T>
```

[Source `@std/queue.nex:35`](../lib/queue.nex#L35)

### `std::queue::size`

```nex
pub fn size<T>(queue: Queue<T>) -> i64
```

[Source `@std/queue.nex:42`](../lib/queue.nex#L42)

## `std::random`

Random bytes and bounded integers from the operating system.

Import from `std/random.nex`.

### `std::random::below`

```nex
pub server fn below(exclusive: i64) -> result<i64> !{io}
```

Sample uniformly from zero up to the exclusive positive bound.

[Source `@std/random.nex:10`](../lib/random.nex#L10)

### `std::random::system_bytes`

```nex
pub server fn system_bytes(count: i64) -> result<bytes> !{io}
```

Return the requested number of random bytes, up to 1 MiB.

[Source `@std/random.nex:5`](../lib/random.nex#L5)

## `std::ranges`

Lazy ranges over immutable lists. Views retain the original owner.

Import from `std/ranges.nex`.

### `std::ranges::View`

```nex
pub struct View<T, U>
```

A stride, predicate, projection and take limit with no intermediate lists.

[Source `@std/ranges.nex:51`](../lib/ranges.nex#L51)

#### `std::ranges::View::source`

```nex
source: list<$std::ranges::View::T>
```

[Source `@std/ranges.nex:52`](../lib/ranges.nex#L52)

#### `std::ranges::View::step`

```nex
step: i64
```

[Source `@std/ranges.nex:53`](../lib/ranges.nex#L53)

#### `std::ranges::View::keep`

```nex
keep: fn($std::ranges::View::T)->bool
```

[Source `@std/ranges.nex:54`](../lib/ranges.nex#L54)

#### `std::ranges::View::project`

```nex
project: fn($std::ranges::View::T)->$std::ranges::View::U
```

[Source `@std/ranges.nex:55`](../lib/ranges.nex#L55)

#### `std::ranges::View::limit`

```nex
limit: i64
```

[Source `@std/ranges.nex:56`](../lib/ranges.nex#L56)

### `std::ranges::Windows`

```nex
pub struct Windows<T>
```

Windows are created only when requested.

[Source `@std/ranges.nex:6`](../lib/ranges.nex#L6)

#### `std::ranges::Windows::source`

```nex
source: list<$std::ranges::Windows::T>
```

[Source `@std/ranges.nex:7`](../lib/ranges.nex#L7)

#### `std::ranges::Windows::width`

```nex
width: i64
```

[Source `@std/ranges.nex:8`](../lib/ranges.nex#L8)

#### `std::ranges::Windows::step`

```nex
step: i64
```

[Source `@std/ranges.nex:9`](../lib/ranges.nex#L9)

#### `std::ranges::Windows::count`

```nex
count: i64
```

[Source `@std/ranges.nex:10`](../lib/ranges.nex#L10)

### `std::ranges::chunk`

```nex
pub fn chunk<T>(items: list<T>, width: i64) -> result<Windows<T>>
```

Non-overlapping chunks including a short last chunk.

[Source `@std/ranges.nex:14`](../lib/ranges.nex#L14)

### `std::ranges::enumerate`

```nex
pub fn enumerate<T>(items: list<T>, visit: fn(i64, T) -> bool !{? E}) -> i64 !{? E}
```

Visit each index and value. Return false from the visitor for early termination.

[Source `@std/ranges.nex:88`](../lib/ranges.nex#L88)

### `std::ranges::fold`

```nex
pub fn fold<T, U, R>(view: View<T, U>, initial: R, combine: fn(R, U) -> R) -> R
```

Consume a lazy selection once in source order.

[Source `@std/ranges.nex:68`](../lib/ranges.nex#L68)

### `std::ranges::select`

```nex
pub fn select<T, U>(items: list<T>, step: i64, keep: fn(T) -> bool, project: fn(T) -> U, limit: i64) -> result<View<T, U>>
```

Build a lazy pipeline. Reading stops immediately after the last requested value.

[Source `@std/ranges.nex:60`](../lib/ranges.nex#L60)

### `std::ranges::slide`

```nex
pub fn slide<T>(items: list<T>, width: i64) -> result<Windows<T>>
```

Overlapping complete windows, shifted forward by one element.

[Source `@std/ranges.nex:26`](../lib/ranges.nex#L26)

### `std::ranges::window`

```nex
pub fn window<T>(plan: Windows<T>, index: i64) -> result<d::Span<T>>
```

Return one span without materializing the other windows.

[Source `@std/ranges.nex:38`](../lib/ranges.nex#L38)

### `std::ranges::zip`

```nex
pub fn zip<T, U>(a: list<T>, b: list<U>, visit: fn(T, U) -> bool !{? E}) -> i64 !{? E}
```

Visit pairs up to the shorter length, stopping when the visitor returns false.

[Source `@std/ranges.nex:100`](../lib/ranges.nex#L100)

### `std::ranges::zip_exact`

```nex
pub fn zip_exact<T, U>(a: list<T>, b: list<U>, visit: fn(T, U) -> bool !{? E}) -> result<i64> !{? E}
```

Reject mismatched lengths before calling the visitor.

[Source `@std/ranges.nex:112`](../lib/ranges.nex#L112)

## `std::recovery`

Lazy recovery and context on the standard result and option types.

Import from `std/recovery.nex`.

### `std::recovery::Failure`

```nex
pub struct Failure
```

A recoverable failure with both machine and human readable fields.

[Source `@std/recovery.nex:6`](../lib/recovery.nex#L6)

#### `std::recovery::Failure::code`

```nex
code: str
```

[Source `@std/recovery.nex:7`](../lib/recovery.nex#L7)

#### `std::recovery::Failure::message`

```nex
message: str
```

[Source `@std/recovery.nex:8`](../lib/recovery.nex#L8)

### `std::recovery::context`

```nex
pub fn context<T>(value: result<T>, label: str) -> result<T>
```

Preserve the original code when adding higher-level context.

[Source `@std/recovery.nex:37`](../lib/recovery.nex#L37)

### `std::recovery::map_error`

```nex
pub fn map_error<T>(value: result<T>, change: fn(Failure) -> Failure) -> result<T>
```

Transform a failure without executing the mapper on success.

[Source `@std/recovery.nex:28`](../lib/recovery.nex#L28)

### `std::recovery::option_or_else`

```nex
pub fn option_or_else<T>(value: o::Option<T>, fallback: fn() -> o::Option<T> !{? E}) -> o::Option<T> !{? E}
```

Compute a fallback only when the option is absent.

[Source `@std/recovery.nex:20`](../lib/recovery.nex#L20)

### `std::recovery::or_else`

```nex
pub fn or_else<T>(value: result<T>, fallback: fn(Failure) -> result<T> !{? E}) -> result<T> !{? E}
```

Recover only if the original operation failed.

[Source `@std/recovery.nex:12`](../lib/recovery.nex#L12)

## `std::regex`

Unicode regular expressions using the native ICU engine.

Import from `std/regex.nex`.

### `std::regex::Span`

```nex
pub struct Span
```

A half-open range in Unicode scalar indices. Both endpoints are -1 for an unmatched capture.

[Source `@std/regex.nex:5`](../lib/regex.nex#L5)

#### `std::regex::Span::start`

```nex
start: i64
```

[Source `@std/regex.nex:6`](../lib/regex.nex#L6)

#### `std::regex::Span::end`

```nex
end: i64
```

[Source `@std/regex.nex:7`](../lib/regex.nex#L7)

### `std::regex::fullmatch`

```nex
pub server fn fullmatch(pattern: str, value: str) -> result<bool>
```

Test whether the pattern matches the entire string.

[Source `@std/regex.nex:20`](../lib/regex.nex#L20)

### `std::regex::search`

```nex
pub server fn search(pattern: str, value: str) -> result<list<Span>>
```

Find the first match and return its span followed by the numbered capture spans. An empty list means no match.

[Source `@std/regex.nex:12`](../lib/regex.nex#L12)

## `std::sequence`

Import from `std/sequence.nex`.

### `std::sequence::Node`

```nex
pub struct Node<T>
```

[Source `@std/sequence.nex:5`](../lib/sequence.nex#L5)

#### `std::sequence::Node::value`

```nex
value: $std::sequence::Node::T
```

[Source `@std/sequence.nex:6`](../lib/sequence.nex#L6)

#### `std::sequence::Node::left`

```nex
left: list<std::sequence::Node<$std::sequence::Node::T>>
```

[Source `@std/sequence.nex:7`](../lib/sequence.nex#L7)

#### `std::sequence::Node::right`

```nex
right: list<std::sequence::Node<$std::sequence::Node::T>>
```

[Source `@std/sequence.nex:8`](../lib/sequence.nex#L8)

#### `std::sequence::Node::height`

```nex
height: i64
```

[Source `@std/sequence.nex:9`](../lib/sequence.nex#L9)

#### `std::sequence::Node::count`

```nex
count: i64
```

[Source `@std/sequence.nex:10`](../lib/sequence.nex#L10)

### `std::sequence::Popped`

```nex
pub struct Popped<T>
```

[Source `@std/sequence.nex:15`](../lib/sequence.nex#L15)

#### `std::sequence::Popped::sequence`

```nex
sequence: std::sequence::Sequence<$std::sequence::Popped::T>
```

[Source `@std/sequence.nex:16`](../lib/sequence.nex#L16)

#### `std::sequence::Popped::value`

```nex
value: $std::sequence::Popped::T
```

[Source `@std/sequence.nex:17`](../lib/sequence.nex#L17)

### `std::sequence::Sequence`

```nex
pub struct Sequence<T>
```

[Source `@std/sequence.nex:12`](../lib/sequence.nex#L12)

#### `std::sequence::Sequence::root`

```nex
root: list<std::sequence::Node<$std::sequence::Sequence::T>>
```

[Source `@std/sequence.nex:13`](../lib/sequence.nex#L13)

### `std::sequence::empty`

```nex
pub fn empty<T>() -> Sequence<T>
```

[Source `@std/sequence.nex:109`](../lib/sequence.nex#L109)

### `std::sequence::get`

```nex
pub fn get<T>(sequence: Sequence<T>, index: i64) -> result<T>
```

[Source `@std/sequence.nex:161`](../lib/sequence.nex#L161)

### `std::sequence::height`

```nex
pub fn height<T>(sequence: Sequence<T>) -> i64
```

[Source `@std/sequence.nex:118`](../lib/sequence.nex#L118)

### `std::sequence::is_empty`

```nex
pub fn is_empty<T>(sequence: Sequence<T>) -> bool
```

[Source `@std/sequence.nex:115`](../lib/sequence.nex#L115)

### `std::sequence::items`

```nex
pub fn items<T>(sequence: Sequence<T>) -> list<T>
```

[Source `@std/sequence.nex:200`](../lib/sequence.nex#L200)

### `std::sequence::peek_back`

```nex
pub fn peek_back<T>(sequence: Sequence<T>) -> result<T>
```

[Source `@std/sequence.nex:137`](../lib/sequence.nex#L137)

### `std::sequence::peek_front`

```nex
pub fn peek_front<T>(sequence: Sequence<T>) -> result<T>
```

[Source `@std/sequence.nex:127`](../lib/sequence.nex#L127)

### `std::sequence::pop_back`

```nex
pub fn pop_back<T>(sequence: Sequence<T>) -> result<Popped<T>>
```

[Source `@std/sequence.nex:154`](../lib/sequence.nex#L154)

### `std::sequence::pop_front`

```nex
pub fn pop_front<T>(sequence: Sequence<T>) -> result<Popped<T>>
```

[Source `@std/sequence.nex:147`](../lib/sequence.nex#L147)

### `std::sequence::push_back`

```nex
pub fn push_back<T>(sequence: Sequence<T>, value: T) -> Sequence<T>
```

[Source `@std/sequence.nex:124`](../lib/sequence.nex#L124)

### `std::sequence::push_front`

```nex
pub fn push_front<T>(sequence: Sequence<T>, value: T) -> Sequence<T>
```

[Source `@std/sequence.nex:121`](../lib/sequence.nex#L121)

### `std::sequence::replace`

```nex
pub fn replace<T>(sequence: Sequence<T>, index: i64, value: T) -> result<Sequence<T>>
```

[Source `@std/sequence.nex:182`](../lib/sequence.nex#L182)

### `std::sequence::size`

```nex
pub fn size<T>(sequence: Sequence<T>) -> i64
```

[Source `@std/sequence.nex:112`](../lib/sequence.nex#L112)

### `std::sequence::validate`

```nex
pub fn validate<T>(sequence: Sequence<T>) -> bool
```

[Source `@std/sequence.nex:242`](../lib/sequence.nex#L242)

## `std::set`

Import from `std/set.nex`.

### `std::set::Set`

```nex
pub struct Set<T>
```

[Source `@std/set.nex:5`](../lib/set.nex#L5)

#### `std::set::Set::items`

```nex
items: list<$std::set::Set::T>
```

[Source `@std/set.nex:6`](../lib/set.nex#L6)

### `std::set::add`

```nex
pub fn add<T>(set: Set<T>, value: T) -> Set<T>
```

[Source `@std/set.nex:13`](../lib/set.nex#L13)

### `std::set::difference`

```nex
pub fn difference<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/set.nex:67`](../lib/set.nex#L67)

### `std::set::empty`

```nex
pub fn empty<T>() -> Set<T>
```

[Source `@std/set.nex:9`](../lib/set.nex#L9)

### `std::set::has`

```nex
pub fn has<T>(set: Set<T>, value: T) -> bool
```

[Source `@std/set.nex:24`](../lib/set.nex#L24)

### `std::set::intersection`

```nex
pub fn intersection<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/set.nex:55`](../lib/set.nex#L55)

### `std::set::items`

```nex
pub fn items<T>(set: Set<T>) -> list<T>
```

[Source `@std/set.nex:79`](../lib/set.nex#L79)

### `std::set::remove`

```nex
pub fn remove<T>(set: Set<T>, value: T) -> Set<T>
```

[Source `@std/set.nex:35`](../lib/set.nex#L35)

### `std::set::size`

```nex
pub fn size<T>(set: Set<T>) -> i64
```

[Source `@std/set.nex:83`](../lib/set.nex#L83)

### `std::set::union`

```nex
pub fn union<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/set.nex:45`](../lib/set.nex#L45)

## `std::sql`

Parameterized SQL and typed rows for native applications.

Import from `std/sql.nex`.

### `std::sql::Column`

```nex
pub struct Column
```

The SQL result alias and its value.

[Source `@std/sql.nex:15`](../lib/sql.nex#L15)

#### `std::sql::Column::name`

```nex
name: str
```

[Source `@std/sql.nex:16`](../lib/sql.nex#L16)

#### `std::sql::Column::value`

```nex
value: std::sql::Value
```

[Source `@std/sql.nex:17`](../lib/sql.nex#L17)

### `std::sql::Cursor`

```nex
pub server resource Cursor
```

An incremental reader holding a read-only database snapshot.

[Source `@std/sql.nex:157`](../lib/sql.nex#L157)

### `std::sql::Database`

```nex
pub enum Database
```

Select the host-configured SQLite or PostgreSQL database.

[Source `@std/sql.nex:148`](../lib/sql.nex#L148)

#### `std::sql::Database::SQLite`

```nex
SQLite()
```

[Source `@std/sql.nex:149`](../lib/sql.nex#L149)

#### `std::sql::Database::PostgreSQL`

```nex
PostgreSQL()
```

[Source `@std/sql.nex:150`](../lib/sql.nex#L150)

### `std::sql::Listener`

```nex
pub server resource Listener
```

A dedicated PostgreSQL session owned by the current task scope, outside the query pool.

[Source `@std/sql.nex:226`](../lib/sql.nex#L226)

### `std::sql::Notification`

```nex
pub struct Notification
```

One PostgreSQL notification. The PID identifies the sending backend.

[Source `@std/sql.nex:229`](../lib/sql.nex#L229)

#### `std::sql::Notification::channel`

```nex
channel: str
```

[Source `@std/sql.nex:230`](../lib/sql.nex#L230)

#### `std::sql::Notification::payload`

```nex
payload: str
```

[Source `@std/sql.nex:231`](../lib/sql.nex#L231)

#### `std::sql::Notification::pid`

```nex
pid: i64
```

[Source `@std/sql.nex:232`](../lib/sql.nex#L232)

### `std::sql::Transaction`

```nex
pub server resource Transaction
```

A database transaction owned by the current structured task scope.

[Source `@std/sql.nex:154`](../lib/sql.nex#L154)

### `std::sql::Value`

```nex
pub enum Value
```

SQL NULL, boolean, integer, real, UTF-8 text or binary data.

[Source `@std/sql.nex:5`](../lib/sql.nex#L5)

#### `std::sql::Value::Null`

```nex
Null()
```

[Source `@std/sql.nex:6`](../lib/sql.nex#L6)

#### `std::sql::Value::Boolean`

```nex
Boolean(value: bool)
```

[Source `@std/sql.nex:7`](../lib/sql.nex#L7)

#### `std::sql::Value::Integer`

```nex
Integer(value: i64)
```

[Source `@std/sql.nex:8`](../lib/sql.nex#L8)

#### `std::sql::Value::Real`

```nex
Real(value: f64)
```

[Source `@std/sql.nex:9`](../lib/sql.nex#L9)

#### `std::sql::Value::Text`

```nex
Text(value: str)
```

[Source `@std/sql.nex:10`](../lib/sql.nex#L10)

#### `std::sql::Value::Blob`

```nex
Blob(value: bytes)
```

[Source `@std/sql.nex:11`](../lib/sql.nex#L11)

### `std::sql::begin`

```nex
pub server fn begin(database: Database, timeout_ms: i64) -> result<Transaction> !{task, db}
```

Begin a read-write transaction. Ownership cleanup rolls back an unfinished transaction.

[Source `@std/sql.nex:180`](../lib/sql.nex#L180)

### `std::sql::blob`

```nex
pub fn blob(row: list<Column>, name: str) -> result<bytes>
```

Read an arbitrary binary column.

[Source `@std/sql.nex:78`](../lib/sql.nex#L78)

### `std::sql::boolean`

```nex
pub fn boolean(row: list<Column>, name: str) -> result<bool>
```

Read a boolean column. SQLite represents booleans as integers 0 and 1.

[Source `@std/sql.nex:58`](../lib/sql.nex#L58)

### `std::sql::close_cursor`

```nex
pub server fn close_cursor(cursor: Cursor, timeout_ms: i64) -> result<bool> !{task, db}
```

Release a cursor early. Its task scope also releases abandoned cursors.

[Source `@std/sql.nex:221`](../lib/sql.nex#L221)

### `std::sql::close_listener`

```nex
pub server fn close_listener(listener: Listener, timeout_ms: i64) -> result<bool> !{task, db}
```

Close a subscription early. The owning task scope also releases it on exit.

[Source `@std/sql.nex:246`](../lib/sql.nex#L246)

### `std::sql::column`

```nex
pub fn column(row: list<Column>, name: str) -> result<Value>
```

Find one unambiguously named column in a row.

[Source `@std/sql.nex:21`](../lib/sql.nex#L21)

### `std::sql::commit`

```nex
pub server fn commit(transaction: Transaction, timeout_ms: i64) -> result<bool> !{task, db}
```

Commit and release the transaction.

[Source `@std/sql.nex:201`](../lib/sql.nex#L201)

### `std::sql::cursor_next`

```nex
pub server fn cursor_next(cursor: Cursor, maximum: i64, timeout_ms: i64) -> result<list<list<Column>>> !{task, db}
```

Read 1..128 rows at a time. An empty list marks the end of the stream.

[Source `@std/sql.nex:216`](../lib/sql.nex#L216)

### `std::sql::decode_rows`

```nex
pub fn decode_rows<T>(rows: list<list<Column>>, decode: fn(list<Column>) -> result<T> !{? E}) -> result<list<T>> !{? E}
```

Convert each row using an explicitly typed decoder.

[Source `@std/sql.nex:96`](../lib/sql.nex#L96)

### `std::sql::integer`

```nex
pub fn integer(row: list<Column>, name: str) -> result<i64>
```

Read an integer column without converting strings or real numbers.

[Source `@std/sql.nex:40`](../lib/sql.nex#L40)

### `std::sql::is_null`

```nex
pub fn is_null(row: list<Column>, name: str) -> result<bool>
```

Test whether the named column is SQL NULL.

[Source `@std/sql.nex:87`](../lib/sql.nex#L87)

### `std::sql::notification_next`

```nex
pub server fn notification_next(listener: Listener, timeout_ms: i64) -> result<Notification> !{task, db}
```

Wait for one notification. E_SQL_TIMEOUT leaves the subscription usable.

[Source `@std/sql.nex:241`](../lib/sql.nex#L241)

### `std::sql::open_cursor`

```nex
pub server fn open_cursor(database: Database, statement: str, params: list<Value>, timeout_ms: i64) -> result<Cursor> !{task, db}
```

Start one parameterized read-only query and retain its incremental reader.

[Source `@std/sql.nex:211`](../lib/sql.nex#L211)

### `std::sql::postgres_execute`

```nex
pub server fn postgres_execute(statement: str, params: list<Value>) -> result<i64> !{db}
```

Execute one PostgreSQL statement with $1, $2, ... parameters.

[Source `@std/sql.nex:123`](../lib/sql.nex#L123)

### `std::sql::postgres_execute_async`

```nex
pub server fn postgres_execute_async(statement: str, params: list<Value>, timeout_ms: i64) -> result<i64> !{task, db}
```

Execute one PostgreSQL write outside the scheduler thread.

[Source `@std/sql.nex:165`](../lib/sql.nex#L165)

### `std::sql::postgres_listen`

```nex
pub server fn postgres_listen(name: str, timeout_ms: i64) -> result<Listener> !{task, db}
```

Subscribe to a case-sensitive ASCII channel. Returns after LISTEN takes effect.

[Source `@std/sql.nex:236`](../lib/sql.nex#L236)

### `std::sql::postgres_migrate`

```nex
pub server fn postgres_migrate(version: i64, statements: list<str>) -> result<bool> !{db}
```

Apply one numbered PostgreSQL migration atomically. An already applied identical migration returns false.

[Source `@std/sql.nex:133`](../lib/sql.nex#L133)

### `std::sql::postgres_migrate_async`

```nex
pub server fn postgres_migrate_async(version: i64, statements: list<str>, timeout_ms: i64) -> result<bool> !{task, db}
```

Apply an atomic PostgreSQL migration outside the scheduler thread.

[Source `@std/sql.nex:175`](../lib/sql.nex#L175)

### `std::sql::postgres_notify`

```nex
pub server fn postgres_notify(transaction: Transaction, name: str, payload: str, timeout_ms: i64) -> result<bool> !{task, db}
```

Send a notification when the given PostgreSQL transaction commits.

[Source `@std/sql.nex:251`](../lib/sql.nex#L251)

### `std::sql::postgres_query`

```nex
pub server fn postgres_query(statement: str, params: list<Value>) -> result<list<list<Column>>> !{db}
```

Run one PostgreSQL statement in a read-only transaction.

[Source `@std/sql.nex:128`](../lib/sql.nex#L128)

### `std::sql::postgres_query_async`

```nex
pub server fn postgres_query_async(statement: str, params: list<Value>, timeout_ms: i64) -> result<list<list<Column>>> !{task, db}
```

Run one read-only PostgreSQL query on the task I/O pool, with a deadline in milliseconds.

[Source `@std/sql.nex:143`](../lib/sql.nex#L143)

### `std::sql::postgres_returning`

```nex
pub server fn postgres_returning(transaction: Transaction, statement: str, params: list<Value>, timeout_ms: i64) -> result<list<list<Column>>> !{task, db}
```

Execute a PostgreSQL INSERT, UPDATE or DELETE with RETURNING in an open transaction.
Use one parameterized statement without a trailing semicolon. The caller commits or rolls back.

[Source `@std/sql.nex:191`](../lib/sql.nex#L191)

### `std::sql::real`

```nex
pub fn real(row: list<Column>, name: str) -> result<f64>
```

Read a finite real column.

[Source `@std/sql.nex:49`](../lib/sql.nex#L49)

### `std::sql::rollback`

```nex
pub server fn rollback(transaction: Transaction, timeout_ms: i64) -> result<bool> !{task, db}
```

Roll back and release the transaction.

[Source `@std/sql.nex:206`](../lib/sql.nex#L206)

### `std::sql::sqlite_execute`

```nex
pub server fn sqlite_execute(statement: str, params: list<Value>) -> result<i64> !{db}
```

Execute one SQLite statement with positional ? parameters. Return the affected row count.

[Source `@std/sql.nex:108`](../lib/sql.nex#L108)

### `std::sql::sqlite_execute_async`

```nex
pub server fn sqlite_execute_async(statement: str, params: list<Value>, timeout_ms: i64) -> result<i64> !{task, db}
```

Execute one SQLite write outside the scheduler thread.

[Source `@std/sql.nex:160`](../lib/sql.nex#L160)

### `std::sql::sqlite_migrate`

```nex
pub server fn sqlite_migrate(version: i64, statements: list<str>) -> result<bool> !{db}
```

Apply one numbered SQLite migration atomically. An already applied identical migration returns false.

[Source `@std/sql.nex:118`](../lib/sql.nex#L118)

### `std::sql::sqlite_migrate_async`

```nex
pub server fn sqlite_migrate_async(version: i64, statements: list<str>, timeout_ms: i64) -> result<bool> !{task, db}
```

Apply an atomic SQLite migration outside the scheduler thread.

[Source `@std/sql.nex:170`](../lib/sql.nex#L170)

### `std::sql::sqlite_query`

```nex
pub server fn sqlite_query(statement: str, params: list<Value>) -> result<list<list<Column>>> !{db}
```

Run one read-only SQLite statement with positional ? parameters.

[Source `@std/sql.nex:113`](../lib/sql.nex#L113)

### `std::sql::sqlite_query_async`

```nex
pub server fn sqlite_query_async(statement: str, params: list<Value>, timeout_ms: i64) -> result<list<list<Column>>> !{task, db}
```

Run one read-only SQLite query on the task I/O pool, with a deadline in milliseconds.

[Source `@std/sql.nex:138`](../lib/sql.nex#L138)

### `std::sql::text`

```nex
pub fn text(row: list<Column>, name: str) -> result<str>
```

Read a UTF-8 text column.

[Source `@std/sql.nex:69`](../lib/sql.nex#L69)

### `std::sql::tx_execute`

```nex
pub server fn tx_execute(transaction: Transaction, statement: str, params: list<Value>, timeout_ms: i64) -> result<i64> !{task, db}
```

Apply one statement within the transaction. An execution failure aborts the transaction.

[Source `@std/sql.nex:196`](../lib/sql.nex#L196)

### `std::sql::tx_query`

```nex
pub server fn tx_query(transaction: Transaction, statement: str, params: list<Value>, timeout_ms: i64) -> result<list<list<Column>>> !{task, db}
```

Query on the connection retained by the transaction, including its own writes.

[Source `@std/sql.nex:185`](../lib/sql.nex#L185)

## `std::stack`

Import from `std/stack.nex`.

### `std::stack::Popped`

```nex
pub struct Popped<T>
```

[Source `@std/stack.nex:9`](../lib/stack.nex#L9)

#### `std::stack::Popped::stack`

```nex
stack: std::stack::Stack<$std::stack::Popped::T>
```

[Source `@std/stack.nex:10`](../lib/stack.nex#L10)

#### `std::stack::Popped::value`

```nex
value: $std::stack::Popped::T
```

[Source `@std/stack.nex:11`](../lib/stack.nex#L11)

### `std::stack::Stack`

```nex
pub struct Stack<T>
```

[Source `@std/stack.nex:6`](../lib/stack.nex#L6)

#### `std::stack::Stack::items`

```nex
items: list<$std::stack::Stack::T>
```

[Source `@std/stack.nex:7`](../lib/stack.nex#L7)

### `std::stack::empty`

```nex
pub fn empty<T>() -> Stack<T>
```

[Source `@std/stack.nex:14`](../lib/stack.nex#L14)

### `std::stack::is_empty`

```nex
pub fn is_empty<T>(stack: Stack<T>) -> bool
```

[Source `@std/stack.nex:47`](../lib/stack.nex#L47)

### `std::stack::peek`

```nex
pub fn peek<T>(stack: Stack<T>) -> result<T>
```

[Source `@std/stack.nex:36`](../lib/stack.nex#L36)

### `std::stack::pop`

```nex
pub fn pop<T>(stack: Stack<T>) -> result<Popped<T>>
```

[Source `@std/stack.nex:22`](../lib/stack.nex#L22)

### `std::stack::push_value`

```nex
pub fn push_value<T>(stack: Stack<T>, value: T) -> Stack<T>
```

[Source `@std/stack.nex:18`](../lib/stack.nex#L18)

### `std::stack::size`

```nex
pub fn size<T>(stack: Stack<T>) -> i64
```

[Source `@std/stack.nex:43`](../lib/stack.nex#L43)

## `std::storage`

Growable packed vectors and reusable containers with one execution owner.

Import from `std/storage.nex`.

### `std::storage::Arena`

```nex
pub struct Arena
```

Reusable offset-based scratch storage.

[Source `@std/storage.nex:29`](../lib/storage.nex#L29)

#### `std::storage::Arena::owner`

```nex
owner: cell<i64>
```

[Source `@std/storage.nex:30`](../lib/storage.nex#L30)

### `std::storage::Deque`

```nex
pub struct Deque
```

Double-ended integer queue.

[Source `@std/storage.nex:24`](../lib/storage.nex#L24)

#### `std::storage::Deque::owner`

```nex
owner: cell<i64>
```

[Source `@std/storage.nex:25`](../lib/storage.nex#L25)

### `std::storage::IntMap`

```nex
pub struct IntMap
```

Mutable signed key and value table.

[Source `@std/storage.nex:19`](../lib/storage.nex#L19)

#### `std::storage::IntMap::owner`

```nex
owner: cell<i64>
```

[Source `@std/storage.nex:20`](../lib/storage.nex#L20)

### `std::storage::Row4`

```nex
pub struct Row4
```

Four binary32 components stored in a single row.

[Source `@std/storage.nex:11`](../lib/storage.nex#L11)

#### `std::storage::Row4::x`

```nex
x: f64
```

[Source `@std/storage.nex:12`](../lib/storage.nex#L12)

#### `std::storage::Row4::y`

```nex
y: f64
```

[Source `@std/storage.nex:13`](../lib/storage.nex#L13)

#### `std::storage::Row4::z`

```nex
z: f64
```

[Source `@std/storage.nex:14`](../lib/storage.nex#L14)

#### `std::storage::Row4::w`

```nex
w: f64
```

[Source `@std/storage.nex:15`](../lib/storage.nex#L15)

### `std::storage::Vector`

```nex
pub struct Vector<T>
```

Storage is owned by the invocation. Copies share one cell and lifetime.

[Source `@std/storage.nex:6`](../lib/storage.nex#L6)

#### `std::storage::Vector::owner`

```nex
owner: cell<i64>
```

[Source `@std/storage.nex:7`](../lib/storage.nex#L7)

### `std::storage::arena`

```nex
pub fn arena(capacity: i64) -> result<Arena> !{state}
```

Create empty Arena storage with a starting capacity.

[Source `@std/storage.nex:275`](../lib/storage.nex#L275)

### `std::storage::arena_alloc`

```nex
pub fn arena_alloc(v: Arena, size: i64, alignment: i64) -> result<i64> !{state}
```

Reserve zeroed bytes with an aligned offset. Alignment must be a power of two through 4096.

[Source `@std/storage.nex:295`](../lib/storage.nex#L295)

### `std::storage::arena_close`

```nex
pub fn arena_close(v: Arena) -> result<bool> !{state}
```

Release storage and close aliases.

[Source `@std/storage.nex:290`](../lib/storage.nex#L290)

### `std::storage::arena_freeze`

```nex
pub fn arena_freeze(v: Arena) -> result<bytes> !{state}
```

Publish all allocated bytes including zero padding and invalidate offsets.

[Source `@std/storage.nex:310`](../lib/storage.nex#L310)

### `std::storage::arena_get`

```nex
pub fn arena_get(v: Arena, index: i64) -> result<i64> !{state}
```

Read an allocated byte.

[Source `@std/storage.nex:300`](../lib/storage.nex#L300)

### `std::storage::arena_length`

```nex
pub fn arena_length(v: Arena) -> result<i64> !{state}
```

Count live entries or bytes.

[Source `@std/storage.nex:280`](../lib/storage.nex#L280)

### `std::storage::arena_put`

```nex
pub fn arena_put(v: Arena, index: i64, value: i64) -> result<bool> !{state}
```

Set an allocated byte.

[Source `@std/storage.nex:305`](../lib/storage.nex#L305)

### `std::storage::arena_reset`

```nex
pub fn arena_reset(v: Arena) -> result<bool> !{state}
```

Clear the contents and keep capacity.

[Source `@std/storage.nex:285`](../lib/storage.nex#L285)

### `std::storage::back`

```nex
pub fn back(v: Deque) -> result<i64> !{state}
```

Read the back without removal.

[Source `@std/storage.nex:270`](../lib/storage.nex#L270)

### `std::storage::capacity`

```nex
pub fn capacity<T>(v: Vector<T>) -> result<i64> !{state}
```

Number of slots available before growth.

[Source `@std/storage.nex:50`](../lib/storage.nex#L50)

### `std::storage::clear`

```nex
pub fn clear<T>(v: Vector<T>) -> result<bool> !{state}
```

Drop initialized elements and keep the allocation.

[Source `@std/storage.nex:55`](../lib/storage.nex#L55)

### `std::storage::close`

```nex
pub fn close<T>(v: Vector<T>) -> result<bool> !{state}
```

Release the owner and invalidate aliases.

[Source `@std/storage.nex:60`](../lib/storage.nex#L60)

### `std::storage::component`

```nex
pub fn component(v: Vector<Row4>, row: i64, column: i64) -> result<f64> !{state}
```

Read one component without materializing the row.

[Source `@std/storage.nex:175`](../lib/storage.nex#L175)

### `std::storage::deque`

```nex
pub fn deque(capacity: i64) -> result<Deque> !{state}
```

Create empty Deque storage with a starting capacity.

[Source `@std/storage.nex:225`](../lib/storage.nex#L225)

### `std::storage::deque_close`

```nex
pub fn deque_close(v: Deque) -> result<bool> !{state}
```

Release storage and close aliases.

[Source `@std/storage.nex:240`](../lib/storage.nex#L240)

### `std::storage::deque_length`

```nex
pub fn deque_length(v: Deque) -> result<i64> !{state}
```

Count live entries or bytes.

[Source `@std/storage.nex:230`](../lib/storage.nex#L230)

### `std::storage::deque_reset`

```nex
pub fn deque_reset(v: Deque) -> result<bool> !{state}
```

Clear the contents and keep capacity.

[Source `@std/storage.nex:235`](../lib/storage.nex#L235)

### `std::storage::emplace4`

```nex
pub fn emplace4(v: Vector<Row4>, x: f64, y: f64, z: f64, w: f64) -> result<i64> !{state}
```

Validate and construct a 16-byte row directly at the end of a vector.

[Source `@std/storage.nex:170`](../lib/storage.nex#L170)

### `std::storage::freeze_f32`

```nex
pub fn freeze_f32(v: Vector<d::F32>) -> result<d::F32> !{state}
```

Move the F32 buffer into immutable storage and close all aliases.

[Source `@std/storage.nex:85`](../lib/storage.nex#L85)

### `std::storage::freeze_i32`

```nex
pub fn freeze_i32(v: Vector<d::I32>) -> result<d::I32> !{state}
```

Move the I32 buffer into immutable storage and close all aliases.

[Source `@std/storage.nex:110`](../lib/storage.nex#L110)

### `std::storage::freeze_i8`

```nex
pub fn freeze_i8(v: Vector<d::I8>) -> result<d::I8> !{state}
```

Move the I8 buffer into immutable storage and close all aliases.

[Source `@std/storage.nex:160`](../lib/storage.nex#L160)

### `std::storage::freeze_rows4`

```nex
pub fn freeze_rows4(v: Vector<Row4>) -> result<d::F32> !{state}
```

Transfer the rows as a contiguous row-major F32 array.

[Source `@std/storage.nex:180`](../lib/storage.nex#L180)

### `std::storage::freeze_u8`

```nex
pub fn freeze_u8(v: Vector<d::U8>) -> result<d::U8> !{state}
```

Move the U8 buffer into immutable storage and close all aliases.

[Source `@std/storage.nex:135`](../lib/storage.nex#L135)

### `std::storage::front`

```nex
pub fn front(v: Deque) -> result<i64> !{state}
```

Read the front without removal.

[Source `@std/storage.nex:255`](../lib/storage.nex#L255)

### `std::storage::get_f32`

```nex
pub fn get_f32(v: Vector<d::F32>, index: i64) -> result<f64> !{state}
```

Read a checked F32 element.

[Source `@std/storage.nex:75`](../lib/storage.nex#L75)

### `std::storage::get_i32`

```nex
pub fn get_i32(v: Vector<d::I32>, index: i64) -> result<i64> !{state}
```

Read a checked I32 element.

[Source `@std/storage.nex:100`](../lib/storage.nex#L100)

### `std::storage::get_i8`

```nex
pub fn get_i8(v: Vector<d::I8>, index: i64) -> result<i64> !{state}
```

Read a checked I8 element.

[Source `@std/storage.nex:150`](../lib/storage.nex#L150)

### `std::storage::get_u8`

```nex
pub fn get_u8(v: Vector<d::U8>, index: i64) -> result<i64> !{state}
```

Read a checked U8 element.

[Source `@std/storage.nex:125`](../lib/storage.nex#L125)

### `std::storage::int_map`

```nex
pub fn int_map(capacity: i64) -> result<IntMap> !{state}
```

Create empty IntMap storage with a starting capacity.

[Source `@std/storage.nex:185`](../lib/storage.nex#L185)

### `std::storage::length`

```nex
pub fn length<T>(v: Vector<T>) -> result<i64> !{state}
```

Number of initialized elements.

[Source `@std/storage.nex:45`](../lib/storage.nex#L45)

### `std::storage::map_close`

```nex
pub fn map_close(v: IntMap) -> result<bool> !{state}
```

Release storage and close aliases.

[Source `@std/storage.nex:200`](../lib/storage.nex#L200)

### `std::storage::map_erase`

```nex
pub fn map_erase(v: IntMap, key: i64) -> result<bool> !{state}
```

Remove a key and report whether it existed.

[Source `@std/storage.nex:215`](../lib/storage.nex#L215)

### `std::storage::map_get`

```nex
pub fn map_get(v: IntMap, key: i64) -> result<i64> !{state}
```

Read a value or report E_NOT_FOUND.

[Source `@std/storage.nex:210`](../lib/storage.nex#L210)

### `std::storage::map_has`

```nex
pub fn map_has(v: IntMap, key: i64) -> result<bool> !{state}
```

Test key membership.

[Source `@std/storage.nex:220`](../lib/storage.nex#L220)

### `std::storage::map_length`

```nex
pub fn map_length(v: IntMap) -> result<i64> !{state}
```

Count live entries or bytes.

[Source `@std/storage.nex:190`](../lib/storage.nex#L190)

### `std::storage::map_reset`

```nex
pub fn map_reset(v: IntMap) -> result<bool> !{state}
```

Clear the contents and keep capacity.

[Source `@std/storage.nex:195`](../lib/storage.nex#L195)

### `std::storage::map_set`

```nex
pub fn map_set(v: IntMap, key: i64, value: i64) -> result<bool> !{state}
```

Return true on insertion and false on replacement.

[Source `@std/storage.nex:205`](../lib/storage.nex#L205)

### `std::storage::pop_back`

```nex
pub fn pop_back(v: Deque) -> result<i64> !{state}
```

Remove from the back or report E_EMPTY.

[Source `@std/storage.nex:265`](../lib/storage.nex#L265)

### `std::storage::pop_front`

```nex
pub fn pop_front(v: Deque) -> result<i64> !{state}
```

Remove from the front or report E_EMPTY.

[Source `@std/storage.nex:250`](../lib/storage.nex#L250)

### `std::storage::push_back`

```nex
pub fn push_back(v: Deque, value: i64) -> result<bool> !{state}
```

Insert at the back.

[Source `@std/storage.nex:260`](../lib/storage.nex#L260)

### `std::storage::push_f32`

```nex
pub fn push_f32(v: Vector<d::F32>, value: f64) -> result<i64> !{state}
```

Append a checked F32 value and return its position.

[Source `@std/storage.nex:70`](../lib/storage.nex#L70)

### `std::storage::push_front`

```nex
pub fn push_front(v: Deque, value: i64) -> result<bool> !{state}
```

Insert at the front.

[Source `@std/storage.nex:245`](../lib/storage.nex#L245)

### `std::storage::push_i32`

```nex
pub fn push_i32(v: Vector<d::I32>, value: i64) -> result<i64> !{state}
```

Append a checked I32 value and return its position.

[Source `@std/storage.nex:95`](../lib/storage.nex#L95)

### `std::storage::push_i8`

```nex
pub fn push_i8(v: Vector<d::I8>, value: i64) -> result<i64> !{state}
```

Append a checked I8 value and return its position.

[Source `@std/storage.nex:145`](../lib/storage.nex#L145)

### `std::storage::push_u8`

```nex
pub fn push_u8(v: Vector<d::U8>, value: i64) -> result<i64> !{state}
```

Append a checked U8 value and return its position.

[Source `@std/storage.nex:120`](../lib/storage.nex#L120)

### `std::storage::put_f32`

```nex
pub fn put_f32(v: Vector<d::F32>, index: i64, value: f64) -> result<bool> !{state}
```

Update one F32 element without rebuilding the vector.

[Source `@std/storage.nex:80`](../lib/storage.nex#L80)

### `std::storage::put_i32`

```nex
pub fn put_i32(v: Vector<d::I32>, index: i64, value: i64) -> result<bool> !{state}
```

Update one I32 element without rebuilding the vector.

[Source `@std/storage.nex:105`](../lib/storage.nex#L105)

### `std::storage::put_i8`

```nex
pub fn put_i8(v: Vector<d::I8>, index: i64, value: i64) -> result<bool> !{state}
```

Update one I8 element without rebuilding the vector.

[Source `@std/storage.nex:155`](../lib/storage.nex#L155)

### `std::storage::put_u8`

```nex
pub fn put_u8(v: Vector<d::U8>, index: i64, value: i64) -> result<bool> !{state}
```

Update one U8 element without rebuilding the vector.

[Source `@std/storage.nex:130`](../lib/storage.nex#L130)

### `std::storage::reserve`

```nex
pub fn reserve<T>(v: Vector<T>, capacity: i64) -> result<bool> !{state}
```

Reserve at least this many elements without changing length.

[Source `@std/storage.nex:40`](../lib/storage.nex#L40)

### `std::storage::rows4_f32`

```nex
pub fn rows4_f32(capacity: i64) -> result<Vector<Row4>> !{state}
```

Reserve rows of four binary32 components each.

[Source `@std/storage.nex:165`](../lib/storage.nex#L165)

### `std::storage::vector_f32`

```nex
pub fn vector_f32(capacity: i64) -> result<Vector<d::F32>> !{state}
```

Allocate an empty F32 vector with the requested initial capacity.

[Source `@std/storage.nex:65`](../lib/storage.nex#L65)

### `std::storage::vector_i32`

```nex
pub fn vector_i32(capacity: i64) -> result<Vector<d::I32>> !{state}
```

Allocate an empty I32 vector with the requested initial capacity.

[Source `@std/storage.nex:90`](../lib/storage.nex#L90)

### `std::storage::vector_i8`

```nex
pub fn vector_i8(capacity: i64) -> result<Vector<d::I8>> !{state}
```

Allocate an empty I8 vector with the requested initial capacity.

[Source `@std/storage.nex:140`](../lib/storage.nex#L140)

### `std::storage::vector_u8`

```nex
pub fn vector_u8(capacity: i64) -> result<Vector<d::U8>> !{state}
```

Allocate an empty U8 vector with the requested initial capacity.

[Source `@std/storage.nex:115`](../lib/storage.nex#L115)

## `std::tcp`

Import from `std/tcp.nex`.

### `std::tcp::Client`

```nex
pub struct Client
```

[Source `@std/tcp.nex:9`](../lib/tcp.nex#L9)

#### `std::tcp::Client::exchange`

```nex
exchange: server fn(std::tcp::Request)->result<bytes>!{ffi,task}
```

[Source `@std/tcp.nex:10`](../lib/tcp.nex#L10)

### `std::tcp::Request`

```nex
pub struct Request
```

[Source `@std/tcp.nex:3`](../lib/tcp.nex#L3)

#### `std::tcp::Request::endpoint`

```nex
endpoint: str
```

[Source `@std/tcp.nex:4`](../lib/tcp.nex#L4)

#### `std::tcp::Request::body`

```nex
body: bytes
```

[Source `@std/tcp.nex:5`](../lib/tcp.nex#L5)

#### `std::tcp::Request::reply_limit`

```nex
reply_limit: i64
```

[Source `@std/tcp.nex:6`](../lib/tcp.nex#L6)

#### `std::tcp::Request::timeout_ms`

```nex
timeout_ms: i64
```

[Source `@std/tcp.nex:7`](../lib/tcp.nex#L7)

### `std::tcp::client_context`

```nex
pub server fn client_context(exchange: server fn(Request) -> result<bytes> !{task, ffi}) -> Client
```

[Source `@std/tcp.nex:15`](../lib/tcp.nex#L15)

### `std::tcp::execute`

```nex
pub server fn execute(value: Client, request: Request) -> result<bytes> !{task, ffi}
```

[Source `@std/tcp.nex:39`](../lib/tcp.nex#L39)

### `std::tcp::request`

```nex
pub fn request(endpoint: str, body: bytes, reply_limit: i64, timeout_ms: i64) -> Request
```

[Source `@std/tcp.nex:18`](../lib/tcp.nex#L18)

### `std::tcp::validate`

```nex
pub fn validate(value: Request) -> result<bool>
```

[Source `@std/tcp.nex:21`](../lib/tcp.nex#L21)

## `std::text`

Import from `std/text.nex`.

### `std::text::ends_with`

```nex
pub fn ends_with(value: str, suffix: str) -> bool
```

[Source `@std/text.nex:10`](../lib/text.nex#L10)

### `std::text::find`

```nex
pub fn find(value: str, needle: str) -> i64
```

[Source `@std/text.nex:143`](../lib/text.nex#L143)

### `std::text::join`

```nex
pub fn join(values: list<str>, separator: str) -> str
```

[Source `@std/text.nex:29`](../lib/text.nex#L29)

### `std::text::replace`

```nex
pub fn replace(value: str, needle: str, replacement: str) -> str
```

[Source `@std/text.nex:197`](../lib/text.nex#L197)

### `std::text::split`

```nex
pub fn split(value: str, separator: str) -> list<str>
```

[Source `@std/text.nex:181`](../lib/text.nex#L181)

### `std::text::starts_with`

```nex
pub fn starts_with(value: str, prefix: str) -> bool
```

[Source `@std/text.nex:3`](../lib/text.nex#L3)

### `std::text::trim`

```nex
pub fn trim(value: str) -> str
```

[Source `@std/text.nex:224`](../lib/text.nex#L224)

## `std::time`

Gregorian dates, Unix timestamps and elapsed-time measurement.

Import from `std/time.nex`.

### `std::time::Civil`

```nex
pub struct Civil
```

A calendar date and clock time interpreted with an explicit offset.

[Source `@std/time.nex:16`](../lib/time.nex#L16)

#### `std::time::Civil::date`

```nex
date: std::time::Date
```

[Source `@std/time.nex:17`](../lib/time.nex#L17)

#### `std::time::Civil::hour`

```nex
hour: i64
```

[Source `@std/time.nex:18`](../lib/time.nex#L18)

#### `std::time::Civil::minute`

```nex
minute: i64
```

[Source `@std/time.nex:19`](../lib/time.nex#L19)

#### `std::time::Civil::second`

```nex
second: i64
```

[Source `@std/time.nex:20`](../lib/time.nex#L20)

#### `std::time::Civil::nanoseconds`

```nex
nanoseconds: i64
```

[Source `@std/time.nex:21`](../lib/time.nex#L21)

### `std::time::Date`

```nex
pub struct Date
```

A Gregorian calendar date in years 0000 through 9999.

[Source `@std/time.nex:10`](../lib/time.nex#L10)

#### `std::time::Date::year`

```nex
year: i64
```

[Source `@std/time.nex:11`](../lib/time.nex#L11)

#### `std::time::Date::month`

```nex
month: i64
```

[Source `@std/time.nex:12`](../lib/time.nex#L12)

#### `std::time::Date::day`

```nex
day: i64
```

[Source `@std/time.nex:13`](../lib/time.nex#L13)

### `std::time::Instant`

```nex
pub struct Instant
```

An instant on the Unix timescale. Nanoseconds are a fraction from zero through 999999999.

[Source `@std/time.nex:5`](../lib/time.nex#L5)

#### `std::time::Instant::seconds`

```nex
seconds: i64
```

[Source `@std/time.nex:6`](../lib/time.nex#L6)

#### `std::time::Instant::nanoseconds`

```nex
nanoseconds: i64
```

[Source `@std/time.nex:7`](../lib/time.nex#L7)

### `std::time::Tick`

```nex
pub struct Tick
```

A monotonic reading. Compare readings from the same process or browser context.

[Source `@std/time.nex:24`](../lib/time.nex#L24)

#### `std::time::Tick::nanoseconds`

```nex
nanoseconds: i64
```

[Source `@std/time.nex:25`](../lib/time.nex#L25)

### `std::time::at_offset`

```nex
pub fn at_offset(value: Instant, offset_seconds: i64) -> result<Civil>
```

Convert an instant to calendar fields at an offset given in seconds east of UTC.

[Source `@std/time.nex:105`](../lib/time.nex#L105)

### `std::time::date_from_unix_days`

```nex
pub fn date_from_unix_days(days: i64) -> result<Date>
```

Convert the number of days since the Unix epoch to a Gregorian date.

[Source `@std/time.nex:69`](../lib/time.nex#L69)

### `std::time::elapsed`

```nex
pub fn elapsed(start: Tick, finish: Tick) -> result<i64>
```

Measure elapsed time using two ticks from the same process or browser context.

**Parameter `start`** The earlier monotonic reading.

**Parameter `finish`** The later monotonic reading.

**Returns** Elapsed nanoseconds.

**Error `E_CLOCK_ORDER`** The ticks are negative or supplied out of order.

[Source `@std/time.nex:272`](../lib/time.nex#L272)

### `std::time::format_date`

```nex
pub fn format_date(value: Date) -> result<str>
```

Format a Gregorian date as YYYY-MM-DD.

[Source `@std/time.nex:216`](../lib/time.nex#L216)

### `std::time::format_iso8601`

```nex
pub fn format_iso8601(value: Instant, offset_seconds: i64) -> result<str>
```

Format an instant at the given whole-minute UTC offset. A zero offset is written as Z.

[Source `@std/time.nex:222`](../lib/time.nex#L222)

### `std::time::format_utc`

```nex
pub fn format_utc(value: Instant) -> result<str>
```

Format an instant in UTC with a trailing Z.

[Source `@std/time.nex:250`](../lib/time.nex#L250)

### `std::time::from_offset`

```nex
pub fn from_offset(value: Civil, offset_seconds: i64) -> result<Instant>
```

Interpret a civil time at a UTC offset given in seconds east of UTC.

[Source `@std/time.nex:93`](../lib/time.nex#L93)

### `std::time::monotonic`

```nex
pub fn monotonic() -> Tick !{io}
```

Sample the host monotonic clock in nanosecond units.

[Source `@std/time.nex:262`](../lib/time.nex#L262)

### `std::time::now_utc`

```nex
pub fn now_utc() -> Instant !{io}
```

Sample the system wall clock in UTC with millisecond precision.

[Source `@std/time.nex:255`](../lib/time.nex#L255)

### `std::time::parse_date`

```nex
pub fn parse_date(value: str) -> result<Date>
```

Parse four-digit Gregorian dates in YYYY-MM-DD form.

[Source `@std/time.nex:142`](../lib/time.nex#L142)

### `std::time::parse_iso8601`

```nex
pub fn parse_iso8601(value: str) -> result<Instant>
```

Parse a timestamp with seconds and an explicit UTC offset.

**Parameter `value`** A date and time followed by Z or a signed hour and minute offset. The fractional second is optional and accepts one through nine digits.

**Returns** The instant on the Unix timescale.

**Error `E_ISO8601`** The timestamp syntax or fraction is invalid.

**Error `E_DATE`** The calendar date is invalid.

**Error `E_TIME`** The clock time is invalid or uses a leap second.

**Error `E_TIME_OFFSET`** The UTC offset is invalid.

[Source `@std/time.nex:178`](../lib/time.nex#L178)

### `std::time::unix_days`

```nex
pub fn unix_days(value: Date) -> result<i64>
```

Count calendar days from 1970-01-01. Pre-epoch dates return negative values.

[Source `@std/time.nex:53`](../lib/time.nex#L53)

## `std::time_format`

Timestamp conversions that preserve the number of written fractional digits.

Import from `std/time_format.nex`.

### `std::time_format::normalize_iso8601_utc`

```nex
pub fn normalize_iso8601_utc(value: str) -> result<str>
```

Convert an ISO 8601 timestamp to UTC, keeping all written fractional digits.

**Parameter `value`** A timestamp with seconds, Z or ±HH:MM, and an optional 1–9 digit fraction.

**Returns** The UTC timestamp with a trailing Z. A fraction such as .1200 retains all four digits.

**Error `E_ISO8601`** The input is outside the ISO 8601 profile accepted by time::parse_iso8601.

[Source `@std/time_format.nex:11`](../lib/time_format.nex#L11)

## `std::time_zone`

Named IANA zones, fixed offsets, and portable TZif transition data.

Import from `std/time_zone.nex`.

### `std::time_zone::Transition`

```nex
pub struct Transition
```

An offset change at a Unix second. The offset is expressed in seconds east of UTC.

[Source `@std/time_zone.nex:7`](../lib/time_zone.nex#L7)

#### `std::time_zone::Transition::second`

```nex
second: i64
```

[Source `@std/time_zone.nex:8`](../lib/time_zone.nex#L8)

#### `std::time_zone::Transition::offset`

```nex
offset: i64
```

[Source `@std/time_zone.nex:9`](../lib/time_zone.nex#L9)

### `std::time_zone::Zone`

```nex
pub struct Zone
```

A named zone containing an initial offset and an ordered transition table.

[Source `@std/time_zone.nex:12`](../lib/time_zone.nex#L12)

#### `std::time_zone::Zone::name`

```nex
name: str
```

[Source `@std/time_zone.nex:13`](../lib/time_zone.nex#L13)

#### `std::time_zone::Zone::initial_offset`

```nex
initial_offset: i64
```

[Source `@std/time_zone.nex:14`](../lib/time_zone.nex#L14)

#### `std::time_zone::Zone::transitions`

```nex
transitions: list<std::time_zone::Transition>
```

[Source `@std/time_zone.nex:15`](../lib/time_zone.nex#L15)

#### `std::time_zone::Zone::fixed_future`

```nex
fixed_future: bool
```

[Source `@std/time_zone.nex:16`](../lib/time_zone.nex#L16)

### `std::time_zone::fixed_offset`

```nex
pub fn fixed_offset(name: str, offset_seconds: i64) -> result<Zone>
```

Create a fixed-offset zone with a display name.

[Source `@std/time_zone.nex:175`](../lib/time_zone.nex#L175)

### `std::time_zone::format_iana`

```nex
pub server fn format_iana(name: str, value: time::Instant) -> result<str>
```

Format an instant at the whole-minute offset for a named IANA zone.

[Source `@std/time_zone.nex:227`](../lib/time_zone.nex#L227)

### `std::time_zone::format_iso8601`

```nex
pub fn format_iso8601(zone: Zone, value: time::Instant) -> result<str>
```

Format local time at the whole-minute offset selected from the supplied zone.

[Source `@std/time_zone.nex:210`](../lib/time_zone.nex#L210)

### `std::time_zone::iana_local`

```nex
pub server fn iana_local(name: str, value: time::Instant) -> result<time::Civil>
```

Convert an instant to local calendar fields in a named IANA zone.

[Source `@std/time_zone.nex:221`](../lib/time_zone.nex#L221)

### `std::time_zone::iana_offset`

```nex
pub server fn iana_offset(name: str, value: time::Instant) -> result<i64>
```

Use the native ICU database to find the offset in seconds east of UTC for a named IANA zone.

[Source `@std/time_zone.nex:216`](../lib/time_zone.nex#L216)

### `std::time_zone::load_tzif`

```nex
pub server fn load_tzif(name: str, path: str) -> result<Zone> !{fs}
```

Read a TZif file within the configured filesystem scope.

[Source `@std/time_zone.nex:164`](../lib/time_zone.nex#L164)

### `std::time_zone::local_time`

```nex
pub fn local_time(zone: Zone, value: time::Instant) -> result<time::Civil>
```

Convert an instant to local calendar fields with the supplied zone.

[Source `@std/time_zone.nex:204`](../lib/time_zone.nex#L204)

### `std::time_zone::offset_at`

```nex
pub fn offset_at(zone: Zone, value: time::Instant) -> result<i64>
```

Find the offset in seconds east of UTC using the supplied transition table.

[Source `@std/time_zone.nex:183`](../lib/time_zone.nex#L183)

### `std::time_zone::parse_tzif`

```nex
pub fn parse_tzif(name: str, data: bytes) -> result<Zone>
```

Read explicit TZif time-zone transitions from a byte buffer.

[Source `@std/time_zone.nex:128`](../lib/time_zone.nex#L128)

### `std::time_zone::utc`

```nex
pub fn utc() -> Zone
```

Create a zone with a constant zero offset.

[Source `@std/time_zone.nex:170`](../lib/time_zone.nex#L170)

## `std::toml`

TOML 1.0 configuration parsing for native applications.

Import from `std/toml.nex`.

### `std::toml::decode`

```nex
pub server fn decode<T: wire>(value: str) -> result<T>
```

Decode TOML into a caller-provided wire type.

[Source `@std/toml.nex:10`](../lib/toml.nex#L10)

### `std::toml::to_json`

```nex
pub server fn to_json(value: str) -> result<str>
```

Convert TOML to NEX wire JSON. Integers use decimal strings and date/time values become strings.

[Source `@std/toml.nex:5`](../lib/toml.nex#L5)

## `std::ui`

Controlled web widgets. Generate the React adapters with nex ui starter.

Import from `std/ui.nex`.

### `std::ui::Edit`

```nex
pub struct Edit
```

[Source `@std/ui.nex:146`](../lib/ui.nex#L146)

#### `std::ui::Edit::target`

```nex
target: str
```

[Source `@std/ui.nex:147`](../lib/ui.nex#L147)

#### `std::ui::Edit::expected`

```nex
expected: i64
```

[Source `@std/ui.nex:148`](../lib/ui.nex#L148)

#### `std::ui::Edit::value`

```nex
value: str
```

[Source `@std/ui.nex:149`](../lib/ui.nex#L149)

### `std::ui::Field`

```nex
pub struct Field
```

[Source `@std/ui.nex:26`](../lib/ui.nex#L26)

#### `std::ui::Field::id`

```nex
id: str
```

[Source `@std/ui.nex:27`](../lib/ui.nex#L27)

#### `std::ui::Field::label`

```nex
label: str
```

[Source `@std/ui.nex:28`](../lib/ui.nex#L28)

#### `std::ui::Field::initial`

```nex
initial: str
```

[Source `@std/ui.nex:29`](../lib/ui.nex#L29)

#### `std::ui::Field::required`

```nex
required: bool
```

[Source `@std/ui.nex:30`](../lib/ui.nex#L30)

#### `std::ui::Field::limit`

```nex
limit: i64
```

[Source `@std/ui.nex:31`](../lib/ui.nex#L31)

### `std::ui::Form`

```nex
pub struct Form
```

[Source `@std/ui.nex:37`](../lib/ui.nex#L37)

#### `std::ui::Form::draft`

```nex
draft: str
```

[Source `@std/ui.nex:38`](../lib/ui.nex#L38)

#### `std::ui::Form::fields`

```nex
fields: list<std::ui::Field>
```

[Source `@std/ui.nex:39`](../lib/ui.nex#L39)

#### `std::ui::Form::submit`

```nex
submit: str
```

[Source `@std/ui.nex:40`](../lib/ui.nex#L40)

### `std::ui::Input`

```nex
pub struct Input
```

[Source `@std/ui.nex:33`](../lib/ui.nex#L33)

#### `std::ui::Input::id`

```nex
id: str
```

[Source `@std/ui.nex:34`](../lib/ui.nex#L34)

#### `std::ui::Input::value`

```nex
value: str
```

[Source `@std/ui.nex:35`](../lib/ui.nex#L35)

### `std::ui::MapView`

```nex
pub struct MapView
```

[Source `@std/ui.nex:52`](../lib/ui.nex#L52)

#### `std::ui::MapView::tiles`

```nex
tiles: str
```

[Source `@std/ui.nex:53`](../lib/ui.nex#L53)

#### `std::ui::MapView::lon`

```nex
lon: f64
```

[Source `@std/ui.nex:54`](../lib/ui.nex#L54)

#### `std::ui::MapView::lat`

```nex
lat: f64
```

[Source `@std/ui.nex:55`](../lib/ui.nex#L55)

#### `std::ui::MapView::zoom`

```nex
zoom: i64
```

[Source `@std/ui.nex:56`](../lib/ui.nex#L56)

#### `std::ui::MapView::markers`

```nex
markers: list<std::ui::Marker>
```

[Source `@std/ui.nex:57`](../lib/ui.nex#L57)

### `std::ui::Marker`

```nex
pub struct Marker
```

[Source `@std/ui.nex:46`](../lib/ui.nex#L46)

#### `std::ui::Marker::id`

```nex
id: str
```

[Source `@std/ui.nex:47`](../lib/ui.nex#L47)

#### `std::ui::Marker::lon`

```nex
lon: f64
```

[Source `@std/ui.nex:48`](../lib/ui.nex#L48)

#### `std::ui::Marker::lat`

```nex
lat: f64
```

[Source `@std/ui.nex:49`](../lib/ui.nex#L49)

#### `std::ui::Marker::label`

```nex
label: str
```

[Source `@std/ui.nex:50`](../lib/ui.nex#L50)

### `std::ui::Page`

```nex
pub struct Page
```

[Source `@std/ui.nex:11`](../lib/ui.nex#L11)

#### `std::ui::Page::index`

```nex
index: i64
```

[Source `@std/ui.nex:12`](../lib/ui.nex#L12)

#### `std::ui::Page::size`

```nex
size: i64
```

[Source `@std/ui.nex:13`](../lib/ui.nex#L13)

#### `std::ui::Page::filter`

```nex
filter: str
```

[Source `@std/ui.nex:14`](../lib/ui.nex#L14)

### `std::ui::Route`

```nex
pub struct Route
```

[Source `@std/ui.nex:7`](../lib/ui.nex#L7)

#### `std::ui::Route::path`

```nex
path: str
```

[Source `@std/ui.nex:8`](../lib/ui.nex#L8)

#### `std::ui::Route::name`

```nex
name: str
```

[Source `@std/ui.nex:9`](../lib/ui.nex#L9)

### `std::ui::Row`

```nex
pub struct Row
```

[Source `@std/ui.nex:16`](../lib/ui.nex#L16)

#### `std::ui::Row::id`

```nex
id: str
```

[Source `@std/ui.nex:17`](../lib/ui.nex#L17)

#### `std::ui::Row::cells`

```nex
cells: list<str>
```

[Source `@std/ui.nex:18`](../lib/ui.nex#L18)

### `std::ui::Sample`

```nex
pub struct Sample
```

[Source `@std/ui.nex:42`](../lib/ui.nex#L42)

#### `std::ui::Sample::label`

```nex
label: str
```

[Source `@std/ui.nex:43`](../lib/ui.nex#L43)

#### `std::ui::Sample::amount`

```nex
amount: f64
```

[Source `@std/ui.nex:44`](../lib/ui.nex#L44)

### `std::ui::Table`

```nex
pub struct Table
```

[Source `@std/ui.nex:20`](../lib/ui.nex#L20)

#### `std::ui::Table::headers`

```nex
headers: list<str>
```

[Source `@std/ui.nex:21`](../lib/ui.nex#L21)

#### `std::ui::Table::rows`

```nex
rows: list<std::ui::Row>
```

[Source `@std/ui.nex:22`](../lib/ui.nex#L22)

#### `std::ui::Table::page`

```nex
page: std::ui::Page
```

[Source `@std/ui.nex:23`](../lib/ui.nex#L23)

#### `std::ui::Table::total`

```nex
total: i64
```

[Source `@std/ui.nex:24`](../lib/ui.nex#L24)

### `std::ui::chart`

```nex
pub fn chart(label: str, data: list<Sample>) -> web::View
```

Render a labelled bar chart with an accessible tabular fallback.

[Source `@std/ui.nex:132`](../lib/ui.nex#L132)

### `std::ui::form`

```nex
pub fn form(data: Form, on_submit: str) -> web::View
```

The optional draft key must include principal, resource and version. Empty disables storage.

[Source `@std/ui.nex:98`](../lib/ui.nex#L98)

### `std::ui::link`

```nex
pub fn link(label: str, destination: Route) -> web::View
```

Link through the browser history. Handle route events in update().

[Source `@std/ui.nex:74`](../lib/ui.nex#L74)

### `std::ui::locale`

```nex
pub fn locale(code: str, preference: str, action: str, children: list<web::View>) -> web::View
```

Supply the Ant Design locale to a subtree. The action receives the selected locale.

[Source `@std/ui.nex:79`](../lib/ui.nex#L79)

### `std::ui::map_view`

```nex
pub fn map_view(data: MapView, on_select: str) -> web::View
```

Local raster tiles or an empty background. Selection events carry the marker ID.

[Source `@std/ui.nex:137`](../lib/ui.nex#L137)

### `std::ui::outbox`

```nex
pub fn outbox(actor: str, token: str, edit: Edit, sequence: i64, session: bool, action: str) -> web::View
```

Keep one mounted queue per authenticated session. Increment sequence once per edit.
Set sequence to zero to restore pending entries without enqueueing another edit.

[Source `@std/ui.nex:154`](../lib/ui.nex#L154)

### `std::ui::page`

```nex
pub fn page(value: str) -> result<Page>
```

Read a bounded page event and check it on either side of the API.

[Source `@std/ui.nex:89`](../lib/ui.nex#L89)

### `std::ui::print_button`

```nex
pub fn print_button(label: str) -> web::View
```

Print the current document with the host print dialog.

[Source `@std/ui.nex:142`](../lib/ui.nex#L142)

### `std::ui::route`

```nex
pub fn route(path: str, routes: list<Route>) -> result<str>
```

Match an exact local path, ignoring search and fragment. Unknown paths fail closed.

[Source `@std/ui.nex:61`](../lib/ui.nex#L61)

### `std::ui::session`

```nex
pub fn session(csrf: str, label: str, ready: str, logout: str) -> web::View
```

Sign in through the native OIDC server and return a CSRF nonce. Sign out ends the local session.

[Source `@std/ui.nex:171`](../lib/ui.nex#L171)

### `std::ui::session_request`

```nex
pub fn session_request(id: str, method: str, path: str, body: str, csrf: str, action: str, timeout: i64) -> net::Command
```

Explicit same-origin cookie mode. The token is a CSRF nonce from the native OIDC server.

[Source `@std/ui.nex:166`](../lib/ui.nex#L166)

### `std::ui::table`

```nex
pub fn table(data: Table, on_page: str, on_select: str) -> web::View
```

Controlled server page. Only send the visible rows to the browser.

[Source `@std/ui.nex:84`](../lib/ui.nex#L84)

### `std::ui::validate`

```nex
pub fn validate(fields: list<Field>, values: list<Input>) -> result<list<Input>>
```

Reject missing, extra, duplicate and invalid fields. Use a server-owned schema on the server.

[Source `@std/ui.nex:103`](../lib/ui.nex#L103)

## `std::unicode`

Unicode normalization and locale-aware collation through native ICU.

Import from `std/unicode.nex`.

### `std::unicode::compare`

```nex
pub server fn compare(left: str, right: str, locale: str) -> result<i64>
```

Compare two strings using an explicit BCP 47 locale. The sign indicates the resulting order.

[Source `@std/unicode.nex:10`](../lib/unicode.nex#L10)

### `std::unicode::normalize`

```nex
pub server fn normalize(value: str, form: str) -> result<str>
```

Normalize a string to NFC, NFD, NFKC or NFKD.

[Source `@std/unicode.nex:5`](../lib/unicode.nex#L5)

## `std::uuid`

UUID version 4 generation and canonical formatting.

Import from `std/uuid.nex`.

### `std::uuid::v4`

```nex
pub server fn v4() -> result<str> !{io}
```

Generate a UUIDv4 using operating-system random bytes.

[Source `@std/uuid.nex:25`](../lib/uuid.nex#L25)

### `std::uuid::v4_from_bytes`

```nex
pub fn v4_from_bytes(source: bytes) -> result<str>
```

Format 16 bytes as a UUIDv4 after setting its required version and variant bits.

[Source `@std/uuid.nex:8`](../lib/uuid.nex#L8)

## `std::web`

Import from `std/web.nex`.

### `std::web::Attribute`

```nex
pub struct Attribute
```

[Source `@std/web.nex:3`](../lib/web.nex#L3)

#### `std::web::Attribute::name`

```nex
name: str
```

[Source `@std/web.nex:4`](../lib/web.nex#L4)

#### `std::web::Attribute::value`

```nex
value: str
```

[Source `@std/web.nex:5`](../lib/web.nex#L5)

### `std::web::Binding`

```nex
pub struct Binding
```

[Source `@std/web.nex:7`](../lib/web.nex#L7)

#### `std::web::Binding::event`

```nex
event: str
```

[Source `@std/web.nex:8`](../lib/web.nex#L8)

#### `std::web::Binding::action`

```nex
action: str
```

[Source `@std/web.nex:9`](../lib/web.nex#L9)

### `std::web::Event`

```nex
pub struct Event
```

[Source `@std/web.nex:11`](../lib/web.nex#L11)

#### `std::web::Event::name`

```nex
name: str
```

[Source `@std/web.nex:12`](../lib/web.nex#L12)

#### `std::web::Event::value`

```nex
value: str
```

[Source `@std/web.nex:13`](../lib/web.nex#L13)

#### `std::web::Event::path`

```nex
path: str
```

[Source `@std/web.nex:14`](../lib/web.nex#L14)

### `std::web::View`

```nex
pub struct View
```

[Source `@std/web.nex:16`](../lib/web.nex#L16)

#### `std::web::View::tag`

```nex
tag: str
```

[Source `@std/web.nex:17`](../lib/web.nex#L17)

#### `std::web::View::text`

```nex
text: str
```

[Source `@std/web.nex:18`](../lib/web.nex#L18)

#### `std::web::View::attributes`

```nex
attributes: list<std::web::Attribute>
```

[Source `@std/web.nex:19`](../lib/web.nex#L19)

#### `std::web::View::events`

```nex
events: list<std::web::Binding>
```

[Source `@std/web.nex:20`](../lib/web.nex#L20)

#### `std::web::View::children`

```nex
children: list<std::web::View>
```

[Source `@std/web.nex:21`](../lib/web.nex#L21)

### `std::web::attr`

```nex
pub fn attr(name: str, value: str) -> Attribute
```

[Source `@std/web.nex:24`](../lib/web.nex#L24)

### `std::web::button`

```nex
pub fn button(label: str, action: str) -> View
```

[Source `@std/web.nex:36`](../lib/web.nex#L36)

### `std::web::element`

```nex
pub fn element(tag: str, attributes: list<Attribute>, events: list<Binding>, children: list<View>) -> View
```

[Source `@std/web.nex:33`](../lib/web.nex#L33)

### `std::web::input`

```nex
pub fn input(id: str, value: str, action: str) -> View
```

[Source `@std/web.nex:42`](../lib/web.nex#L42)

### `std::web::link`

```nex
pub fn link(label: str, path: str) -> View
```

[Source `@std/web.nex:39`](../lib/web.nex#L39)

### `std::web::on`

```nex
pub fn on(event: str, action: str) -> Binding
```

[Source `@std/web.nex:27`](../lib/web.nex#L27)

### `std::web::text`

```nex
pub fn text(value: str) -> View
```

[Source `@std/web.nex:30`](../lib/web.nex#L30)

## `std::worker`

Import from `std/worker.nex`.

### `std::worker::Command`

```nex
pub struct Command<T: wire>
```

[Source `@std/worker.nex:5`](../lib/worker.nex#L5)

#### `std::worker::Command::kind`

```nex
kind: str
```

[Source `@std/worker.nex:6`](../lib/worker.nex#L6)

#### `std::worker::Command::id`

```nex
id: str
```

[Source `@std/worker.nex:7`](../lib/worker.nex#L7)

#### `std::worker::Command::input`

```nex
input: result<$std::worker::Command::T>
```

[Source `@std/worker.nex:8`](../lib/worker.nex#L8)

#### `std::worker::Command::action`

```nex
action: str
```

[Source `@std/worker.nex:9`](../lib/worker.nex#L9)

#### `std::worker::Command::timeout_ms`

```nex
timeout_ms: i64
```

[Source `@std/worker.nex:10`](../lib/worker.nex#L10)

### `std::worker::Response`

```nex
pub struct Response<T: wire>
```

[Source `@std/worker.nex:12`](../lib/worker.nex#L12)

#### `std::worker::Response::id`

```nex
id: str
```

[Source `@std/worker.nex:13`](../lib/worker.nex#L13)

#### `std::worker::Response::value`

```nex
value: result<$std::worker::Response::T>
```

[Source `@std/worker.nex:14`](../lib/worker.nex#L14)

### `std::worker::cancel`

```nex
pub fn cancel<T: wire>(id: str) -> Command<T>
```

[Source `@std/worker.nex:19`](../lib/worker.nex#L19)

### `std::worker::cancel_all`

```nex
pub fn cancel_all<T: wire>() -> Command<T>
```

[Source `@std/worker.nex:22`](../lib/worker.nex#L22)

### `std::worker::request`

```nex
pub fn request<T: wire>(id: str, input: T, action: str, timeout_ms: i64) -> Command<T>
```

[Source `@std/worker.nex:16`](../lib/worker.nex#L16)

### `std::worker::response`

```nex
pub fn response<T: wire>(event: web::Event) -> result<Response<T>>
```

[Source `@std/worker.nex:25`](../lib/worker.nex#L25)

## `std::xml`

Bounded UTF-8 XML event parsing through native Expat.

Import from `std/xml.nex`.

### `std::xml::Event`

```nex
pub struct Event
```

A start, end, attribute or text event in document order.

[Source `@std/xml.nex:5`](../lib/xml.nex#L5)

#### `std::xml::Event::kind`

```nex
kind: str
```

[Source `@std/xml.nex:6`](../lib/xml.nex#L6)

#### `std::xml::Event::name`

```nex
name: str
```

[Source `@std/xml.nex:7`](../lib/xml.nex#L7)

#### `std::xml::Event::value`

```nex
value: str
```

[Source `@std/xml.nex:8`](../lib/xml.nex#L8)

### `std::xml::parse`

```nex
pub server fn parse(value: str, event_limit: i64) -> result<list<Event>>
```

Parse XML into ordered events. Document type declarations are outside this API.

[Source `@std/xml.nex:12`](../lib/xml.nex#L12)
