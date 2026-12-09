# NEX standard library API

Generated from checked SDK sources with `nex doc --kind stdlib`. See [NEXDoc](nexdoc.md) for the source comment format and [library guides](stdlib.md) for behavior and examples.

## Modules

- [`std::api`](#stdapi)
- [`std::archive`](#stdarchive)
- [`std::async_io`](#stdasync_io)
- [`std::bigint`](#stdbigint)
- [`std::buffer`](#stdbuffer)
- [`std::cli`](#stdcli)
- [`std::compute`](#stdcompute)
- [`std::csv`](#stdcsv)
- [`std::decimal`](#stddecimal)
- [`std::deque`](#stddeque)
- [`std::device`](#stddevice)
- [`std::dns`](#stddns)
- [`std::fifo`](#stdfifo)
- [`std::file_io`](#stdfile_io)
- [`std::fixed_decimal`](#stdfixed_decimal)
- [`std::float32`](#stdfloat32)
- [`std::float_math`](#stdfloat_math)
- [`std::fs`](#stdfs)
- [`std::glob`](#stdglob)
- [`std::hash`](#stdhash)
- [`std::hash_map`](#stdhash_map)
- [`std::hash_set`](#stdhash_set)
- [`std::heap`](#stdheap)
- [`std::http`](#stdhttp)
- [`std::http_client`](#stdhttp_client)
- [`std::http_files`](#stdhttp_files)
- [`std::http_stream`](#stdhttp_stream)
- [`std::insertion_ordered_map`](#stdinsertion_ordered_map)
- [`std::integers`](#stdintegers)
- [`std::java_int`](#stdjava_int)
- [`std::java_long`](#stdjava_long)
- [`std::lifo`](#stdlifo)
- [`std::lists`](#stdlists)
- [`std::log`](#stdlog)
- [`std::map`](#stdmap)
- [`std::math`](#stdmath)
- [`std::model`](#stdmodel)
- [`std::net`](#stdnet)
- [`std::option`](#stdoption)
- [`std::ordered_map`](#stdordered_map)
- [`std::ordered_set`](#stdordered_set)
- [`std::path`](#stdpath)
- [`std::priority_queue`](#stdpriority_queue)
- [`std::process`](#stdprocess)
- [`std::queue`](#stdqueue)
- [`std::random`](#stdrandom)
- [`std::regex`](#stdregex)
- [`std::sequence`](#stdsequence)
- [`std::set`](#stdset)
- [`std::sql`](#stdsql)
- [`std::stack`](#stdstack)
- [`std::tcp`](#stdtcp)
- [`std::text`](#stdtext)
- [`std::time`](#stdtime)
- [`std::time_format`](#stdtime_format)
- [`std::time_zone`](#stdtime_zone)
- [`std::toml`](#stdtoml)
- [`std::unicode`](#stdunicode)
- [`std::uuid`](#stduuid)
- [`std::web`](#stdweb)
- [`std::worker`](#stdworker)
- [`std::xml`](#stdxml)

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

[Source `@std/api.nex:4`](../lib/api.nex#L4)

#### `std::api::Context::request_id`

```nex
request_id: str
```

[Source `@std/api.nex:4`](../lib/api.nex#L4)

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

[Source `@std/archive.nex:5`](../lib/archive.nex#L5)

#### `std::archive::File::content`

```nex
content: bytes
```

[Source `@std/archive.nex:5`](../lib/archive.nex#L5)

### `std::archive::gunzip`

```nex
pub server fn gunzip(data: bytes, output_limit: i64) -> result<bytes>
```

Expand a gzip stream within the requested byte limit.

[Source `@std/archive.nex:31`](../lib/archive.nex#L31)

### `std::archive::gzip`

```nex
pub server fn gzip(data: bytes, output_limit: i64) -> result<bytes>
```

Compress bytes into a gzip stream within the output byte limit.

[Source `@std/archive.nex:26`](../lib/archive.nex#L26)

### `std::archive::pack`

```nex
pub server fn pack(format: str, files: list<File>, output_limit: i64) -> result<bytes>
```

Pack ordinary files as zip or tar within the output byte limit.

[Source `@std/archive.nex:8`](../lib/archive.nex#L8)

### `std::archive::unpack`

```nex
pub server fn unpack(format: str, data: bytes, output_limit: i64) -> result<list<File>>
```

Read ordinary file entries from zip or tar within the expanded byte limit.

[Source `@std/archive.nex:18`](../lib/archive.nex#L18)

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

[Source `@std/async_io.nex:9`](../lib/async_io.nex#L9)

#### `std::async_io::Chunk::done`

```nex
done: bool
```

[Source `@std/async_io.nex:9`](../lib/async_io.nex#L9)

### `std::async_io::Database`

```nex
pub enum Database
```

A supported native SQL driver.

[Source `@std/async_io.nex:58`](../lib/async_io.nex#L58)

#### `std::async_io::Database::SQLite`

```nex
SQLite()
```

[Source `@std/async_io.nex:58`](../lib/async_io.nex#L58)

#### `std::async_io::Database::PostgreSQL`

```nex
PostgreSQL()
```

[Source `@std/async_io.nex:58`](../lib/async_io.nex#L58)

### `std::async_io::HttpReader`

```nex
pub struct HttpReader
```

An HTTP body that can be read using the same Chunk contract as a file.

[Source `@std/async_io.nex:12`](../lib/async_io.nex#L12)

#### `std::async_io::HttpReader::provider`

```nex
provider: std::http_stream::Client
```

[Source `@std/async_io.nex:12`](../lib/async_io.nex#L12)

#### `std::async_io::HttpReader::response`

```nex
response: std::http_stream::Response
```

[Source `@std/async_io.nex:12`](../lib/async_io.nex#L12)

### `std::async_io::close_http`

```nex
pub server fn close_http(stream: HttpReader) -> bool !{task,ffi}
```

Release the HTTP stream, cancelling further reads and physical transfer.

[Source `@std/async_io.nex:34`](../lib/async_io.nex#L34)

### `std::async_io::open_http`

```nex
pub server fn open_http(provider: http::Client, request: http::Request) -> result<HttpReader> !{task,ffi}
```

Open an HTTP stream with a total byte limit and provider deadline in milliseconds.

[Source `@std/async_io.nex:15`](../lib/async_io.nex#L15)

### `std::async_io::query`

```nex
pub server fn query(database: Database, statement: str, params: list<sql::Value>, timeout_ms: i64) -> result<list<list<sql::Column>>> !{task,db}
```

Run a read-only query on the same bounded I/O pool as files with an explicit deadline.

[Source `@std/async_io.nex:61`](../lib/async_io.nex#L61)

### `std::async_io::read_file`

```nex
pub server fn read_file(stream: file, maximum: i64) -> result<Chunk> !{task,fs}
```

Read at most maximum bytes from a regular file through the task I/O pool.

[Source `@std/async_io.nex:21`](../lib/async_io.nex#L21)

### `std::async_io::read_http`

```nex
pub server fn read_http(stream: HttpReader, maximum: i64) -> result<Chunk> !{task,ffi}
```

Read at most maximum bytes from an HTTP body through its asynchronous provider.

[Source `@std/async_io.nex:28`](../lib/async_io.nex#L28)

### `std::async_io::row_at`

```nex
pub fn row_at<T>(rows: list<T>, index: i64) -> result<option::Option<T>>
```

Return the next row or the absence of a row from an already materialized SQL result.

[Source `@std/async_io.nex:51`](../lib/async_io.nex#L51)

### `std::async_io::write_file`

```nex
pub server fn write_file(stream: file, data: bytes) -> result<i64> !{task,fs}
```

Write the entire chunk to a file through the task I/O pool, retrying short writes.

[Source `@std/async_io.nex:39`](../lib/async_io.nex#L39)

## `std::bigint`

Exact signed integers with up to 4096 decimal digits.

Import from `std/bigint.nex`.

### `std::bigint::Division`

```nex
pub struct Division
```

A quotient truncated toward zero and a remainder with the dividend sign.

[Source `@std/bigint.nex:9`](../lib/bigint.nex#L9)

#### `std::bigint::Division::quotient`

```nex
quotient: std::bigint::Int
```

[Source `@std/bigint.nex:9`](../lib/bigint.nex#L9)

#### `std::bigint::Division::remainder`

```nex
remainder: std::bigint::Int
```

[Source `@std/bigint.nex:9`](../lib/bigint.nex#L9)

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

[Source `@std/bigint.nex:7`](../lib/bigint.nex#L7)

#### `std::bigint::Int::limbs`

```nex
limbs: list<i64>
```

[Source `@std/bigint.nex:7`](../lib/bigint.nex#L7)

### `std::bigint::add`

```nex
pub fn add(left: Int, right: Int) -> result<Int>
```

Add two exact integers.

[Source `@std/bigint.nex:136`](../lib/bigint.nex#L136)

### `std::bigint::compare`

```nex
pub fn compare(left: Int, right: Int) -> result<i64>
```

Return negative, zero or positive according to numeric order.

[Source `@std/bigint.nex:94`](../lib/bigint.nex#L94)

### `std::bigint::divide`

```nex
pub fn divide(left: Int, right: Int) -> result<Division>
```

Return the quotient and remainder. A zero divisor is an error.

[Source `@std/bigint.nex:193`](../lib/bigint.nex#L193)

### `std::bigint::format`

```nex
pub fn format(value: Int) -> result<str>
```

Return the canonical signed decimal representation.

[Source `@std/bigint.nex:67`](../lib/bigint.nex#L67)

### `std::bigint::multiply`

```nex
pub fn multiply(left: Int, right: Int) -> result<Int>
```

Multiply two exact integers within the digit limit.

[Source `@std/bigint.nex:154`](../lib/bigint.nex#L154)

### `std::bigint::parse`

```nex
pub fn parse(value: str) -> result<Int>
```

Parse ASCII decimal digits with an optional leading sign.

[Source `@std/bigint.nex:39`](../lib/bigint.nex#L39)

### `std::bigint::subtract`

```nex
pub fn subtract(left: Int, right: Int) -> result<Int>
```

Subtract the right operand from the left.

[Source `@std/bigint.nex:148`](../lib/bigint.nex#L148)

### `std::bigint::zero`

```nex
pub fn zero() -> Int
```

Return the canonical zero.

[Source `@std/bigint.nex:12`](../lib/bigint.nex#L12)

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

[Source `@std/buffer.nex:5`](../lib/buffer.nex#L5)

### `std::buffer::allocate`

```nex
pub fn allocate(length: i64) -> result<Buffer> !{state}
```

Allocate length zero-initialized bytes. The maximum is 16 MiB.

[Source `@std/buffer.nex:8`](../lib/buffer.nex#L8)

### `std::buffer::at`

```nex
pub fn at(buffer: Buffer, index: i64) -> result<i64> !{state}
```

Read one byte by zero-based index.

[Source `@std/buffer.nex:15`](../lib/buffer.nex#L15)

### `std::buffer::close`

```nex
pub fn close(buffer: Buffer) -> result<bool> !{state}
```

Discard the storage and invalidate every handle.

[Source `@std/buffer.nex:30`](../lib/buffer.nex#L30)

### `std::buffer::freeze`

```nex
pub fn freeze(buffer: Buffer) -> result<bytes> !{state}
```

Publish immutable bytes and invalidate every handle to the mutable storage.

[Source `@std/buffer.nex:25`](../lib/buffer.nex#L25)

### `std::buffer::put`

```nex
pub fn put(buffer: Buffer, index: i64, value: i64) -> result<bool> !{state}
```

Replace one byte in place. Values must be in 0..255.

[Source `@std/buffer.nex:20`](../lib/buffer.nex#L20)

## `std::cli`

Arguments, flags, and standard streams for native command-line applications.

Import from `std/cli.nex`.

### `std::cli::Argument`

```nex
pub struct Argument
```

[Source `@std/cli.nex:8`](../lib/cli.nex#L8)

#### `std::cli::Argument::name`

```nex
name: str
```

[Source `@std/cli.nex:8`](../lib/cli.nex#L8)

#### `std::cli::Argument::value`

```nex
value: str
```

[Source `@std/cli.nex:8`](../lib/cli.nex#L8)

### `std::cli::Flag`

```nex
pub struct Flag
```

[Source `@std/cli.nex:7`](../lib/cli.nex#L7)

#### `std::cli::Flag::name`

```nex
name: str
```

[Source `@std/cli.nex:7`](../lib/cli.nex#L7)

#### `std::cli::Flag::mode`

```nex
mode: std::cli::Mode
```

[Source `@std/cli.nex:7`](../lib/cli.nex#L7)

### `std::cli::Mode`

```nex
pub enum Mode
```

[Source `@std/cli.nex:6`](../lib/cli.nex#L6)

#### `std::cli::Mode::Switch`

```nex
Switch()
```

[Source `@std/cli.nex:6`](../lib/cli.nex#L6)

#### `std::cli::Mode::Value`

```nex
Value()
```

[Source `@std/cli.nex:6`](../lib/cli.nex#L6)

### `std::cli::Parsed`

```nex
pub struct Parsed
```

[Source `@std/cli.nex:9`](../lib/cli.nex#L9)

#### `std::cli::Parsed::options`

```nex
options: list<std::cli::Argument>
```

[Source `@std/cli.nex:9`](../lib/cli.nex#L9)

#### `std::cli::Parsed::positional`

```nex
positional: list<str>
```

[Source `@std/cli.nex:9`](../lib/cli.nex#L9)

### `std::cli::args`

```nex
pub server fn args() -> result<list<str>> !{io}
```

Read the arguments after the program name as strict UTF-8.

[Source `@std/cli.nex:12`](../lib/cli.nex#L12)

### `std::cli::parse`

```nex
pub fn parse(values: list<str>, flags: list<Flag>) -> result<Parsed>
```

Parse declared long flags and preserve their order. -- ends flag parsing.

[Source `@std/cli.nex:33`](../lib/cli.nex#L33)

### `std::cli::read_stdin`

```nex
pub server fn read_stdin(maximum: i64) -> result<bytes> !{io}
```

Read up to maximum bytes from stdin. An empty buffer denotes end of input.

[Source `@std/cli.nex:15`](../lib/cli.nex#L15)

### `std::cli::write_stderr`

```nex
pub server fn write_stderr(value: bytes) -> result<i64> !{io}
```

Write all bytes to stderr, without inserting a line separator.

[Source `@std/cli.nex:21`](../lib/cli.nex#L21)

### `std::cli::write_stdout`

```nex
pub server fn write_stdout(value: bytes) -> result<i64> !{io}
```

Write all bytes to stdout, without inserting a line separator.

[Source `@std/cli.nex:18`](../lib/cli.nex#L18)

## `std::compute`

Import from `std/compute.nex`.

### `std::compute::Capability`

```nex
pub struct Capability
```

[Source `@std/compute.nex:10`](../lib/compute.nex#L10)

#### `std::compute::Capability::operation`

```nex
operation: std::compute::OperationKind
```

[Source `@std/compute.nex:10`](../lib/compute.nex#L10)

#### `std::compute::Capability::input`

```nex
input: std::compute::DType
```

[Source `@std/compute.nex:10`](../lib/compute.nex#L10)

#### `std::compute::Capability::output`

```nex
output: std::compute::DType
```

[Source `@std/compute.nex:10`](../lib/compute.nex#L10)

### `std::compute::Context`

```nex
pub struct Context
```

[Source `@std/compute.nex:15`](../lib/compute.nex#L15)

#### `std::compute::Context::devices`

```nex
devices: list<std::compute::Device>
```

[Source `@std/compute.nex:15`](../lib/compute.nex#L15)

#### `std::compute::Context::invoke`

```nex
invoke: server fn(std::compute::Request,std::compute::Device)->result<std::compute::Response>!{ffi}
```

[Source `@std/compute.nex:15`](../lib/compute.nex#L15)

### `std::compute::DType`

```nex
pub enum DType
```

[Source `@std/compute.nex:3`](../lib/compute.nex#L3)

#### `std::compute::DType::U8`

```nex
U8()
```

[Source `@std/compute.nex:3`](../lib/compute.nex#L3)

#### `std::compute::DType::I8`

```nex
I8()
```

[Source `@std/compute.nex:3`](../lib/compute.nex#L3)

#### `std::compute::DType::I32`

```nex
I32()
```

[Source `@std/compute.nex:3`](../lib/compute.nex#L3)

### `std::compute::Device`

```nex
pub struct Device
```

[Source `@std/compute.nex:11`](../lib/compute.nex#L11)

#### `std::compute::Device::kind`

```nex
kind: std::compute::Kind
```

[Source `@std/compute.nex:11`](../lib/compute.nex#L11)

#### `std::compute::Device::id`

```nex
id: str
```

[Source `@std/compute.nex:11`](../lib/compute.nex#L11)

#### `std::compute::Device::provider`

```nex
provider: str
```

[Source `@std/compute.nex:11`](../lib/compute.nex#L11)

#### `std::compute::Device::version`

```nex
version: str
```

[Source `@std/compute.nex:11`](../lib/compute.nex#L11)

#### `std::compute::Device::provenance`

```nex
provenance: str
```

[Source `@std/compute.nex:11`](../lib/compute.nex#L11)

#### `std::compute::Device::capabilities`

```nex
capabilities: list<std::compute::Capability>
```

[Source `@std/compute.nex:11`](../lib/compute.nex#L11)

### `std::compute::Fallback`

```nex
pub enum Fallback
```

[Source `@std/compute.nex:7`](../lib/compute.nex#L7)

#### `std::compute::Fallback::Deny`

```nex
Deny()
```

[Source `@std/compute.nex:7`](../lib/compute.nex#L7)

#### `std::compute::Fallback::CPU`

```nex
CPU()
```

[Source `@std/compute.nex:7`](../lib/compute.nex#L7)

### `std::compute::Kind`

```nex
pub enum Kind
```

[Source `@std/compute.nex:4`](../lib/compute.nex#L4)

#### `std::compute::Kind::CPU`

```nex
CPU()
```

[Source `@std/compute.nex:4`](../lib/compute.nex#L4)

#### `std::compute::Kind::GPU`

```nex
GPU()
```

[Source `@std/compute.nex:4`](../lib/compute.nex#L4)

#### `std::compute::Kind::NPU`

```nex
NPU()
```

[Source `@std/compute.nex:4`](../lib/compute.nex#L4)

### `std::compute::Operation`

```nex
pub enum Operation
```

[Source `@std/compute.nex:6`](../lib/compute.nex#L6)

#### `std::compute::Operation::Add`

```nex
Add()
```

[Source `@std/compute.nex:6`](../lib/compute.nex#L6)

#### `std::compute::Operation::Affine`

```nex
Affine(scale: i64)
```

[Source `@std/compute.nex:6`](../lib/compute.nex#L6)

#### `std::compute::Operation::Matmul`

```nex
Matmul()
```

[Source `@std/compute.nex:6`](../lib/compute.nex#L6)

### `std::compute::OperationKind`

```nex
pub enum OperationKind
```

[Source `@std/compute.nex:5`](../lib/compute.nex#L5)

#### `std::compute::OperationKind::Add`

```nex
Add()
```

[Source `@std/compute.nex:5`](../lib/compute.nex#L5)

#### `std::compute::OperationKind::Affine`

```nex
Affine()
```

[Source `@std/compute.nex:5`](../lib/compute.nex#L5)

#### `std::compute::OperationKind::Matmul`

```nex
Matmul()
```

[Source `@std/compute.nex:5`](../lib/compute.nex#L5)

### `std::compute::Request`

```nex
pub struct Request
```

[Source `@std/compute.nex:12`](../lib/compute.nex#L12)

#### `std::compute::Request::version`

```nex
version: i64
```

[Source `@std/compute.nex:12`](../lib/compute.nex#L12)

#### `std::compute::Request::id`

```nex
id: str
```

[Source `@std/compute.nex:12`](../lib/compute.nex#L12)

#### `std::compute::Request::operation`

```nex
operation: std::compute::Operation
```

[Source `@std/compute.nex:12`](../lib/compute.nex#L12)

#### `std::compute::Request::inputs`

```nex
inputs: list<std::compute::Tensor>
```

[Source `@std/compute.nex:12`](../lib/compute.nex#L12)

#### `std::compute::Request::device`

```nex
device: std::compute::Selection
```

[Source `@std/compute.nex:12`](../lib/compute.nex#L12)

#### `std::compute::Request::fallback`

```nex
fallback: std::compute::Fallback
```

[Source `@std/compute.nex:12`](../lib/compute.nex#L12)

### `std::compute::Response`

```nex
pub struct Response
```

[Source `@std/compute.nex:13`](../lib/compute.nex#L13)

#### `std::compute::Response::version`

```nex
version: i64
```

[Source `@std/compute.nex:13`](../lib/compute.nex#L13)

#### `std::compute::Response::id`

```nex
id: str
```

[Source `@std/compute.nex:13`](../lib/compute.nex#L13)

#### `std::compute::Response::output`

```nex
output: std::compute::Tensor
```

[Source `@std/compute.nex:13`](../lib/compute.nex#L13)

#### `std::compute::Response::device`

```nex
device: std::compute::Device
```

[Source `@std/compute.nex:13`](../lib/compute.nex#L13)

#### `std::compute::Response::fallback_used`

```nex
fallback_used: bool
```

[Source `@std/compute.nex:13`](../lib/compute.nex#L13)

#### `std::compute::Response::fallback_reason`

```nex
fallback_reason: str
```

[Source `@std/compute.nex:13`](../lib/compute.nex#L13)

### `std::compute::Selection`

```nex
pub struct Selection
```

[Source `@std/compute.nex:9`](../lib/compute.nex#L9)

#### `std::compute::Selection::kind`

```nex
kind: std::compute::Kind
```

[Source `@std/compute.nex:9`](../lib/compute.nex#L9)

#### `std::compute::Selection::id`

```nex
id: str
```

[Source `@std/compute.nex:9`](../lib/compute.nex#L9)

### `std::compute::Tensor`

```nex
pub struct Tensor
```

[Source `@std/compute.nex:8`](../lib/compute.nex#L8)

#### `std::compute::Tensor::dtype`

```nex
dtype: std::compute::DType
```

[Source `@std/compute.nex:8`](../lib/compute.nex#L8)

#### `std::compute::Tensor::shape`

```nex
shape: list<i64>
```

[Source `@std/compute.nex:8`](../lib/compute.nex#L8)

#### `std::compute::Tensor::data`

```nex
data: bytes
```

[Source `@std/compute.nex:8`](../lib/compute.nex#L8)

### `std::compute::context`

```nex
pub server fn context(devices:list<Device>,invoke:server fn(Request,Device)->result<Response> !{ffi})->result<Context>
```

[Source `@std/compute.nex:109`](../lib/compute.nex#L109)

### `std::compute::cpu_device`

```nex
pub fn cpu_device()->Device
```

[Source `@std/compute.nex:78`](../lib/compute.nex#L78)

### `std::compute::elements`

```nex
pub fn elements(shape:list<i64>)->result<i64>
```

[Source `@std/compute.nex:20`](../lib/compute.nex#L20)

### `std::compute::execute`

```nex
pub server fn execute(ctx:Context,request:Request)->result<Response> !{ffi}
```

[Source `@std/compute.nex:123`](../lib/compute.nex#L123)

### `std::compute::execute_cpu`

```nex
pub fn execute_cpu(request:Request)->result<Response>
```

[Source `@std/compute.nex:98`](../lib/compute.nex#L98)

### `std::compute::from_i32`

```nex
pub fn from_i32(shape:list<i64>,values:list<i64>)->result<Tensor>
```

[Source `@std/compute.nex:40`](../lib/compute.nex#L40)

### `std::compute::from_i8`

```nex
pub fn from_i8(shape:list<i64>,values:list<i64>)->result<Tensor>
```

[Source `@std/compute.nex:34`](../lib/compute.nex#L34)

### `std::compute::on`

```nex
pub fn on(value:Request,device:Selection,fallback:Fallback)->Request
```

[Source `@std/compute.nex:53`](../lib/compute.nex#L53)

### `std::compute::operation_kind`

```nex
pub fn operation_kind(operation:Operation)->OperationKind
```

[Source `@std/compute.nex:17`](../lib/compute.nex#L17)

### `std::compute::request`

```nex
pub fn request(id:str,operation:Operation,inputs:list<Tensor>,device:Selection,fallback:Fallback)->Request
```

[Source `@std/compute.nex:52`](../lib/compute.nex#L52)

### `std::compute::tensor`

```nex
pub fn tensor(dtype:DType,shape:list<i64>,data:bytes)->result<Tensor>
```

[Source `@std/compute.nex:33`](../lib/compute.nex#L33)

### `std::compute::to_i32`

```nex
pub fn to_i32(tensor:Tensor)->result<list<i64>>
```

[Source `@std/compute.nex:46`](../lib/compute.nex#L46)

### `std::compute::validate_device`

```nex
pub fn validate_device(value:Device)->result<Device>
```

[Source `@std/compute.nex:104`](../lib/compute.nex#L104)

### `std::compute::validate_request`

```nex
pub fn validate_request(value:Request)->result<Request>
```

[Source `@std/compute.nex:56`](../lib/compute.nex#L56)

### `std::compute::validate_response`

```nex
pub fn validate_response(request:Request,device:Device,value:Response)->result<Response>
```

[Source `@std/compute.nex:117`](../lib/compute.nex#L117)

### `std::compute::validate_tensor`

```nex
pub fn validate_tensor(value:Tensor)->result<Tensor>
```

[Source `@std/compute.nex:27`](../lib/compute.nex#L27)

### `std::compute::width`

```nex
pub fn width(dtype:DType)->i64
```

[Source `@std/compute.nex:26`](../lib/compute.nex#L26)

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

[Source `@std/csv.nex:6`](../lib/csv.nex#L6)

#### `std::csv::Cursor::offset`

```nex
offset: i64
```

[Source `@std/csv.nex:6`](../lib/csv.nex#L6)

#### `std::csv::Cursor::skip_lf`

```nex
skip_lf: bool
```

[Source `@std/csv.nex:6`](../lib/csv.nex#L6)

#### `std::csv::Cursor::eof`

```nex
eof: bool
```

[Source `@std/csv.nex:6`](../lib/csv.nex#L6)

### `std::csv::Reader`

```nex
pub struct Reader
```

[Source `@std/csv.nex:7`](../lib/csv.nex#L7)

#### `std::csv::Reader::input`

```nex
input: file
```

[Source `@std/csv.nex:7`](../lib/csv.nex#L7)

#### `std::csv::Reader::cursor`

```nex
cursor: cell<std::csv::Cursor>
```

[Source `@std/csv.nex:7`](../lib/csv.nex#L7)

### `std::csv::close`

```nex
pub server fn close(reader: Reader) -> bool !{fs}
```

[Source `@std/csv.nex:14`](../lib/csv.nex#L14)

### `std::csv::next_row`

```nex
pub server fn next_row(reader: Reader) -> result<list<str>> !{fs,state}
```

[Source `@std/csv.nex:94`](../lib/csv.nex#L94)

### `std::csv::open`

```nex
pub server fn open(path: str) -> result<Reader> !{fs,state}
```

[Source `@std/csv.nex:9`](../lib/csv.nex#L9)

### `std::csv::write_row`

```nex
pub server fn write_row(file_out: file, fields: list<str>) -> result<i64> !{fs}
```

[Source `@std/csv.nex:110`](../lib/csv.nex#L110)

## `std::decimal`

Import from `std/decimal.nex`.

### `std::decimal::parse_i64`

```nex
pub fn parse_i64(value: str) -> result<i64>
```

[Source `@std/decimal.nex:4`](../lib/decimal.nex#L4)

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

[Source `@std/device.nex:7`](../lib/device.nex#L7)

#### `std::device::Context::session`

```nex
session: std::device::Session
```

[Source `@std/device.nex:8`](../lib/device.nex#L8)

#### `std::device::Context::device`

```nex
device: std::compute::Device
```

[Source `@std/device.nex:8`](../lib/device.nex#L8)

#### `std::device::Context::upload`

```nex
upload: server fn(std::device::Session,std::compute::DType,bytes)->result<std::device::Buffer>!{ffi,task}
```

[Source `@std/device.nex:9`](../lib/device.nex#L9)

#### `std::device::Context::dispatch`

```nex
dispatch: server fn(std::device::Session,std::compute::Operation,list<std::device::Tensor>)->result<std::device::Buffer>!{ffi,task}
```

[Source `@std/device.nex:10`](../lib/device.nex#L10)

#### `std::device::Context::download`

```nex
download: server fn(std::device::Buffer)->result<bytes>!{ffi,task}
```

[Source `@std/device.nex:11`](../lib/device.nex#L11)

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

[Source `@std/device.nex:6`](../lib/device.nex#L6)

#### `std::device::Tensor::shape`

```nex
shape: list<i64>
```

[Source `@std/device.nex:6`](../lib/device.nex#L6)

#### `std::device::Tensor::buffer`

```nex
buffer: std::device::Buffer
```

[Source `@std/device.nex:6`](../lib/device.nex#L6)

#### `std::device::Tensor::device_id`

```nex
device_id: str
```

[Source `@std/device.nex:6`](../lib/device.nex#L6)

#### `std::device::Tensor::download`

```nex
download: server fn(std::device::Buffer)->result<bytes>!{ffi,task}
```

[Source `@std/device.nex:6`](../lib/device.nex#L6)

### `std::device::byte_count`

```nex
pub fn byte_count(dtype:c::DType,shape:list<i64>)->result<i64>
```

[Source `@std/device.nex:22`](../lib/device.nex#L22)

### `std::device::close_context`

```nex
pub server fn close_context(value:Context)->bool !{task,ffi}
```

[Source `@std/device.nex:79`](../lib/device.nex#L79)

### `std::device::close_tensor`

```nex
pub server fn close_tensor(value:Tensor)->bool !{task,ffi}
```

[Source `@std/device.nex:78`](../lib/device.nex#L78)

### `std::device::context`

```nex
pub server fn context(session:Session,device:c::Device, upload:server fn(Session,c::DType,bytes)->result<Buffer> !{task,ffi}, dispatch:server fn(Session,c::Operation,list<Tensor>)->result<Buffer> !{task,ffi}, download:server fn(Buffer)->result<bytes> !{task,ffi})->result<Context>
```

[Source `@std/device.nex:14`](../lib/device.nex#L14)

### `std::device::dispatch`

```nex
pub server fn dispatch(ctx:Context,op:c::Operation,inputs:list<Tensor>)->result<Tensor> !{task,ffi}
```

[Source `@std/device.nex:59`](../lib/device.nex#L59)

### `std::device::download`

```nex
pub server fn download(value:Tensor)->result<c::Tensor> !{task,ffi}
```

[Source `@std/device.nex:68`](../lib/device.nex#L68)

### `std::device::execute`

```nex
pub server fn execute(ctx:Context,request:c::Request)->result<c::Response> !{task,ffi}
```

[Source `@std/device.nex:92`](../lib/device.nex#L92)

### `std::device::upload`

```nex
pub server fn upload(ctx:Context,value:c::Tensor)->result<Tensor> !{task,ffi}
```

[Source `@std/device.nex:52`](../lib/device.nex#L52)

## `std::dns`

Import from `std/dns.nex`.

### `std::dns::Client`

```nex
pub struct Client
```

[Source `@std/dns.nex:4`](../lib/dns.nex#L4)

#### `std::dns::Client::lookup`

```nex
lookup: server fn(std::dns::Request)->result<list<str>>!{ffi,task}
```

[Source `@std/dns.nex:4`](../lib/dns.nex#L4)

### `std::dns::Request`

```nex
pub struct Request
```

[Source `@std/dns.nex:3`](../lib/dns.nex#L3)

#### `std::dns::Request::authority`

```nex
authority: str
```

[Source `@std/dns.nex:3`](../lib/dns.nex#L3)

#### `std::dns::Request::hostname`

```nex
hostname: str
```

[Source `@std/dns.nex:3`](../lib/dns.nex#L3)

#### `std::dns::Request::answer_limit`

```nex
answer_limit: i64
```

[Source `@std/dns.nex:3`](../lib/dns.nex#L3)

#### `std::dns::Request::timeout_ms`

```nex
timeout_ms: i64
```

[Source `@std/dns.nex:3`](../lib/dns.nex#L3)

### `std::dns::client_context`

```nex
pub server fn client_context(lookup:server fn(Request)->result<list<str>> !{task,ffi})->Client
```

[Source `@std/dns.nex:5`](../lib/dns.nex#L5)

### `std::dns::execute`

```nex
pub server fn execute(ctx:Client,value:Request)->result<list<str>> !{task,ffi}
```

[Source `@std/dns.nex:38`](../lib/dns.nex#L38)

### `std::dns::lookup`

```nex
pub server fn lookup(ctx:Client,authority:str,hostname:str,timeout_ms:i64)->result<list<str>> !{task,ffi}
```

[Source `@std/dns.nex:42`](../lib/dns.nex#L42)

### `std::dns::request`

```nex
pub fn request(authority:str,hostname:str,answer_limit:i64,timeout_ms:i64)->Request
```

[Source `@std/dns.nex:8`](../lib/dns.nex#L8)

### `std::dns::validate`

```nex
pub fn validate(value:Request)->result<bool>
```

[Source `@std/dns.nex:11`](../lib/dns.nex#L11)

## `std::fifo`

Import from `std/fifo.nex`.

### `std::fifo::Popped`

```nex
pub struct Popped<T>
```

[Source `@std/fifo.nex:7`](../lib/fifo.nex#L7)

#### `std::fifo::Popped::queue`

```nex
queue: std::fifo::Queue<$std::fifo::Popped::T>
```

[Source `@std/fifo.nex:7`](../lib/fifo.nex#L7)

#### `std::fifo::Popped::value`

```nex
value: $std::fifo::Popped::T
```

[Source `@std/fifo.nex:7`](../lib/fifo.nex#L7)

### `std::fifo::Queue`

```nex
pub struct Queue<T>
```

[Source `@std/fifo.nex:6`](../lib/fifo.nex#L6)

#### `std::fifo::Queue::sequence`

```nex
sequence: std::sequence::Sequence<$std::fifo::Queue::T>
```

[Source `@std/fifo.nex:6`](../lib/fifo.nex#L6)

### `std::fifo::dequeue`

```nex
pub fn dequeue<T>(queue: Queue<T>) -> result<Popped<T>>
```

[Source `@std/fifo.nex:10`](../lib/fifo.nex#L10)

### `std::fifo::empty`

```nex
pub fn empty<T>() -> Queue<T>
```

[Source `@std/fifo.nex:8`](../lib/fifo.nex#L8)

### `std::fifo::enqueue`

```nex
pub fn enqueue<T>(queue: Queue<T>, value: T) -> Queue<T>
```

[Source `@std/fifo.nex:9`](../lib/fifo.nex#L9)

### `std::fifo::height`

```nex
pub fn height<T>(queue: Queue<T>) -> i64
```

[Source `@std/fifo.nex:22`](../lib/fifo.nex#L22)

### `std::fifo::is_empty`

```nex
pub fn is_empty<T>(queue: Queue<T>) -> bool
```

[Source `@std/fifo.nex:20`](../lib/fifo.nex#L20)

### `std::fifo::items`

```nex
pub fn items<T>(queue: Queue<T>) -> list<T>
```

[Source `@std/fifo.nex:21`](../lib/fifo.nex#L21)

### `std::fifo::peek`

```nex
pub fn peek<T>(queue: Queue<T>) -> result<T>
```

[Source `@std/fifo.nex:15`](../lib/fifo.nex#L15)

### `std::fifo::size`

```nex
pub fn size<T>(queue: Queue<T>) -> i64
```

[Source `@std/fifo.nex:19`](../lib/fifo.nex#L19)

### `std::fifo::validate`

```nex
pub fn validate<T>(queue: Queue<T>) -> bool
```

[Source `@std/fifo.nex:23`](../lib/fifo.nex#L23)

## `std::file_io`

Import from `std/file_io.nex`.

### `std::file_io::write_all`

```nex
pub server fn write_all(output: file, data: bytes) -> result<i64> !{fs}
```

[Source `@std/file_io.nex:18`](../lib/file_io.nex#L18)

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

[Source `@std/fixed_decimal.nex:9`](../lib/fixed_decimal.nex#L9)

#### `std::fixed_decimal::Decimal::scale`

```nex
scale: i64
```

[Source `@std/fixed_decimal.nex:9`](../lib/fixed_decimal.nex#L9)

### `std::fixed_decimal::Rounding`

```nex
pub enum Rounding
```

Select truncation, nearest with ties to even, or nearest with ties away from zero.

[Source `@std/fixed_decimal.nex:89`](../lib/fixed_decimal.nex#L89)

#### `std::fixed_decimal::Rounding::TowardZero`

```nex
TowardZero()
```

[Source `@std/fixed_decimal.nex:89`](../lib/fixed_decimal.nex#L89)

#### `std::fixed_decimal::Rounding::HalfEven`

```nex
HalfEven()
```

[Source `@std/fixed_decimal.nex:89`](../lib/fixed_decimal.nex#L89)

#### `std::fixed_decimal::Rounding::HalfAway`

```nex
HalfAway()
```

[Source `@std/fixed_decimal.nex:89`](../lib/fixed_decimal.nex#L89)

### `std::fixed_decimal::add`

```nex
pub fn add(left: Decimal, right: Decimal) -> result<Decimal>
```

Add two decimals at the greater of their input scales.

[Source `@std/fixed_decimal.nex:60`](../lib/fixed_decimal.nex#L60)

### `std::fixed_decimal::compare`

```nex
pub fn compare(left: Decimal, right: Decimal) -> result<i64>
```

Compare numeric values independently of their displayed scale.

[Source `@std/fixed_decimal.nex:74`](../lib/fixed_decimal.nex#L74)

### `std::fixed_decimal::divide`

```nex
pub fn divide(left: Decimal, right: Decimal, scale: i64, rounding: Rounding) -> result<Decimal>
```

Divide at the requested scale with the selected rounding rule.

[Source `@std/fixed_decimal.nex:92`](../lib/fixed_decimal.nex#L92)

### `std::fixed_decimal::format`

```nex
pub fn format(value: Decimal) -> result<str>
```

Format the value while keeping its trailing fractional zeroes.

[Source `@std/fixed_decimal.nex:38`](../lib/fixed_decimal.nex#L38)

### `std::fixed_decimal::multiply`

```nex
pub fn multiply(left: Decimal, right: Decimal) -> result<Decimal>
```

Multiply the coefficients and add the input scales.

[Source `@std/fixed_decimal.nex:80`](../lib/fixed_decimal.nex#L80)

### `std::fixed_decimal::parse`

```nex
pub fn parse(value: str) -> result<Decimal>
```

Parse a signed decimal without floating-point conversion, preserving its scale.

[Source `@std/fixed_decimal.nex:12`](../lib/fixed_decimal.nex#L12)

### `std::fixed_decimal::subtract`

```nex
pub fn subtract(left: Decimal, right: Decimal) -> result<Decimal>
```

Subtract two decimals at the greater of their input scales.

[Source `@std/fixed_decimal.nex:67`](../lib/fixed_decimal.nex#L67)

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

[Source `@std/float32.nex:7`](../lib/float32.nex#L7)

### `std::float32::add`

```nex
pub fn add(left: F32, right: F32) -> result<F32>
```

Round operands and the sum to binary32.

[Source `@std/float32.nex:16`](../lib/float32.nex#L16)

### `std::float32::divide`

```nex
pub fn divide(left: F32, right: F32) -> result<F32>
```

Divide two binary32 values. Zero is reported as a recoverable error.

[Source `@std/float32.nex:37`](../lib/float32.nex#L37)

### `std::float32::from_f64`

```nex
pub fn from_f64(value: f64) -> result<F32>
```

Round to finite binary32. Out-of-range inputs return E_FLOAT_RANGE.

[Source `@std/float32.nex:10`](../lib/float32.nex#L10)

### `std::float32::multiply`

```nex
pub fn multiply(left: F32, right: F32) -> result<F32>
```

Round operands and the product to binary32.

[Source `@std/float32.nex:30`](../lib/float32.nex#L30)

### `std::float32::subtract`

```nex
pub fn subtract(left: F32, right: F32) -> result<F32>
```

Round operands and the difference to binary32.

[Source `@std/float32.nex:23`](../lib/float32.nex#L23)

### `std::float32::to_f64`

```nex
pub fn to_f64(value: F32) -> result<f64>
```

Read the canonical binary32 value as f64.

[Source `@std/float32.nex:13`](../lib/float32.nex#L13)

## `std::float_math`

Binary64 elementary functions and explicit rounding to binary32.

Import from `std/float_math.nex`.

### `std::float_math::cos`

```nex
pub fn cos(value: f64) -> result<f64>
```

Cosine of an angle in radians.

[Source `@std/float_math.nex:17`](../lib/float_math.nex#L17)

### `std::float_math::exp`

```nex
pub fn exp(value: f64) -> result<f64>
```

Exponential with base e.

[Source `@std/float_math.nex:20`](../lib/float_math.nex#L20)

### `std::float_math::log`

```nex
pub fn log(value: f64) -> result<f64>
```

Natural logarithm of a strictly positive number.

[Source `@std/float_math.nex:11`](../lib/float_math.nex#L11)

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

[Source `@std/float_math.nex:14`](../lib/float_math.nex#L14)

### `std::float_math::sqrt`

```nex
pub fn sqrt(value: f64) -> result<f64>
```

Nonnegative square root.

[Source `@std/float_math.nex:8`](../lib/float_math.nex#L8)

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

[Source `@std/fs.nex:8`](../lib/fs.nex#L8)

#### `std::fs::Entry::kind`

```nex
kind: str
```

[Source `@std/fs.nex:8`](../lib/fs.nex#L8)

#### `std::fs::Entry::size`

```nex
size: i64
```

[Source `@std/fs.nex:8`](../lib/fs.nex#L8)

#### `std::fs::Entry::modified_unix_seconds`

```nex
modified_unix_seconds: i64
```

[Source `@std/fs.nex:8`](../lib/fs.nex#L8)

### `std::fs::glob`

```nex
pub server fn glob(value: str, depth: i64, scan_limit: i64) -> result<list<Entry>> !{fs}
```

Find paths below the filesystem root that match a portable glob. The scan budget applies before filtering.

[Source `@std/fs.nex:39`](../lib/fs.nex#L39)

### `std::fs::list_dir`

```nex
pub server fn list_dir(path: str, limit: i64) -> result<list<Entry>> !{fs}
```

List immediate children in UTF-8 path order.

[Source `@std/fs.nex:34`](../lib/fs.nex#L34)

### `std::fs::mkdir`

```nex
pub server fn mkdir(path: str) -> result<bool> !{fs}
```

Create one directory under FileScope. An existing directory returns false.

[Source `@std/fs.nex:51`](../lib/fs.nex#L51)

### `std::fs::remove_dir`

```nex
pub server fn remove_dir(path: str) -> result<bool> !{fs}
```

Remove one empty directory. A missing directory returns false.

[Source `@std/fs.nex:62`](../lib/fs.nex#L62)

### `std::fs::remove_file`

```nex
pub server fn remove_file(path: str) -> result<bool> !{fs}
```

Remove an ordinary file. A missing file returns false.

[Source `@std/fs.nex:59`](../lib/fs.nex#L59)

### `std::fs::rename`

```nex
pub server fn rename(source: str, destination: str) -> result<bool> !{fs}
```

Move an entry within FileScope. An existing destination produces an error.

[Source `@std/fs.nex:54`](../lib/fs.nex#L54)

### `std::fs::stat`

```nex
pub server fn stat(path: str) -> result<Entry> !{fs}
```

Read metadata for one path, including the kind of a symbolic link.

[Source `@std/fs.nex:16`](../lib/fs.nex#L16)

### `std::fs::temp_file`

```nex
pub server fn temp_file(directory: str) -> result<str> !{fs}
```

Exclusively reserve an empty temporary file and return its root-relative path.

[Source `@std/fs.nex:65`](../lib/fs.nex#L65)

### `std::fs::walk`

```nex
pub server fn walk(path: str, depth: i64, limit: i64) -> result<list<Entry>> !{fs}
```

Enumerate directory entries in UTF-8 path order without following symbolic links.

**Parameter `path`** Scope-relative directory. Use "." for the scope root.

**Parameter `depth`** Additional directory levels below the immediate children, from zero through 32.

**Parameter `limit`** Maximum number of visited entries, from one through 4096.

**Error `E_DIRECTORY_LIMIT`** The depth or entry budget was exceeded.

[Source `@std/fs.nex:27`](../lib/fs.nex#L27)

## `std::glob`

Portable matching of slash-separated paths.

Import from `std/glob.nex`.

### `std::glob::matches`

```nex
pub fn matches(pattern: str, value: str) -> result<bool>
```

Match a path with * and ? within one component and ** across entire components.

[Source `@std/glob.nex:33`](../lib/glob.nex#L33)

## `std::hash`

Import from `std/hash.nex`.

### `std::hash::binary`

```nex
pub fn binary(value: bytes) -> i64
```

[Source `@std/hash.nex:7`](../lib/hash.nex#L7)

### `std::hash::boolean`

```nex
pub fn boolean(value: bool) -> i64
```

[Source `@std/hash.nex:6`](../lib/hash.nex#L6)

### `std::hash::equal`

```nex
pub fn equal<T>(left: T, right: T) -> bool
```

[Source `@std/hash.nex:17`](../lib/hash.nex#L17)

### `std::hash::integer`

```nex
pub fn integer(value: i64) -> i64
```

[Source `@std/hash.nex:5`](../lib/hash.nex#L5)

### `std::hash::text`

```nex
pub fn text(value: str) -> i64
```

[Source `@std/hash.nex:16`](../lib/hash.nex#L16)

## `std::hash_map`

Import from `std/hash_map.nex`.

### `std::hash_map::Entry`

```nex
pub struct Entry<K, V>
```

[Source `@std/hash_map.nex:17`](../lib/hash_map.nex#L17)

#### `std::hash_map::Entry::key`

```nex
key: $std::hash_map::Entry::K
```

[Source `@std/hash_map.nex:17`](../lib/hash_map.nex#L17)

#### `std::hash_map::Entry::value`

```nex
value: $std::hash_map::Entry::V
```

[Source `@std/hash_map.nex:17`](../lib/hash_map.nex#L17)

### `std::hash_map::Item`

```nex
pub struct Item<K, V>
```

[Source `@std/hash_map.nex:5`](../lib/hash_map.nex#L5)

#### `std::hash_map::Item::hash`

```nex
hash: i64
```

[Source `@std/hash_map.nex:5`](../lib/hash_map.nex#L5)

#### `std::hash_map::Item::key`

```nex
key: $std::hash_map::Item::K
```

[Source `@std/hash_map.nex:5`](../lib/hash_map.nex#L5)

#### `std::hash_map::Item::value`

```nex
value: $std::hash_map::Item::V
```

[Source `@std/hash_map.nex:5`](../lib/hash_map.nex#L5)

### `std::hash_map::Map`

```nex
pub struct Map<K, V>
```

[Source `@std/hash_map.nex:12`](../lib/hash_map.nex#L12)

#### `std::hash_map::Map::root`

```nex
root: list<std::hash_map::Node<$std::hash_map::Map::K,$std::hash_map::Map::V>>
```

[Source `@std/hash_map.nex:13`](../lib/hash_map.nex#L13)

#### `std::hash_map::Map::hash`

```nex
hash: fn($std::hash_map::Map::K)->i64
```

[Source `@std/hash_map.nex:14`](../lib/hash_map.nex#L14)

#### `std::hash_map::Map::equal`

```nex
equal: fn($std::hash_map::Map::K,$std::hash_map::Map::K)->bool
```

[Source `@std/hash_map.nex:15`](../lib/hash_map.nex#L15)

### `std::hash_map::Node`

```nex
pub struct Node<K, V>
```

[Source `@std/hash_map.nex:6`](../lib/hash_map.nex#L6)

#### `std::hash_map::Node::items`

```nex
items: list<std::hash_map::Item<$std::hash_map::Node::K,$std::hash_map::Node::V>>
```

[Source `@std/hash_map.nex:7`](../lib/hash_map.nex#L7)

#### `std::hash_map::Node::slots`

```nex
slots: list<i64>
```

[Source `@std/hash_map.nex:8`](../lib/hash_map.nex#L8)

#### `std::hash_map::Node::children`

```nex
children: list<std::hash_map::Node<$std::hash_map::Node::K,$std::hash_map::Node::V>>
```

[Source `@std/hash_map.nex:9`](../lib/hash_map.nex#L9)

#### `std::hash_map::Node::count`

```nex
count: i64
```

[Source `@std/hash_map.nex:10`](../lib/hash_map.nex#L10)

### `std::hash_map::empty`

```nex
pub fn empty<K, V>(hash: fn(K) -> i64, equal: fn(K, K) -> bool) -> Map<K, V>
```

[Source `@std/hash_map.nex:125`](../lib/hash_map.nex#L125)

### `std::hash_map::entries`

```nex
pub fn entries<K, V>(map: Map<K, V>) -> list<Entry<K, V>>
```

[Source `@std/hash_map.nex:186`](../lib/hash_map.nex#L186)

### `std::hash_map::get`

```nex
pub fn get<K, V>(map: Map<K, V>, key: K) -> result<V>
```

[Source `@std/hash_map.nex:134`](../lib/hash_map.nex#L134)

### `std::hash_map::has`

```nex
pub fn has<K, V>(map: Map<K, V>, key: K) -> bool
```

[Source `@std/hash_map.nex:157`](../lib/hash_map.nex#L157)

### `std::hash_map::height`

```nex
pub fn height<K, V>(map: Map<K, V>) -> i64
```

[Source `@std/hash_map.nex:211`](../lib/hash_map.nex#L211)

### `std::hash_map::is_empty`

```nex
pub fn is_empty<K, V>(map: Map<K, V>) -> bool
```

[Source `@std/hash_map.nex:159`](../lib/hash_map.nex#L159)

### `std::hash_map::keys`

```nex
pub fn keys<K, V>(map: Map<K, V>) -> list<K>
```

[Source `@std/hash_map.nex:191`](../lib/hash_map.nex#L191)

### `std::hash_map::put`

```nex
pub fn put<K, V>(map: Map<K, V>, key: K, value: V) -> Map<K, V>
```

[Source `@std/hash_map.nex:126`](../lib/hash_map.nex#L126)

### `std::hash_map::remove`

```nex
pub fn remove<K, V>(map: Map<K, V>, key: K) -> Map<K, V>
```

[Source `@std/hash_map.nex:130`](../lib/hash_map.nex#L130)

### `std::hash_map::size`

```nex
pub fn size<K, V>(map: Map<K, V>) -> i64
```

[Source `@std/hash_map.nex:158`](../lib/hash_map.nex#L158)

### `std::hash_map::validate`

```nex
pub fn validate<K, V>(map: Map<K, V>) -> bool
```

[Source `@std/hash_map.nex:244`](../lib/hash_map.nex#L244)

### `std::hash_map::values`

```nex
pub fn values<K, V>(map: Map<K, V>) -> list<V>
```

[Source `@std/hash_map.nex:196`](../lib/hash_map.nex#L196)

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

[Source `@std/hash_set.nex:4`](../lib/hash_set.nex#L4)

### `std::hash_set::add`

```nex
pub fn add<T>(set: Set<T>, value: T) -> Set<T>
```

[Source `@std/hash_set.nex:6`](../lib/hash_set.nex#L6)

### `std::hash_set::difference`

```nex
pub fn difference<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/hash_set.nex:29`](../lib/hash_set.nex#L29)

### `std::hash_set::empty`

```nex
pub fn empty<T>(hash: fn(T) -> i64, equal: fn(T, T) -> bool) -> Set<T>
```

[Source `@std/hash_set.nex:5`](../lib/hash_set.nex#L5)

### `std::hash_set::has`

```nex
pub fn has<T>(set: Set<T>, value: T) -> bool
```

[Source `@std/hash_set.nex:8`](../lib/hash_set.nex#L8)

### `std::hash_set::height`

```nex
pub fn height<T>(set: Set<T>) -> i64
```

[Source `@std/hash_set.nex:12`](../lib/hash_set.nex#L12)

### `std::hash_set::intersection`

```nex
pub fn intersection<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/hash_set.nex:21`](../lib/hash_set.nex#L21)

### `std::hash_set::is_empty`

```nex
pub fn is_empty<T>(set: Set<T>) -> bool
```

[Source `@std/hash_set.nex:11`](../lib/hash_set.nex#L11)

### `std::hash_set::items`

```nex
pub fn items<T>(set: Set<T>) -> list<T>
```

[Source `@std/hash_set.nex:9`](../lib/hash_set.nex#L9)

### `std::hash_set::remove`

```nex
pub fn remove<T>(set: Set<T>, value: T) -> Set<T>
```

[Source `@std/hash_set.nex:7`](../lib/hash_set.nex#L7)

### `std::hash_set::size`

```nex
pub fn size<T>(set: Set<T>) -> i64
```

[Source `@std/hash_set.nex:10`](../lib/hash_set.nex#L10)

### `std::hash_set::union`

```nex
pub fn union<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/hash_set.nex:14`](../lib/hash_set.nex#L14)

### `std::hash_set::validate`

```nex
pub fn validate<T>(set: Set<T>) -> bool
```

[Source `@std/hash_set.nex:13`](../lib/hash_set.nex#L13)

## `std::heap`

Import from `std/heap.nex`.

### `std::heap::Heap`

```nex
pub struct Heap<T>
```

[Source `@std/heap.nex:7`](../lib/heap.nex#L7)

#### `std::heap::Heap::root`

```nex
root: list<std::heap::Node<$std::heap::Heap::T>>
```

[Source `@std/heap.nex:7`](../lib/heap.nex#L7)

#### `std::heap::Heap::compare`

```nex
compare: fn($std::heap::Heap::T,$std::heap::Heap::T)->i64
```

[Source `@std/heap.nex:7`](../lib/heap.nex#L7)

### `std::heap::Node`

```nex
pub struct Node<T>
```

[Source `@std/heap.nex:6`](../lib/heap.nex#L6)

#### `std::heap::Node::value`

```nex
value: $std::heap::Node::T
```

[Source `@std/heap.nex:6`](../lib/heap.nex#L6)

#### `std::heap::Node::left`

```nex
left: list<std::heap::Node<$std::heap::Node::T>>
```

[Source `@std/heap.nex:6`](../lib/heap.nex#L6)

#### `std::heap::Node::right`

```nex
right: list<std::heap::Node<$std::heap::Node::T>>
```

[Source `@std/heap.nex:6`](../lib/heap.nex#L6)

#### `std::heap::Node::rank`

```nex
rank: i64
```

[Source `@std/heap.nex:6`](../lib/heap.nex#L6)

#### `std::heap::Node::count`

```nex
count: i64
```

[Source `@std/heap.nex:6`](../lib/heap.nex#L6)

### `std::heap::Popped`

```nex
pub struct Popped<T>
```

[Source `@std/heap.nex:8`](../lib/heap.nex#L8)

#### `std::heap::Popped::heap`

```nex
heap: std::heap::Heap<$std::heap::Popped::T>
```

[Source `@std/heap.nex:8`](../lib/heap.nex#L8)

#### `std::heap::Popped::value`

```nex
value: $std::heap::Popped::T
```

[Source `@std/heap.nex:8`](../lib/heap.nex#L8)

### `std::heap::ascending`

```nex
pub fn ascending<T: ordered>() -> Heap<T>
```

[Source `@std/heap.nex:23`](../lib/heap.nex#L23)

### `std::heap::descending`

```nex
pub fn descending<T: ordered>() -> Heap<T>
```

[Source `@std/heap.nex:26`](../lib/heap.nex#L26)

### `std::heap::empty`

```nex
pub fn empty<T>(compare: fn(T, T) -> i64) -> Heap<T>
```

[Source `@std/heap.nex:22`](../lib/heap.nex#L22)

### `std::heap::is_empty`

```nex
pub fn is_empty<T>(heap: Heap<T>) -> bool
```

[Source `@std/heap.nex:30`](../lib/heap.nex#L30)

### `std::heap::items`

```nex
pub fn items<T>(heap: Heap<T>) -> list<T>
```

[Source `@std/heap.nex:49`](../lib/heap.nex#L49)

### `std::heap::merge`

```nex
pub fn merge<T>(left: Heap<T>, right: Heap<T>) -> Heap<T>
```

[Source `@std/heap.nex:61`](../lib/heap.nex#L61)

### `std::heap::peek`

```nex
pub fn peek<T>(heap: Heap<T>) -> result<T>
```

[Source `@std/heap.nex:33`](../lib/heap.nex#L33)

### `std::heap::pop`

```nex
pub fn pop<T>(heap: Heap<T>) -> result<Popped<T>>
```

[Source `@std/heap.nex:37`](../lib/heap.nex#L37)

### `std::heap::push_value`

```nex
pub fn push_value<T>(heap: Heap<T>, value: T) -> Heap<T>
```

[Source `@std/heap.nex:32`](../lib/heap.nex#L32)

### `std::heap::rank`

```nex
pub fn rank<T>(heap: Heap<T>) -> i64
```

[Source `@std/heap.nex:31`](../lib/heap.nex#L31)

### `std::heap::size`

```nex
pub fn size<T>(heap: Heap<T>) -> i64
```

[Source `@std/heap.nex:29`](../lib/heap.nex#L29)

### `std::heap::sorted`

```nex
pub fn sorted<T>(heap: Heap<T>) -> list<T>
```

[Source `@std/heap.nex:56`](../lib/heap.nex#L56)

### `std::heap::validate`

```nex
pub fn validate<T>(heap: Heap<T>) -> bool
```

[Source `@std/heap.nex:69`](../lib/heap.nex#L69)

## `std::http`

Import from `std/http.nex`.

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

[Source `@std/http.nex:11`](../lib/http.nex#L11)

#### `std::http::Response::body`

```nex
body: str
```

[Source `@std/http.nex:11`](../lib/http.nex#L11)

#### `std::http::Response::content_type`

```nex
content_type: str
```

[Source `@std/http.nex:11`](../lib/http.nex#L11)

### `std::http::json_response`

```nex
pub fn json_response(status: i64, encoded_body: str) -> Response
```

[Source `@std/http.nex:13`](../lib/http.nex#L13)

### `std::http::text_response`

```nex
pub fn text_response(status: i64, body: str) -> Response
```

[Source `@std/http.nex:16`](../lib/http.nex#L16)

## `std::http_client`

Import from `std/http_client.nex`.

### `std::http_client::Client`

```nex
pub struct Client
```

[Source `@std/http_client.nex:9`](../lib/http_client.nex#L9)

#### `std::http_client::Client::send`

```nex
send: server fn(std::http_client::Request)->result<std::http_client::Response>!{ffi,task}
```

[Source `@std/http_client.nex:9`](../lib/http_client.nex#L9)

### `std::http_client::Header`

```nex
pub struct Header
```

[Source `@std/http_client.nex:3`](../lib/http_client.nex#L3)

#### `std::http_client::Header::name`

```nex
name: str
```

[Source `@std/http_client.nex:3`](../lib/http_client.nex#L3)

#### `std::http_client::Header::value`

```nex
value: bytes
```

[Source `@std/http_client.nex:3`](../lib/http_client.nex#L3)

### `std::http_client::Request`

```nex
pub struct Request
```

[Source `@std/http_client.nex:4`](../lib/http_client.nex#L4)

#### `std::http_client::Request::authority`

```nex
authority: str
```

[Source `@std/http_client.nex:5`](../lib/http_client.nex#L5)

#### `std::http_client::Request::method`

```nex
method: str
```

[Source `@std/http_client.nex:5`](../lib/http_client.nex#L5)

#### `std::http_client::Request::url`

```nex
url: str
```

[Source `@std/http_client.nex:5`](../lib/http_client.nex#L5)

#### `std::http_client::Request::headers`

```nex
headers: list<std::http_client::Header>
```

[Source `@std/http_client.nex:5`](../lib/http_client.nex#L5)

#### `std::http_client::Request::body`

```nex
body: bytes
```

[Source `@std/http_client.nex:5`](../lib/http_client.nex#L5)

#### `std::http_client::Request::reply_limit`

```nex
reply_limit: i64
```

[Source `@std/http_client.nex:6`](../lib/http_client.nex#L6)

#### `std::http_client::Request::timeout_ms`

```nex
timeout_ms: i64
```

[Source `@std/http_client.nex:6`](../lib/http_client.nex#L6)

#### `std::http_client::Request::redirect_limit`

```nex
redirect_limit: i64
```

[Source `@std/http_client.nex:6`](../lib/http_client.nex#L6)

#### `std::http_client::Request::protocol`

```nex
protocol: str
```

[Source `@std/http_client.nex:6`](../lib/http_client.nex#L6)

### `std::http_client::Response`

```nex
pub struct Response
```

[Source `@std/http_client.nex:8`](../lib/http_client.nex#L8)

#### `std::http_client::Response::status`

```nex
status: i64
```

[Source `@std/http_client.nex:8`](../lib/http_client.nex#L8)

#### `std::http_client::Response::headers`

```nex
headers: list<std::http_client::Header>
```

[Source `@std/http_client.nex:8`](../lib/http_client.nex#L8)

#### `std::http_client::Response::body`

```nex
body: bytes
```

[Source `@std/http_client.nex:8`](../lib/http_client.nex#L8)

#### `std::http_client::Response::protocol`

```nex
protocol: str
```

[Source `@std/http_client.nex:8`](../lib/http_client.nex#L8)

#### `std::http_client::Response::url`

```nex
url: str
```

[Source `@std/http_client.nex:8`](../lib/http_client.nex#L8)

### `std::http_client::client_context`

```nex
pub server fn client_context(send:server fn(Request)->result<Response> !{task,ffi})->Client
```

[Source `@std/http_client.nex:10`](../lib/http_client.nex#L10)

### `std::http_client::execute`

```nex
pub server fn execute(ctx:Client,value:Request)->result<Response> !{task,ffi}
```

[Source `@std/http_client.nex:63`](../lib/http_client.nex#L63)

### `std::http_client::get`

```nex
pub server fn get(ctx:Client,authority:str,url:str,timeout_ms:i64)->result<Response> !{task,ffi}
```

[Source `@std/http_client.nex:64`](../lib/http_client.nex#L64)

### `std::http_client::get_json`

```nex
pub server fn get_json<T:wire>(ctx:Client,authority:str,url:str,timeout_ms:i64)->result<T> !{task,ffi}
```

[Source `@std/http_client.nex:69`](../lib/http_client.nex#L69)

### `std::http_client::header`

```nex
pub fn header(name:str,value:str)->Header
```

[Source `@std/http_client.nex:11`](../lib/http_client.nex#L11)

### `std::http_client::json`

```nex
pub fn json<T:wire>(value:Response)->result<T>
```

[Source `@std/http_client.nex:67`](../lib/http_client.nex#L67)

### `std::http_client::limits`

```nex
pub fn limits(value:Request,reply_limit:i64,redirect_limit:i64,protocol:str)->Request
```

[Source `@std/http_client.nex:18`](../lib/http_client.nex#L18)

### `std::http_client::post`

```nex
pub server fn post(ctx:Client,authority:str,url:str,body:bytes,timeout_ms:i64)->result<Response> !{task,ffi}
```

[Source `@std/http_client.nex:65`](../lib/http_client.nex#L65)

### `std::http_client::request`

```nex
pub fn request(authority:str,method:str,url:str,body:bytes,timeout_ms:i64)->Request
```

[Source `@std/http_client.nex:12`](../lib/http_client.nex#L12)

### `std::http_client::require_success`

```nex
pub fn require_success(value:Response)->result<Response>
```

[Source `@std/http_client.nex:68`](../lib/http_client.nex#L68)

### `std::http_client::text`

```nex
pub fn text(value:Response)->result<str>
```

[Source `@std/http_client.nex:66`](../lib/http_client.nex#L66)

### `std::http_client::url_component`

```nex
pub fn url_component(value:str)->str
```

[Source `@std/http_client.nex:29`](../lib/http_client.nex#L29)

### `std::http_client::validate`

```nex
pub fn validate(value:Request)->result<bool>
```

[Source `@std/http_client.nex:34`](../lib/http_client.nex#L34)

### `std::http_client::with_header`

```nex
pub fn with_header(value:Request,name:str,text:str)->Request
```

[Source `@std/http_client.nex:15`](../lib/http_client.nex#L15)

## `std::http_files`

Import from `std/http_files.nex`.

### `std::http_files::Event`

```nex
pub struct Event
```

[Source `@std/http_files.nex:29`](../lib/http_files.nex#L29)

#### `std::http_files::Event::kind`

```nex
kind: str
```

[Source `@std/http_files.nex:30`](../lib/http_files.nex#L30)

#### `std::http_files::Event::peer`

```nex
peer: str
```

[Source `@std/http_files.nex:31`](../lib/http_files.nex#L31)

#### `std::http_files::Event::topic`

```nex
topic: str
```

[Source `@std/http_files.nex:32`](../lib/http_files.nex#L32)

#### `std::http_files::Event::text`

```nex
text: str
```

[Source `@std/http_files.nex:33`](../lib/http_files.nex#L33)

#### `std::http_files::Event::data`

```nex
data: bytes
```

[Source `@std/http_files.nex:34`](../lib/http_files.nex#L34)

#### `std::http_files::Event::binary`

```nex
binary: bool
```

[Source `@std/http_files.nex:35`](../lib/http_files.nex#L35)

#### `std::http_files::Event::job_id`

```nex
job_id: str
```

[Source `@std/http_files.nex:36`](../lib/http_files.nex#L36)

#### `std::http_files::Event::attempt`

```nex
attempt: i64
```

[Source `@std/http_files.nex:37`](../lib/http_files.nex#L37)

### `std::http_files::Field`

```nex
pub struct Field
```

[Source `@std/http_files.nex:12`](../lib/http_files.nex#L12)

#### `std::http_files::Field::name`

```nex
name: str
```

[Source `@std/http_files.nex:12`](../lib/http_files.nex#L12)

#### `std::http_files::Field::value`

```nex
value: str
```

[Source `@std/http_files.nex:12`](../lib/http_files.nex#L12)

### `std::http_files::Job`

```nex
pub struct Job
```

[Source `@std/http_files.nex:22`](../lib/http_files.nex#L22)

#### `std::http_files::Job::id`

```nex
id: str
```

[Source `@std/http_files.nex:23`](../lib/http_files.nex#L23)

#### `std::http_files::Job::state`

```nex
state: str
```

[Source `@std/http_files.nex:24`](../lib/http_files.nex#L24)

#### `std::http_files::Job::output`

```nex
output: str
```

[Source `@std/http_files.nex:25`](../lib/http_files.nex#L25)

#### `std::http_files::Job::error`

```nex
error: str
```

[Source `@std/http_files.nex:26`](../lib/http_files.nex#L26)

### `std::http_files::Object`

```nex
pub struct Object
```

[Source `@std/http_files.nex:14`](../lib/http_files.nex#L14)

#### `std::http_files::Object::id`

```nex
id: str
```

[Source `@std/http_files.nex:15`](../lib/http_files.nex#L15)

#### `std::http_files::Object::name`

```nex
name: str
```

[Source `@std/http_files.nex:16`](../lib/http_files.nex#L16)

#### `std::http_files::Object::content_type`

```nex
content_type: str
```

[Source `@std/http_files.nex:17`](../lib/http_files.nex#L17)

#### `std::http_files::Object::sha256`

```nex
sha256: str
```

[Source `@std/http_files.nex:18`](../lib/http_files.nex#L18)

#### `std::http_files::Object::size`

```nex
size: i64
```

[Source `@std/http_files.nex:19`](../lib/http_files.nex#L19)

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

[Source `@std/http_files.nex:192`](../lib/http_files.nex#L192)

#### `std::http_files::PublicObject::id`

```nex
id: str
```

[Source `@std/http_files.nex:193`](../lib/http_files.nex#L193)

#### `std::http_files::PublicObject::name`

```nex
name: str
```

[Source `@std/http_files.nex:194`](../lib/http_files.nex#L194)

#### `std::http_files::PublicObject::content_type`

```nex
content_type: str
```

[Source `@std/http_files.nex:195`](../lib/http_files.nex#L195)

#### `std::http_files::PublicObject::size`

```nex
size: i64
```

[Source `@std/http_files.nex:196`](../lib/http_files.nex#L196)

### `std::http_files::Request`

```nex
pub struct Request
```

[Source `@std/http_files.nex:40`](../lib/http_files.nex#L40)

#### `std::http_files::Request::method`

```nex
method: str
```

[Source `@std/http_files.nex:41`](../lib/http_files.nex#L41)

#### `std::http_files::Request::path`

```nex
path: str
```

[Source `@std/http_files.nex:42`](../lib/http_files.nex#L42)

#### `std::http_files::Request::query`

```nex
query: str
```

[Source `@std/http_files.nex:43`](../lib/http_files.nex#L43)

#### `std::http_files::Request::user`

```nex
user: str
```

[Source `@std/http_files.nex:44`](../lib/http_files.nex#L44)

#### `std::http_files::Request::request_id`

```nex
request_id: str
```

[Source `@std/http_files.nex:45`](../lib/http_files.nex#L45)

#### `std::http_files::Request::content_type`

```nex
content_type: str
```

[Source `@std/http_files.nex:46`](../lib/http_files.nex#L46)

#### `std::http_files::Request::parts`

```nex
parts: list<std::http_files::Part>
```

[Source `@std/http_files.nex:47`](../lib/http_files.nex#L47)

#### `std::http_files::Request::headers`

```nex
headers: list<std::http_files::Field>
```

[Source `@std/http_files.nex:48`](../lib/http_files.nex#L48)

#### `std::http_files::Request::cookies`

```nex
cookies: list<std::http_files::Field>
```

[Source `@std/http_files.nex:49`](../lib/http_files.nex#L49)

#### `std::http_files::Request::fields`

```nex
fields: list<std::http_files::Field>
```

[Source `@std/http_files.nex:50`](../lib/http_files.nex#L50)

#### `std::http_files::Request::csrf`

```nex
csrf: str
```

[Source `@std/http_files.nex:51`](../lib/http_files.nex#L51)

#### `std::http_files::Request::objects`

```nex
objects: list<std::http_files::Object>
```

[Source `@std/http_files.nex:52`](../lib/http_files.nex#L52)

#### `std::http_files::Request::jobs`

```nex
jobs: list<std::http_files::Job>
```

[Source `@std/http_files.nex:53`](../lib/http_files.nex#L53)

#### `std::http_files::Request::event`

```nex
event: std::http_files::Event
```

[Source `@std/http_files.nex:54`](../lib/http_files.nex#L54)

### `std::http_files::Response`

```nex
pub struct Response
```

[Source `@std/http_files.nex:57`](../lib/http_files.nex#L57)

#### `std::http_files::Response::status`

```nex
status: i64
```

[Source `@std/http_files.nex:58`](../lib/http_files.nex#L58)

#### `std::http_files::Response::body`

```nex
body: str
```

[Source `@std/http_files.nex:59`](../lib/http_files.nex#L59)

#### `std::http_files::Response::content_type`

```nex
content_type: str
```

[Source `@std/http_files.nex:60`](../lib/http_files.nex#L60)

#### `std::http_files::Response::action`

```nex
action: i64
```

[Source `@std/http_files.nex:61`](../lib/http_files.nex#L61)

#### `std::http_files::Response::object`

```nex
object: str
```

[Source `@std/http_files.nex:62`](../lib/http_files.nex#L62)

#### `std::http_files::Response::location`

```nex
location: str
```

[Source `@std/http_files.nex:63`](../lib/http_files.nex#L63)

#### `std::http_files::Response::cookies`

```nex
cookies: list<std::http_files::Field>
```

[Source `@std/http_files.nex:64`](../lib/http_files.nex#L64)

#### `std::http_files::Response::data`

```nex
data: bytes
```

[Source `@std/http_files.nex:65`](../lib/http_files.nex#L65)

#### `std::http_files::Response::job_key`

```nex
job_key: str
```

[Source `@std/http_files.nex:66`](../lib/http_files.nex#L66)

### `std::http_files::broadcast`

```nex
pub fn broadcast(topic: str, message: str) -> Response
```

[Source `@std/http_files.nex:126`](../lib/http_files.nex#L126)

### `std::http_files::download`

```nex
pub fn download(id: str, content_type: str) -> Response
```

[Source `@std/http_files.nex:90`](../lib/http_files.nex#L90)

### `std::http_files::download_legacy`

```nex
pub fn download_legacy(name: str, content_type: str) -> Response
```

[Source `@std/http_files.nex:94`](../lib/http_files.nex#L94)

### `std::http_files::download_public`

```nex
pub fn download_public(id: str) -> Response
```

[Source `@std/http_files.nex:162`](../lib/http_files.nex#L162)

### `std::http_files::enqueue`

```nex
pub fn enqueue(name: str, key: str, payload: str) -> Response
```

[Source `@std/http_files.nex:138`](../lib/http_files.nex#L138)

### `std::http_files::field`

```nex
pub fn field(values: list<Field>, name: str) -> str
```

[Source `@std/http_files.nex:69`](../lib/http_files.nex#L69)

### `std::http_files::play_media`

```nex
pub fn play_media(id: str) -> Response
```

[Source `@std/http_files.nex:166`](../lib/http_files.nex#L166)

### `std::http_files::play_public_media`

```nex
pub fn play_public_media(id: str) -> Response
```

[Source `@std/http_files.nex:170`](../lib/http_files.nex#L170)

### `std::http_files::prepare_public_video`

```nex
pub fn prepare_public_video(id: str) -> Response
```

Stream a public MP4 or prepare a reusable browser MP4 from an AVI or MKV on GET.

[Source `@std/http_files.nex:217`](../lib/http_files.nex#L217)

### `std::http_files::public_by_id`

```nex
pub server fn public_by_id(id: str) -> result<PublicObject> !{db}
```

Look up public metadata by ID. Private and missing files both return NOT_FOUND.

[Source `@std/http_files.nex:205`](../lib/http_files.nex#L205)

### `std::http_files::public_by_name`

```nex
pub server fn public_by_name(name: str) -> result<PublicObject> !{db}
```

Match the exact public display name. For duplicates, return the entry with the smallest ID.

[Source `@std/http_files.nex:211`](../lib/http_files.nex#L211)

### `std::http_files::public_catalog`

```nex
pub fn public_catalog() -> Response
```

[Source `@std/http_files.nex:150`](../lib/http_files.nex#L150)

### `std::http_files::public_objects`

```nex
pub server fn public_objects(after: str) -> result<list<PublicObject>> !{db}
```

Read up to 100 public files ordered by ID. Pass the last ID for the next page or "" for the first page.

[Source `@std/http_files.nex:200`](../lib/http_files.nex#L200)

### `std::http_files::public_thumbnail`

```nex
pub fn public_thumbnail(id: str) -> Response
```

Serve a public JPEG or GIF, or prepare a reusable JPEG thumbnail from an AVI, MKV or MP4 on GET.

[Source `@std/http_files.nex:227`](../lib/http_files.nex#L227)

### `std::http_files::publish`

```nex
pub fn publish(body: str, content_type: str) -> Response
```

[Source `@std/http_files.nex:82`](../lib/http_files.nex#L82)

### `std::http_files::publish_and_redirect`

```nex
pub fn publish_and_redirect(location: str) -> Response
```

[Source `@std/http_files.nex:86`](../lib/http_files.nex#L86)

### `std::http_files::publish_public`

```nex
pub fn publish_public(body: str, content_type: str) -> Response
```

[Source `@std/http_files.nex:154`](../lib/http_files.nex#L154)

### `std::http_files::publish_public_and_redirect`

```nex
pub fn publish_public_and_redirect(location: str) -> Response
```

[Source `@std/http_files.nex:158`](../lib/http_files.nex#L158)

### `std::http_files::redirect`

```nex
pub fn redirect(location: str) -> Response
```

[Source `@std/http_files.nex:110`](../lib/http_files.nex#L110)

### `std::http_files::remove`

```nex
pub fn remove(id: str) -> Response
```

[Source `@std/http_files.nex:98`](../lib/http_files.nex#L98)

### `std::http_files::remove_and_redirect`

```nex
pub fn remove_and_redirect(id: str, location: str) -> Response
```

[Source `@std/http_files.nex:102`](../lib/http_files.nex#L102)

### `std::http_files::remove_many`

```nex
pub fn remove_many(ids: list<str>) -> Response
```

[Source `@std/http_files.nex:142`](../lib/http_files.nex#L142)

### `std::http_files::remove_many_and_redirect`

```nex
pub fn remove_many_and_redirect(ids: list<str>, location: str) -> Response
```

[Source `@std/http_files.nex:146`](../lib/http_files.nex#L146)

### `std::http_files::respond`

```nex
pub fn respond(status: i64, body: str, content_type: str) -> Response
```

[Source `@std/http_files.nex:78`](../lib/http_files.nex#L78)

### `std::http_files::respond_bytes`

```nex
pub fn respond_bytes(status: i64, body: bytes, content_type: str) -> Response
```

Return an ordinary HTTP body of up to 1 MiB with the supplied MIME type.

[Source `@std/http_files.nex:222`](../lib/http_files.nex#L222)

### `std::http_files::send_bytes`

```nex
pub fn send_bytes(message: bytes) -> Response
```

[Source `@std/http_files.nex:134`](../lib/http_files.nex#L134)

### `std::http_files::send_text`

```nex
pub fn send_text(message: str) -> Response
```

[Source `@std/http_files.nex:130`](../lib/http_files.nex#L130)

### `std::http_files::set_public`

```nex
pub fn set_public(id: str, visible: bool) -> Response
```

[Source `@std/http_files.nex:182`](../lib/http_files.nex#L182)

### `std::http_files::sign_in`

```nex
pub fn sign_in(location: str) -> Response
```

[Source `@std/http_files.nex:106`](../lib/http_files.nex#L106)

### `std::http_files::subscribe`

```nex
pub fn subscribe(topic: str) -> Response
```

[Source `@std/http_files.nex:122`](../lib/http_files.nex#L122)

### `std::http_files::thumbnail`

```nex
pub fn thumbnail(id: str) -> Response
```

[Source `@std/http_files.nex:114`](../lib/http_files.nex#L114)

### `std::http_files::transcode`

```nex
pub fn transcode(id: str) -> Response
```

[Source `@std/http_files.nex:118`](../lib/http_files.nex#L118)

### `std::http_files::transcode_audio`

```nex
pub fn transcode_audio(id: str) -> Response
```

[Source `@std/http_files.nex:178`](../lib/http_files.nex#L178)

### `std::http_files::transcode_video`

```nex
pub fn transcode_video(id: str) -> Response
```

[Source `@std/http_files.nex:174`](../lib/http_files.nex#L174)

### `std::http_files::with_cookie`

```nex
pub fn with_cookie(response: Response, name: str, value: str) -> Response
```

[Source `@std/http_files.nex:186`](../lib/http_files.nex#L186)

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

[Source `@std/http_stream.nex:10`](../lib/http_stream.nex#L10)

#### `std::http_stream::Chunk::data`

```nex
data: bytes
```

[Source `@std/http_stream.nex:10`](../lib/http_stream.nex#L10)

#### `std::http_stream::Chunk::done`

```nex
done: bool
```

[Source `@std/http_stream.nex:10`](../lib/http_stream.nex#L10)

### `std::http_stream::Client`

```nex
pub struct Client
```

[Source `@std/http_stream.nex:11`](../lib/http_stream.nex#L11)

#### `std::http_stream::Client::open`

```nex
open: server fn(std::http_stream::Request)->result<std::http_stream::Response>!{ffi,task}
```

[Source `@std/http_stream.nex:12`](../lib/http_stream.nex#L12)

#### `std::http_stream::Client::read`

```nex
read: server fn(std::http_stream::Body,i64)->result<std::http_stream::Chunk>!{ffi,task}
```

[Source `@std/http_stream.nex:13`](../lib/http_stream.nex#L13)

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

[Source `@std/http_stream.nex:6`](../lib/http_stream.nex#L6)

#### `std::http_stream::Request::url`

```nex
url: str
```

[Source `@std/http_stream.nex:6`](../lib/http_stream.nex#L6)

#### `std::http_stream::Request::headers`

```nex
headers: list<std::http_client::Header>
```

[Source `@std/http_stream.nex:6`](../lib/http_stream.nex#L6)

#### `std::http_stream::Request::body`

```nex
body: bytes
```

[Source `@std/http_stream.nex:6`](../lib/http_stream.nex#L6)

#### `std::http_stream::Request::total_limit`

```nex
total_limit: i64
```

[Source `@std/http_stream.nex:7`](../lib/http_stream.nex#L7)

#### `std::http_stream::Request::timeout_ms`

```nex
timeout_ms: i64
```

[Source `@std/http_stream.nex:7`](../lib/http_stream.nex#L7)

#### `std::http_stream::Request::redirect_limit`

```nex
redirect_limit: i64
```

[Source `@std/http_stream.nex:7`](../lib/http_stream.nex#L7)

#### `std::http_stream::Request::protocol`

```nex
protocol: str
```

[Source `@std/http_stream.nex:7`](../lib/http_stream.nex#L7)

### `std::http_stream::Response`

```nex
pub struct Response
```

[Source `@std/http_stream.nex:9`](../lib/http_stream.nex#L9)

#### `std::http_stream::Response::status`

```nex
status: i64
```

[Source `@std/http_stream.nex:9`](../lib/http_stream.nex#L9)

#### `std::http_stream::Response::headers`

```nex
headers: list<std::http_client::Header>
```

[Source `@std/http_stream.nex:9`](../lib/http_stream.nex#L9)

#### `std::http_stream::Response::body`

```nex
body: std::http_stream::Body
```

[Source `@std/http_stream.nex:9`](../lib/http_stream.nex#L9)

#### `std::http_stream::Response::protocol`

```nex
protocol: str
```

[Source `@std/http_stream.nex:9`](../lib/http_stream.nex#L9)

#### `std::http_stream::Response::url`

```nex
url: str
```

[Source `@std/http_stream.nex:9`](../lib/http_stream.nex#L9)

### `std::http_stream::client_context`

```nex
pub server fn client_context(open:server fn(Request)->result<Response> !{task,ffi},read:server fn(Body,i64)->result<Chunk> !{task,ffi})->Client
```

[Source `@std/http_stream.nex:15`](../lib/http_stream.nex#L15)

### `std::http_stream::close`

```nex
pub server fn close(body:Body)->bool !{task,ffi}
```

[Source `@std/http_stream.nex:28`](../lib/http_stream.nex#L28)

### `std::http_stream::download`

```nex
pub server fn download(ctx:Client,value:Request,path:str)->result<i64> !{task,ffi,fs}
```

[Source `@std/http_stream.nex:29`](../lib/http_stream.nex#L29)

### `std::http_stream::get`

```nex
pub server fn get(ctx:Client,authority:str,url:str,total_limit:i64,timeout_ms:i64)->result<Response> !{task,ffi}
```

[Source `@std/http_stream.nex:22`](../lib/http_stream.nex#L22)

### `std::http_stream::open`

```nex
pub server fn open(ctx:Client,value:Request)->result<Response> !{task,ffi}
```

[Source `@std/http_stream.nex:21`](../lib/http_stream.nex#L21)

### `std::http_stream::read`

```nex
pub server fn read(ctx:Client,body:Body,maximum:i64)->result<Chunk> !{task,ffi}
```

[Source `@std/http_stream.nex:23`](../lib/http_stream.nex#L23)

### `std::http_stream::request`

```nex
pub fn request(authority:str,method:str,url:str,body:bytes,total_limit:i64,timeout_ms:i64)->Request
```

[Source `@std/http_stream.nex:16`](../lib/http_stream.nex#L16)

### `std::http_stream::validate`

```nex
pub fn validate(value:Request)->result<bool>
```

[Source `@std/http_stream.nex:17`](../lib/http_stream.nex#L17)

## `std::insertion_ordered_map`

Import from `std/insertion_ordered_map.nex`.

### `std::insertion_ordered_map::Binding`

```nex
pub struct Binding<K, V>
```

[Source `@std/insertion_ordered_map.nex:6`](../lib/insertion_ordered_map.nex#L6)

#### `std::insertion_ordered_map::Binding::position`

```nex
position: i64
```

[Source `@std/insertion_ordered_map.nex:6`](../lib/insertion_ordered_map.nex#L6)

#### `std::insertion_ordered_map::Binding::entry`

```nex
entry: std::insertion_ordered_map::Entry<$std::insertion_ordered_map::Binding::K,$std::insertion_ordered_map::Binding::V>
```

[Source `@std/insertion_ordered_map.nex:6`](../lib/insertion_ordered_map.nex#L6)

### `std::insertion_ordered_map::Entry`

```nex
pub struct Entry<K, V>
```

[Source `@std/insertion_ordered_map.nex:5`](../lib/insertion_ordered_map.nex#L5)

#### `std::insertion_ordered_map::Entry::key`

```nex
key: $std::insertion_ordered_map::Entry::K
```

[Source `@std/insertion_ordered_map.nex:5`](../lib/insertion_ordered_map.nex#L5)

#### `std::insertion_ordered_map::Entry::value`

```nex
value: $std::insertion_ordered_map::Entry::V
```

[Source `@std/insertion_ordered_map.nex:5`](../lib/insertion_ordered_map.nex#L5)

### `std::insertion_ordered_map::Map`

```nex
pub struct Map<K, V>
```

[Source `@std/insertion_ordered_map.nex:7`](../lib/insertion_ordered_map.nex#L7)

#### `std::insertion_ordered_map::Map::by_key`

```nex
by_key: std::hash_map::Map<$std::insertion_ordered_map::Map::K,std::insertion_ordered_map::Binding<$std::insertion_ordered_map::Map::K,$std::insertion_ordered_map::Map::V>>
```

[Source `@std/insertion_ordered_map.nex:8`](../lib/insertion_ordered_map.nex#L8)

#### `std::insertion_ordered_map::Map::by_position`

```nex
by_position: std::ordered_map::Map<i64,std::insertion_ordered_map::Entry<$std::insertion_ordered_map::Map::K,$std::insertion_ordered_map::Map::V>>
```

[Source `@std/insertion_ordered_map.nex:9`](../lib/insertion_ordered_map.nex#L9)

#### `std::insertion_ordered_map::Map::next_position`

```nex
next_position: i64
```

[Source `@std/insertion_ordered_map.nex:10`](../lib/insertion_ordered_map.nex#L10)

### `std::insertion_ordered_map::empty`

```nex
pub fn empty<K, V>(hash: fn(K) -> i64, equal: fn(K, K) -> bool) -> Map<K, V>
```

[Source `@std/insertion_ordered_map.nex:18`](../lib/insertion_ordered_map.nex#L18)

### `std::insertion_ordered_map::entries`

```nex
pub fn entries<K, V>(map: Map<K, V>) -> list<Entry<K, V>>
```

[Source `@std/insertion_ordered_map.nex:31`](../lib/insertion_ordered_map.nex#L31)

### `std::insertion_ordered_map::get`

```nex
pub fn get<K, V>(map: Map<K, V>, key: K) -> result<V>
```

[Source `@std/insertion_ordered_map.nex:26`](../lib/insertion_ordered_map.nex#L26)

### `std::insertion_ordered_map::has`

```nex
pub fn has<K, V>(map: Map<K, V>, key: K) -> bool
```

[Source `@std/insertion_ordered_map.nex:25`](../lib/insertion_ordered_map.nex#L25)

### `std::insertion_ordered_map::is_empty`

```nex
pub fn is_empty<K, V>(map: Map<K, V>) -> bool
```

[Source `@std/insertion_ordered_map.nex:24`](../lib/insertion_ordered_map.nex#L24)

### `std::insertion_ordered_map::keys`

```nex
pub fn keys<K, V>(map: Map<K, V>) -> list<K>
```

[Source `@std/insertion_ordered_map.nex:32`](../lib/insertion_ordered_map.nex#L32)

### `std::insertion_ordered_map::put`

```nex
pub fn put<K, V>(map: Map<K, V>, key: K, value: V) -> Map<K, V>
```

[Source `@std/insertion_ordered_map.nex:53`](../lib/insertion_ordered_map.nex#L53)

### `std::insertion_ordered_map::remove`

```nex
pub fn remove<K, V>(map: Map<K, V>, key: K) -> Map<K, V>
```

[Source `@std/insertion_ordered_map.nex:66`](../lib/insertion_ordered_map.nex#L66)

### `std::insertion_ordered_map::size`

```nex
pub fn size<K, V>(map: Map<K, V>) -> i64
```

[Source `@std/insertion_ordered_map.nex:23`](../lib/insertion_ordered_map.nex#L23)

### `std::insertion_ordered_map::values`

```nex
pub fn values<K, V>(map: Map<K, V>) -> list<V>
```

[Source `@std/insertion_ordered_map.nex:35`](../lib/insertion_ordered_map.nex#L35)

## `std::integers`

Checked conversion and arithmetic for fixed-width integer values.

Import from `std/integers.nex`.

### `std::integers::U64`

```nex
pub struct U64
```

An unsigned 64-bit value stored as two unsigned 32-bit words.

[Source `@std/integers.nex:10`](../lib/integers.nex#L10)

#### `std::integers::U64::high`

```nex
high: i64
```

[Source `@std/integers.nex:10`](../lib/integers.nex#L10)

#### `std::integers::U64::low`

```nex
low: i64
```

[Source `@std/integers.nex:10`](../lib/integers.nex#L10)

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

[Source `@std/integers.nex:7`](../lib/integers.nex#L7)

#### `std::integers::Width::I16`

```nex
I16()
```

[Source `@std/integers.nex:7`](../lib/integers.nex#L7)

#### `std::integers::Width::I32`

```nex
I32()
```

[Source `@std/integers.nex:7`](../lib/integers.nex#L7)

#### `std::integers::Width::U8`

```nex
U8()
```

[Source `@std/integers.nex:7`](../lib/integers.nex#L7)

#### `std::integers::Width::U16`

```nex
U16()
```

[Source `@std/integers.nex:7`](../lib/integers.nex#L7)

#### `std::integers::Width::U32`

```nex
U32()
```

[Source `@std/integers.nex:7`](../lib/integers.nex#L7)

### `std::integers::add`

```nex
pub fn add(width: Width, left: i64, right: i64) -> result<i64>
```

Add operands and return a range error if either operand or the result does not fit.

[Source `@std/integers.nex:34`](../lib/integers.nex#L34)

### `std::integers::add_u64`

```nex
pub fn add_u64(left: U64, right: U64) -> result<U64>
```

Add two full-range unsigned 64-bit values, rejecting overflow.

[Source `@std/integers.nex:100`](../lib/integers.nex#L100)

### `std::integers::divide`

```nex
pub fn divide(width: Width, left: i64, right: i64) -> result<i64>
```

Divide toward zero. Division by zero and an out-of-range quotient return errors.

[Source `@std/integers.nex:58`](../lib/integers.nex#L58)

### `std::integers::format_u64`

```nex
pub fn format_u64(value: U64) -> result<str>
```

Format an unsigned 64-bit integer exactly in decimal.

[Source `@std/integers.nex:89`](../lib/integers.nex#L89)

### `std::integers::multiply`

```nex
pub fn multiply(width: Width, left: i64, right: i64) -> result<i64>
```

Multiply operands with range checking, including unsigned 32-bit overflow.

[Source `@std/integers.nex:48`](../lib/integers.nex#L48)

### `std::integers::narrow`

```nex
pub fn narrow(width: Width, value: i64) -> result<i64>
```

Check that a value fits the selected width.

[Source `@std/integers.nex:26`](../lib/integers.nex#L26)

### `std::integers::parse_u64`

```nex
pub fn parse_u64(text: str) -> result<U64>
```

Parse the entire unsigned 64-bit decimal range.

[Source `@std/integers.nex:73`](../lib/integers.nex#L73)

### `std::integers::subtract`

```nex
pub fn subtract(width: Width, left: i64, right: i64) -> result<i64>
```

Subtract operands with range checking.

[Source `@std/integers.nex:41`](../lib/integers.nex#L41)

### `std::integers::subtract_u64`

```nex
pub fn subtract_u64(left: U64, right: U64) -> result<U64>
```

Subtract two full-range unsigned 64-bit values, rejecting underflow.

[Source `@std/integers.nex:108`](../lib/integers.nex#L108)

### `std::integers::u64`

```nex
pub fn u64(high: i64, low: i64) -> result<U64>
```

Construct an unsigned 64-bit value from its two words.

[Source `@std/integers.nex:66`](../lib/integers.nex#L66)

## `std::java_int`

Import from `std/java_int.nex`.

### `std::java_int::ArithmeticError`

```nex
pub struct ArithmeticError
```

[Source `@std/java_int.nex:6`](../lib/java_int.nex#L6)

#### `std::java_int::ArithmeticError::operation`

```nex
operation: str
```

[Source `@std/java_int.nex:6`](../lib/java_int.nex#L6)

### `std::java_int::Int32`

```nex
pub struct Int32
```

[Source `@std/java_int.nex:5`](../lib/java_int.nex#L5)

#### `std::java_int::Int32::value`

```nex
value: i64
```

[Source `@std/java_int.nex:5`](../lib/java_int.nex#L5)

### `std::java_int::add`

```nex
pub fn add(left: Int32, right: Int32) -> Int32
```

[Source `@std/java_int.nex:19`](../lib/java_int.nex#L19)

### `std::java_int::bit_and`

```nex
pub fn bit_and(left: Int32, right: Int32) -> Int32
```

[Source `@std/java_int.nex:52`](../lib/java_int.nex#L52)

### `std::java_int::bit_not`

```nex
pub fn bit_not(value: Int32) -> Int32
```

[Source `@std/java_int.nex:55`](../lib/java_int.nex#L55)

### `std::java_int::bit_or`

```nex
pub fn bit_or(left: Int32, right: Int32) -> Int32
```

[Source `@std/java_int.nex:53`](../lib/java_int.nex#L53)

### `std::java_int::bit_xor`

```nex
pub fn bit_xor(left: Int32, right: Int32) -> Int32
```

[Source `@std/java_int.nex:54`](../lib/java_int.nex#L54)

### `std::java_int::divide`

```nex
pub fn divide(left: Int32, right: Int32) -> Int32 !{throw}
```

[Source `@std/java_int.nex:23`](../lib/java_int.nex#L23)

### `std::java_int::from_i64`

```nex
pub fn from_i64(value: i64) -> Int32
```

[Source `@std/java_int.nex:12`](../lib/java_int.nex#L12)

### `std::java_int::multiply`

```nex
pub fn multiply(left: Int32, right: Int32) -> Int32
```

[Source `@std/java_int.nex:21`](../lib/java_int.nex#L21)

### `std::java_int::narrow_byte`

```nex
pub fn narrow_byte(value: Int32) -> Int32
```

[Source `@std/java_int.nex:75`](../lib/java_int.nex#L75)

### `std::java_int::narrow_char`

```nex
pub fn narrow_char(value: Int32) -> Int32
```

[Source `@std/java_int.nex:85`](../lib/java_int.nex#L85)

### `std::java_int::narrow_short`

```nex
pub fn narrow_short(value: Int32) -> Int32
```

[Source `@std/java_int.nex:80`](../lib/java_int.nex#L80)

### `std::java_int::negate`

```nex
pub fn negate(value: Int32) -> Int32
```

[Source `@std/java_int.nex:22`](../lib/java_int.nex#L22)

### `std::java_int::remainder`

```nex
pub fn remainder(left: Int32, right: Int32) -> Int32 !{throw}
```

[Source `@std/java_int.nex:28`](../lib/java_int.nex#L28)

### `std::java_int::shift_left`

```nex
pub fn shift_left(value: Int32, distance: i64) -> Int32
```

[Source `@std/java_int.nex:63`](../lib/java_int.nex#L63)

### `std::java_int::shift_right`

```nex
pub fn shift_right(value: Int32, distance: i64) -> Int32
```

[Source `@std/java_int.nex:66`](../lib/java_int.nex#L66)

### `std::java_int::subtract`

```nex
pub fn subtract(left: Int32, right: Int32) -> Int32
```

[Source `@std/java_int.nex:20`](../lib/java_int.nex#L20)

### `std::java_int::to_i64`

```nex
pub fn to_i64(value: Int32) -> i64
```

[Source `@std/java_int.nex:18`](../lib/java_int.nex#L18)

### `std::java_int::unsigned_shift_right`

```nex
pub fn unsigned_shift_right(value: Int32, distance: i64) -> Int32
```

[Source `@std/java_int.nex:72`](../lib/java_int.nex#L72)

## `std::java_long`

Import from `std/java_long.nex`.

### `std::java_long::ArithmeticError`

```nex
pub struct ArithmeticError
```

[Source `@std/java_long.nex:6`](../lib/java_long.nex#L6)

#### `std::java_long::ArithmeticError::operation`

```nex
operation: str
```

[Source `@std/java_long.nex:6`](../lib/java_long.nex#L6)

### `std::java_long::Int64`

```nex
pub struct Int64
```

[Source `@std/java_long.nex:5`](../lib/java_long.nex#L5)

#### `std::java_long::Int64::value`

```nex
value: i64
```

[Source `@std/java_long.nex:5`](../lib/java_long.nex#L5)

### `std::java_long::add`

```nex
pub fn add(left: Int64, right: Int64) -> Int64
```

[Source `@std/java_long.nex:16`](../lib/java_long.nex#L16)

### `std::java_long::bit_and`

```nex
pub fn bit_and(left: Int64, right: Int64) -> Int64
```

[Source `@std/java_long.nex:73`](../lib/java_long.nex#L73)

### `std::java_long::bit_not`

```nex
pub fn bit_not(value: Int64) -> Int64
```

[Source `@std/java_long.nex:82`](../lib/java_long.nex#L82)

### `std::java_long::bit_or`

```nex
pub fn bit_or(left: Int64, right: Int64) -> Int64
```

[Source `@std/java_long.nex:76`](../lib/java_long.nex#L76)

### `std::java_long::bit_xor`

```nex
pub fn bit_xor(left: Int64, right: Int64) -> Int64
```

[Source `@std/java_long.nex:79`](../lib/java_long.nex#L79)

### `std::java_long::compare`

```nex
pub fn compare(left: Int64, right: Int64) -> i64
```

[Source `@std/java_long.nex:109`](../lib/java_long.nex#L109)

### `std::java_long::divide`

```nex
pub fn divide(left: Int64, right: Int64) -> Int64 !{throw}
```

[Source `@std/java_long.nex:63`](../lib/java_long.nex#L63)

### `std::java_long::from_i64`

```nex
pub fn from_i64(value: i64) -> Int64
```

[Source `@std/java_long.nex:8`](../lib/java_long.nex#L8)

### `std::java_long::from_int`

```nex
pub fn from_int(value: ints::Int32) -> Int64
```

[Source `@std/java_long.nex:10`](../lib/java_long.nex#L10)

### `std::java_long::multiply`

```nex
pub fn multiply(left: Int64, right: Int64) -> Int64
```

[Source `@std/java_long.nex:51`](../lib/java_long.nex#L51)

### `std::java_long::narrow_byte`

```nex
pub fn narrow_byte(value: Int64) -> ints::Int32
```

[Source `@std/java_long.nex:12`](../lib/java_long.nex#L12)

### `std::java_long::narrow_char`

```nex
pub fn narrow_char(value: Int64) -> ints::Int32
```

[Source `@std/java_long.nex:14`](../lib/java_long.nex#L14)

### `std::java_long::narrow_int`

```nex
pub fn narrow_int(value: Int64) -> ints::Int32
```

[Source `@std/java_long.nex:11`](../lib/java_long.nex#L11)

### `std::java_long::narrow_short`

```nex
pub fn narrow_short(value: Int64) -> ints::Int32
```

[Source `@std/java_long.nex:13`](../lib/java_long.nex#L13)

### `std::java_long::negate`

```nex
pub fn negate(value: Int64) -> Int64
```

[Source `@std/java_long.nex:26`](../lib/java_long.nex#L26)

### `std::java_long::remainder`

```nex
pub fn remainder(left: Int64, right: Int64) -> Int64 !{throw}
```

[Source `@std/java_long.nex:68`](../lib/java_long.nex#L68)

### `std::java_long::shift_left`

```nex
pub fn shift_left(value: Int64, amount: i64) -> Int64
```

[Source `@std/java_long.nex:88`](../lib/java_long.nex#L88)

### `std::java_long::shift_right`

```nex
pub fn shift_right(value: Int64, amount: i64) -> Int64
```

[Source `@std/java_long.nex:95`](../lib/java_long.nex#L95)

### `std::java_long::subtract`

```nex
pub fn subtract(left: Int64, right: Int64) -> Int64
```

[Source `@std/java_long.nex:30`](../lib/java_long.nex#L30)

### `std::java_long::to_i64`

```nex
pub fn to_i64(value: Int64) -> i64
```

[Source `@std/java_long.nex:9`](../lib/java_long.nex#L9)

### `std::java_long::unsigned_shift_right`

```nex
pub fn unsigned_shift_right(value: Int64, amount: i64) -> Int64
```

[Source `@std/java_long.nex:102`](../lib/java_long.nex#L102)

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

[Source `@std/lifo.nex:5`](../lib/lifo.nex#L5)

#### `std::lifo::Node::next`

```nex
next: list<std::lifo::Node<$std::lifo::Node::T>>
```

[Source `@std/lifo.nex:5`](../lib/lifo.nex#L5)

#### `std::lifo::Node::count`

```nex
count: i64
```

[Source `@std/lifo.nex:5`](../lib/lifo.nex#L5)

### `std::lifo::Popped`

```nex
pub struct Popped<T>
```

[Source `@std/lifo.nex:7`](../lib/lifo.nex#L7)

#### `std::lifo::Popped::stack`

```nex
stack: std::lifo::Stack<$std::lifo::Popped::T>
```

[Source `@std/lifo.nex:7`](../lib/lifo.nex#L7)

#### `std::lifo::Popped::value`

```nex
value: $std::lifo::Popped::T
```

[Source `@std/lifo.nex:7`](../lib/lifo.nex#L7)

### `std::lifo::Stack`

```nex
pub struct Stack<T>
```

[Source `@std/lifo.nex:6`](../lib/lifo.nex#L6)

#### `std::lifo::Stack::root`

```nex
root: list<std::lifo::Node<$std::lifo::Stack::T>>
```

[Source `@std/lifo.nex:6`](../lib/lifo.nex#L6)

### `std::lifo::empty`

```nex
pub fn empty<T>() -> Stack<T>
```

[Source `@std/lifo.nex:8`](../lib/lifo.nex#L8)

### `std::lifo::is_empty`

```nex
pub fn is_empty<T>(stack: Stack<T>) -> bool
```

[Source `@std/lifo.nex:10`](../lib/lifo.nex#L10)

### `std::lifo::items`

```nex
pub fn items<T>(stack: Stack<T>) -> list<T>
```

[Source `@std/lifo.nex:21`](../lib/lifo.nex#L21)

### `std::lifo::peek`

```nex
pub fn peek<T>(stack: Stack<T>) -> result<T>
```

[Source `@std/lifo.nex:12`](../lib/lifo.nex#L12)

### `std::lifo::pop`

```nex
pub fn pop<T>(stack: Stack<T>) -> result<Popped<T>>
```

[Source `@std/lifo.nex:16`](../lib/lifo.nex#L16)

### `std::lifo::push_value`

```nex
pub fn push_value<T>(stack: Stack<T>, value: T) -> Stack<T>
```

[Source `@std/lifo.nex:11`](../lib/lifo.nex#L11)

### `std::lifo::size`

```nex
pub fn size<T>(stack: Stack<T>) -> i64
```

[Source `@std/lifo.nex:9`](../lib/lifo.nex#L9)

### `std::lifo::validate`

```nex
pub fn validate<T>(stack: Stack<T>) -> bool
```

[Source `@std/lifo.nex:26`](../lib/lifo.nex#L26)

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

[Source `@std/log.nex:11`](../lib/log.nex#L11)

#### `std::log::Event::timestamp`

```nex
timestamp: str
```

[Source `@std/log.nex:11`](../lib/log.nex#L11)

#### `std::log::Event::level`

```nex
level: str
```

[Source `@std/log.nex:11`](../lib/log.nex#L11)

#### `std::log::Event::message`

```nex
message: str
```

[Source `@std/log.nex:11`](../lib/log.nex#L11)

#### `std::log::Event::fields`

```nex
fields: list<std::log::Field>
```

[Source `@std/log.nex:11`](../lib/log.nex#L11)

### `std::log::Field`

```nex
pub struct Field
```

A named text field attached to an event.

[Source `@std/log.nex:9`](../lib/log.nex#L9)

#### `std::log::Field::name`

```nex
name: str
```

[Source `@std/log.nex:9`](../lib/log.nex#L9)

#### `std::log::Field::value`

```nex
value: str
```

[Source `@std/log.nex:9`](../lib/log.nex#L9)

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

[Source `@std/log.nex:7`](../lib/log.nex#L7)

#### `std::log::Level::Info`

```nex
Info()
```

[Source `@std/log.nex:7`](../lib/log.nex#L7)

#### `std::log::Level::Warning`

```nex
Warning()
```

[Source `@std/log.nex:7`](../lib/log.nex#L7)

#### `std::log::Level::Error`

```nex
Error()
```

[Source `@std/log.nex:7`](../lib/log.nex#L7)

### `std::log::event`

```nex
pub fn event(at: time::Instant, level: Level, message: str, fields: list<Field>) -> result<Event>
```

Build a structured event from an explicit timestamp.

[Source `@std/log.nex:14`](../lib/log.nex#L14)

### `std::log::json`

```nex
pub fn json(value: Event) -> str
```

Encode an event as JSON using the typed wire format.

[Source `@std/log.nex:25`](../lib/log.nex#L25)

### `std::log::write`

```nex
pub fn write(level: Level, message: str, fields: list<Field>) -> result<bool> !{io}
```

Sample the current UTC time and print one JSON event to standard output.

[Source `@std/log.nex:28`](../lib/log.nex#L28)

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

[Source `@std/map.nex:34`](../lib/map.nex#L34)

### `std::map::has`

```nex
pub fn has<K, V>(map: Map<K, V>, key: K) -> bool
```

[Source `@std/map.nex:46`](../lib/map.nex#L46)

### `std::map::keys`

```nex
pub fn keys<K, V>(map: Map<K, V>) -> list<K>
```

[Source `@std/map.nex:50`](../lib/map.nex#L50)

### `std::map::put`

```nex
pub fn put<K, V>(map: Map<K, V>, key: K, value: V) -> Map<K, V>
```

[Source `@std/map.nex:17`](../lib/map.nex#L17)

### `std::map::remove`

```nex
pub fn remove<K, V>(map: Map<K, V>, key: K) -> Map<K, V>
```

[Source `@std/map.nex:28`](../lib/map.nex#L28)

### `std::map::size`

```nex
pub fn size<K, V>(map: Map<K, V>) -> i64
```

[Source `@std/map.nex:58`](../lib/map.nex#L58)

### `std::map::values`

```nex
pub fn values<K, V>(map: Map<K, V>) -> list<V>
```

[Source `@std/map.nex:54`](../lib/map.nex#L54)

## `std::math`

Import from `std/math.nex`.

### `std::math::abs`

```nex
pub fn abs(value: i64) -> i64
```

[Source `@std/math.nex:18`](../lib/math.nex#L18)

### `std::math::ceil_div`

```nex
pub fn ceil_div(value:i64, divisor:i64)->i64
```

[Source `@std/math.nex:33`](../lib/math.nex#L33)

### `std::math::clamp`

```nex
pub fn clamp(value: i64, lower: i64, upper: i64) -> i64
```

[Source `@std/math.nex:13`](../lib/math.nex#L13)

### `std::math::floor_div`

```nex
pub fn floor_div(value:i64, divisor:i64)->i64
```

[Source `@std/math.nex:28`](../lib/math.nex#L28)

### `std::math::gcd`

```nex
pub fn gcd(a:i64, b:i64)->result<i64>
```

[Source `@std/math.nex:50`](../lib/math.nex#L50)

### `std::math::lcm`

```nex
pub fn lcm(a:i64, b:i64)->result<i64>
```

[Source `@std/math.nex:67`](../lib/math.nex#L67)

### `std::math::max`

```nex
pub fn max(a: i64, b: i64) -> i64
```

[Source `@std/math.nex:8`](../lib/math.nex#L8)

### `std::math::min`

```nex
pub fn min(a: i64, b: i64) -> i64
```

[Source `@std/math.nex:3`](../lib/math.nex#L3)

### `std::math::pow_i64`

```nex
pub fn pow_i64(base:i64, exponent:i64)->i64
```

[Source `@std/math.nex:38`](../lib/math.nex#L38)

### `std::math::sign`

```nex
pub fn sign(value:i64)->i64
```

[Source `@std/math.nex:23`](../lib/math.nex#L23)

## `std::model`

Import from `std/model.nex`.

### `std::model::Context`

```nex
pub struct Context
```

[Source `@std/model.nex:13`](../lib/model.nex#L13)

#### `std::model::Context::devices`

```nex
devices: list<std::model::Device>
```

[Source `@std/model.nex:13`](../lib/model.nex#L13)

#### `std::model::Context::invoke`

```nex
invoke: server fn(std::model::Request,std::model::Device)->result<std::model::Response>!{ffi}
```

[Source `@std/model.nex:13`](../lib/model.nex#L13)

### `std::model::DType`

```nex
pub enum DType
```

[Source `@std/model.nex:5`](../lib/model.nex#L5)

#### `std::model::DType::F32`

```nex
F32()
```

[Source `@std/model.nex:5`](../lib/model.nex#L5)

#### `std::model::DType::U8`

```nex
U8()
```

[Source `@std/model.nex:5`](../lib/model.nex#L5)

#### `std::model::DType::I8`

```nex
I8()
```

[Source `@std/model.nex:5`](../lib/model.nex#L5)

#### `std::model::DType::I32`

```nex
I32()
```

[Source `@std/model.nex:5`](../lib/model.nex#L5)

### `std::model::Device`

```nex
pub struct Device
```

[Source `@std/model.nex:10`](../lib/model.nex#L10)

#### `std::model::Device::kind`

```nex
kind: std::compute::Kind
```

[Source `@std/model.nex:10`](../lib/model.nex#L10)

#### `std::model::Device::id`

```nex
id: str
```

[Source `@std/model.nex:10`](../lib/model.nex#L10)

#### `std::model::Device::provider`

```nex
provider: str
```

[Source `@std/model.nex:10`](../lib/model.nex#L10)

#### `std::model::Device::version`

```nex
version: str
```

[Source `@std/model.nex:10`](../lib/model.nex#L10)

#### `std::model::Device::provenance`

```nex
provenance: str
```

[Source `@std/model.nex:10`](../lib/model.nex#L10)

#### `std::model::Device::models`

```nex
models: list<std::model::Model>
```

[Source `@std/model.nex:10`](../lib/model.nex#L10)

### `std::model::Model`

```nex
pub struct Model
```

[Source `@std/model.nex:9`](../lib/model.nex#L9)

#### `std::model::Model::id`

```nex
id: str
```

[Source `@std/model.nex:9`](../lib/model.nex#L9)

#### `std::model::Model::sha256`

```nex
sha256: str
```

[Source `@std/model.nex:9`](../lib/model.nex#L9)

#### `std::model::Model::precision`

```nex
precision: std::model::Precision
```

[Source `@std/model.nex:9`](../lib/model.nex#L9)

#### `std::model::Model::inputs`

```nex
inputs: list<std::model::Port>
```

[Source `@std/model.nex:9`](../lib/model.nex#L9)

#### `std::model::Model::outputs`

```nex
outputs: list<std::model::Port>
```

[Source `@std/model.nex:9`](../lib/model.nex#L9)

### `std::model::Port`

```nex
pub struct Port
```

[Source `@std/model.nex:6`](../lib/model.nex#L6)

#### `std::model::Port::name`

```nex
name: str
```

[Source `@std/model.nex:6`](../lib/model.nex#L6)

#### `std::model::Port::dtype`

```nex
dtype: std::model::DType
```

[Source `@std/model.nex:6`](../lib/model.nex#L6)

#### `std::model::Port::shape`

```nex
shape: list<i64>
```

[Source `@std/model.nex:6`](../lib/model.nex#L6)

### `std::model::Precision`

```nex
pub enum Precision
```

[Source `@std/model.nex:8`](../lib/model.nex#L8)

#### `std::model::Precision::MatchCPU`

```nex
MatchCPU()
```

[Source `@std/model.nex:8`](../lib/model.nex#L8)

#### `std::model::Precision::Vendor`

```nex
Vendor()
```

[Source `@std/model.nex:8`](../lib/model.nex#L8)

### `std::model::Request`

```nex
pub struct Request
```

[Source `@std/model.nex:11`](../lib/model.nex#L11)

#### `std::model::Request::version`

```nex
version: i64
```

[Source `@std/model.nex:11`](../lib/model.nex#L11)

#### `std::model::Request::id`

```nex
id: str
```

[Source `@std/model.nex:11`](../lib/model.nex#L11)

#### `std::model::Request::model`

```nex
model: std::model::Model
```

[Source `@std/model.nex:11`](../lib/model.nex#L11)

#### `std::model::Request::inputs`

```nex
inputs: list<std::model::Tensor>
```

[Source `@std/model.nex:11`](../lib/model.nex#L11)

#### `std::model::Request::device`

```nex
device: std::compute::Selection
```

[Source `@std/model.nex:11`](../lib/model.nex#L11)

#### `std::model::Request::fallback`

```nex
fallback: std::compute::Fallback
```

[Source `@std/model.nex:11`](../lib/model.nex#L11)

### `std::model::Response`

```nex
pub struct Response
```

[Source `@std/model.nex:12`](../lib/model.nex#L12)

#### `std::model::Response::version`

```nex
version: i64
```

[Source `@std/model.nex:12`](../lib/model.nex#L12)

#### `std::model::Response::id`

```nex
id: str
```

[Source `@std/model.nex:12`](../lib/model.nex#L12)

#### `std::model::Response::model_sha256`

```nex
model_sha256: str
```

[Source `@std/model.nex:12`](../lib/model.nex#L12)

#### `std::model::Response::precision`

```nex
precision: std::model::Precision
```

[Source `@std/model.nex:12`](../lib/model.nex#L12)

#### `std::model::Response::outputs`

```nex
outputs: list<std::model::Tensor>
```

[Source `@std/model.nex:12`](../lib/model.nex#L12)

#### `std::model::Response::device`

```nex
device: std::model::Device
```

[Source `@std/model.nex:12`](../lib/model.nex#L12)

#### `std::model::Response::fallback_used`

```nex
fallback_used: bool
```

[Source `@std/model.nex:12`](../lib/model.nex#L12)

#### `std::model::Response::fallback_reason`

```nex
fallback_reason: str
```

[Source `@std/model.nex:12`](../lib/model.nex#L12)

### `std::model::Tensor`

```nex
pub struct Tensor
```

[Source `@std/model.nex:7`](../lib/model.nex#L7)

#### `std::model::Tensor::name`

```nex
name: str
```

[Source `@std/model.nex:7`](../lib/model.nex#L7)

#### `std::model::Tensor::dtype`

```nex
dtype: std::model::DType
```

[Source `@std/model.nex:7`](../lib/model.nex#L7)

#### `std::model::Tensor::shape`

```nex
shape: list<i64>
```

[Source `@std/model.nex:7`](../lib/model.nex#L7)

#### `std::model::Tensor::data`

```nex
data: bytes
```

[Source `@std/model.nex:7`](../lib/model.nex#L7)

### `std::model::context`

```nex
pub server fn context(devices:list<Device>,invoke:server fn(Request,Device)->result<Response> !{ffi})->result<Context>
```

[Source `@std/model.nex:67`](../lib/model.nex#L67)

### `std::model::elements`

```nex
pub fn elements(shape:list<i64>)->result<i64>
```

[Source `@std/model.nex:25`](../lib/model.nex#L25)

### `std::model::execute`

```nex
pub server fn execute(ctx:Context,request:Request)->result<Response> !{ffi}
```

[Source `@std/model.nex:89`](../lib/model.nex#L89)

### `std::model::from_exact_i32`

```nex
pub fn from_exact_i32(name:str,shape:list<i64>,values:list<i64>)->result<Tensor>
```

[Source `@std/model.nex:99`](../lib/model.nex#L99)

### `std::model::is_sha256`

```nex
pub fn is_sha256(value:str)->bool
```

[Source `@std/model.nex:20`](../lib/model.nex#L20)

### `std::model::on`

```nex
pub fn on(value:Request,device:c::Selection,fallback:c::Fallback)->Request
```

[Source `@std/model.nex:57`](../lib/model.nex#L57)

### `std::model::request`

```nex
pub fn request(id:str,model:Model,inputs:list<Tensor>,device:c::Selection,fallback:c::Fallback)->Request
```

[Source `@std/model.nex:56`](../lib/model.nex#L56)

### `std::model::size`

```nex
pub fn size(port:Port)->result<i64>
```

[Source `@std/model.nex:29`](../lib/model.nex#L29)

### `std::model::tensor`

```nex
pub fn tensor(name:str,dtype:DType,shape:list<i64>,data:bytes)->result<Tensor>
```

[Source `@std/model.nex:41`](../lib/model.nex#L41)

### `std::model::to_exact_i32`

```nex
pub fn to_exact_i32(value:Tensor)->result<list<i64>>
```

[Source `@std/model.nex:109`](../lib/model.nex#L109)

### `std::model::validate_device`

```nex
pub fn validate_device(value:Device)->result<Device>
```

[Source `@std/model.nex:63`](../lib/model.nex#L63)

### `std::model::validate_model`

```nex
pub fn validate_model(value:Model)->result<Model>
```

[Source `@std/model.nex:46`](../lib/model.nex#L46)

### `std::model::validate_request`

```nex
pub fn validate_request(value:Request)->result<Request>
```

[Source `@std/model.nex:58`](../lib/model.nex#L58)

### `std::model::validate_response`

```nex
pub fn validate_response(request:Request,device:Device,value:Response)->result<Response>
```

[Source `@std/model.nex:77`](../lib/model.nex#L77)

### `std::model::validate_tensor`

```nex
pub fn validate_tensor(value:Tensor)->result<Tensor>
```

[Source `@std/model.nex:33`](../lib/model.nex#L33)

### `std::model::width`

```nex
pub fn width(dtype:DType)->i64
```

[Source `@std/model.nex:24`](../lib/model.nex#L24)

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

[Source `@std/net.nex:15`](../lib/net.nex#L15)

#### `std::net::Response::status`

```nex
status: i64
```

[Source `@std/net.nex:15`](../lib/net.nex#L15)

#### `std::net::Response::body`

```nex
body: result<str>
```

[Source `@std/net.nex:15`](../lib/net.nex#L15)

### `std::net::TypedPayload`

```nex
pub struct TypedPayload
```

[Source `@std/net.nex:16`](../lib/net.nex#L16)

#### `std::net::TypedPayload::body`

```nex
body: str
```

[Source `@std/net.nex:16`](../lib/net.nex#L16)

#### `std::net::TypedPayload::schema`

```nex
schema: str
```

[Source `@std/net.nex:16`](../lib/net.nex#L16)

### `std::net::cancel`

```nex
pub fn cancel(id: str) -> Command
```

[Source `@std/net.nex:24`](../lib/net.nex#L24)

### `std::net::cancel_all`

```nex
pub fn cancel_all() -> Command
```

[Source `@std/net.nex:25`](../lib/net.nex#L25)

### `std::net::request`

```nex
pub fn request(id: str, method: str, path: str, body: str, token: str, action: str, timeout_ms: i64) -> Command
```

[Source `@std/net.nex:18`](../lib/net.nex#L18)

### `std::net::response`

```nex
pub fn response(event: web::Event) -> result<Response>
```

[Source `@std/net.nex:26`](../lib/net.nex#L26)

### `std::net::typed_request`

```nex
pub fn typed_request(id: str, method: str, path: str, body: str, token: str, action: str, timeout_ms: i64, schema: str) -> Command
```

[Source `@std/net.nex:21`](../lib/net.nex#L21)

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

[Source `@std/option.nex:5`](../lib/option.nex#L5)

#### `std::option::Option::Some`

```nex
Some(value: $std::option::Option::T)
```

[Source `@std/option.nex:5`](../lib/option.nex#L5)

### `std::option::and_then`

```nex
pub fn and_then<T,U>(value: Option<T>, transform: fn(T) -> Option<U> !{? E}) -> Option<U> !{? E}
```

Apply a function that may itself produce an absent value.

[Source `@std/option.nex:23`](../lib/option.nex#L23)

### `std::option::is_some`

```nex
pub fn is_some<T>(value: Option<T>) -> bool
```

Whether the option supplies a value.

[Source `@std/option.nex:8`](../lib/option.nex#L8)

### `std::option::map`

```nex
pub fn map<T,U>(value: Option<T>, transform: fn(T) -> U !{? E}) -> Option<U> !{? E}
```

Apply a function to a present value.

[Source `@std/option.nex:18`](../lib/option.nex#L18)

### `std::option::to_result`

```nex
pub fn to_result<T>(value: Option<T>, code: str, message: str) -> result<T>
```

Convert an absent value into a recoverable error.

[Source `@std/option.nex:28`](../lib/option.nex#L28)

### `std::option::value_or`

```nex
pub fn value_or<T>(value: Option<T>, fallback: T) -> T
```

Return the present value or the caller-supplied fallback.

[Source `@std/option.nex:13`](../lib/option.nex#L13)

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

[Source `@std/ordered_map.nex:17`](../lib/ordered_map.nex#L17)

#### `std::ordered_map::Entry::value`

```nex
value: $std::ordered_map::Entry::V
```

[Source `@std/ordered_map.nex:17`](../lib/ordered_map.nex#L17)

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

[Source `@std/ordered_map.nex:90`](../lib/ordered_map.nex#L90)

### `std::ordered_map::entries`

```nex
pub fn entries<K, V>(map: Map<K, V>) -> list<Entry<K, V>>
```

[Source `@std/ordered_map.nex:126`](../lib/ordered_map.nex#L126)

### `std::ordered_map::get`

```nex
pub fn get<K, V>(map: Map<K, V>, key: K) -> result<V>
```

[Source `@std/ordered_map.nex:97`](../lib/ordered_map.nex#L97)

### `std::ordered_map::has`

```nex
pub fn has<K, V>(map: Map<K, V>, key: K) -> bool
```

[Source `@std/ordered_map.nex:107`](../lib/ordered_map.nex#L107)

### `std::ordered_map::height`

```nex
pub fn height<K, V>(map: Map<K, V>) -> i64
```

[Source `@std/ordered_map.nex:110`](../lib/ordered_map.nex#L110)

### `std::ordered_map::is_empty`

```nex
pub fn is_empty<K, V>(map: Map<K, V>) -> bool
```

[Source `@std/ordered_map.nex:109`](../lib/ordered_map.nex#L109)

### `std::ordered_map::keys`

```nex
pub fn keys<K, V>(map: Map<K, V>) -> list<K>
```

[Source `@std/ordered_map.nex:132`](../lib/ordered_map.nex#L132)

### `std::ordered_map::put`

```nex
pub fn put<K, V>(map: Map<K, V>, key: K, value: V) -> Map<K, V>
```

[Source `@std/ordered_map.nex:91`](../lib/ordered_map.nex#L91)

### `std::ordered_map::remove`

```nex
pub fn remove<K, V>(map: Map<K, V>, key: K) -> Map<K, V>
```

[Source `@std/ordered_map.nex:94`](../lib/ordered_map.nex#L94)

### `std::ordered_map::size`

```nex
pub fn size<K, V>(map: Map<K, V>) -> i64
```

[Source `@std/ordered_map.nex:108`](../lib/ordered_map.nex#L108)

### `std::ordered_map::validate`

```nex
pub fn validate<K, V>(map: Map<K, V>) -> bool
```

[Source `@std/ordered_map.nex:168`](../lib/ordered_map.nex#L168)

### `std::ordered_map::values`

```nex
pub fn values<K, V>(map: Map<K, V>) -> list<V>
```

[Source `@std/ordered_map.nex:138`](../lib/ordered_map.nex#L138)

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

[Source `@std/ordered_set.nex:4`](../lib/ordered_set.nex#L4)

### `std::ordered_set::add`

```nex
pub fn add<T>(set: Set<T>, value: T) -> Set<T>
```

[Source `@std/ordered_set.nex:6`](../lib/ordered_set.nex#L6)

### `std::ordered_set::difference`

```nex
pub fn difference<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/ordered_set.nex:32`](../lib/ordered_set.nex#L32)

### `std::ordered_set::empty`

```nex
pub fn empty<T>(compare: fn(T, T) -> i64) -> Set<T>
```

[Source `@std/ordered_set.nex:5`](../lib/ordered_set.nex#L5)

### `std::ordered_set::has`

```nex
pub fn has<T>(set: Set<T>, value: T) -> bool
```

[Source `@std/ordered_set.nex:8`](../lib/ordered_set.nex#L8)

### `std::ordered_set::height`

```nex
pub fn height<T>(set: Set<T>) -> i64
```

[Source `@std/ordered_set.nex:12`](../lib/ordered_set.nex#L12)

### `std::ordered_set::intersection`

```nex
pub fn intersection<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/ordered_set.nex:21`](../lib/ordered_set.nex#L21)

### `std::ordered_set::is_empty`

```nex
pub fn is_empty<T>(set: Set<T>) -> bool
```

[Source `@std/ordered_set.nex:11`](../lib/ordered_set.nex#L11)

### `std::ordered_set::items`

```nex
pub fn items<T>(set: Set<T>) -> list<T>
```

[Source `@std/ordered_set.nex:9`](../lib/ordered_set.nex#L9)

### `std::ordered_set::remove`

```nex
pub fn remove<T>(set: Set<T>, value: T) -> Set<T>
```

[Source `@std/ordered_set.nex:7`](../lib/ordered_set.nex#L7)

### `std::ordered_set::size`

```nex
pub fn size<T>(set: Set<T>) -> i64
```

[Source `@std/ordered_set.nex:10`](../lib/ordered_set.nex#L10)

### `std::ordered_set::union`

```nex
pub fn union<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/ordered_set.nex:14`](../lib/ordered_set.nex#L14)

### `std::ordered_set::validate`

```nex
pub fn validate<T>(set: Set<T>) -> bool
```

[Source `@std/ordered_set.nex:13`](../lib/ordered_set.nex#L13)

## `std::path`

Lexical paths with slash-separated components.

Import from `std/path.nex`.

### `std::path::basename`

```nex
pub fn basename(value: str) -> result<str>
```

Return the last component after lexical normalization.

[Source `@std/path.nex:46`](../lib/path.nex#L46)

### `std::path::dirname`

```nex
pub fn dirname(value: str) -> result<str>
```

Return the normalized parent path.

[Source `@std/path.nex:54`](../lib/path.nex#L54)

### `std::path::extension`

```nex
pub fn extension(value: str) -> result<str>
```

Return the final extension with its dot. A leading dot alone does not create an extension.

[Source `@std/path.nex:64`](../lib/path.nex#L64)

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

[Source `@std/path.nex:40`](../lib/path.nex#L40)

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

[Source `@std/process.nex:25`](../lib/process.nex#L25)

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

[Source `@std/process.nex:7`](../lib/process.nex#L7)

#### `std::process::Output::stdout`

```nex
stdout: bytes
```

[Source `@std/process.nex:7`](../lib/process.nex#L7)

#### `std::process::Output::stderr`

```nex
stderr: bytes
```

[Source `@std/process.nex:7`](../lib/process.nex#L7)

### `std::process::OutputChunk`

```nex
pub struct OutputChunk
```

A chunk from stdout or stderr. Done marks EOF on both streams.

[Source `@std/process.nex:28`](../lib/process.nex#L28)

#### `std::process::OutputChunk::data`

```nex
data: bytes
```

[Source `@std/process.nex:28`](../lib/process.nex#L28)

#### `std::process::OutputChunk::stderr_stream`

```nex
stderr_stream: bool
```

[Source `@std/process.nex:28`](../lib/process.nex#L28)

#### `std::process::OutputChunk::done`

```nex
done: bool
```

[Source `@std/process.nex:28`](../lib/process.nex#L28)

### `std::process::Supervisor`

```nex
pub struct Supervisor
```

Callbacks for an operator-prepared streaming process provider.

[Source `@std/process.nex:31`](../lib/process.nex#L31)

#### `std::process::Supervisor::launch`

```nex
launch: server fn(str,list<str>)->result<std::process::Child>!{ffi,task}
```

[Source `@std/process.nex:32`](../lib/process.nex#L32)

#### `std::process::Supervisor::read`

```nex
read: server fn(std::process::Child,bool,i64,i64)->result<bytes>!{ffi,task}
```

[Source `@std/process.nex:33`](../lib/process.nex#L33)

#### `std::process::Supervisor::read_output`

```nex
read_output: server fn(std::process::Child,i64,i64)->result<std::process::OutputChunk>!{ffi,task}
```

[Source `@std/process.nex:34`](../lib/process.nex#L34)

#### `std::process::Supervisor::write`

```nex
write: server fn(std::process::Child,bytes,i64)->result<i64>!{ffi,task}
```

[Source `@std/process.nex:35`](../lib/process.nex#L35)

#### `std::process::Supervisor::close_input`

```nex
close_input: server fn(std::process::Child,i64)->result<bool>!{ffi,task}
```

[Source `@std/process.nex:36`](../lib/process.nex#L36)

#### `std::process::Supervisor::wait`

```nex
wait: server fn(std::process::Child,bool,i64)->result<i64>!{ffi,task}
```

[Source `@std/process.nex:37`](../lib/process.nex#L37)

### `std::process::close`

```nex
pub server fn close(child: Child) -> bool !{task,ffi}
```

Release the child resource. Its destructor terminates a still-running child.

[Source `@std/process.nex:76`](../lib/process.nex#L76)

### `std::process::close_input`

```nex
pub server fn close_input(supervisor: Supervisor, child: Child, timeout_ms: i64) -> result<bool> !{task,ffi}
```

Close stdin so the child observes EOF.

[Source `@std/process.nex:61`](../lib/process.nex#L61)

### `std::process::read`

```nex
pub server fn read(supervisor: Supervisor, child: Child, stderr_stream: bool, maximum: i64, timeout_ms: i64) -> result<bytes> !{task,ffi}
```

Read at most maximum bytes from stdout or stderr. Empty bytes indicate EOF.

[Source `@std/process.nex:46`](../lib/process.nex#L46)

### `std::process::read_output`

```nex
pub server fn read_output(supervisor: Supervisor, child: Child, maximum: i64, timeout_ms: i64) -> result<OutputChunk> !{task,ffi}
```

Read whichever output stream is ready using a single I/O worker.

[Source `@std/process.nex:51`](../lib/process.nex#L51)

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

[Source `@std/process.nex:18`](../lib/process.nex#L18)

### `std::process::start`

```nex
pub server fn start(supervisor: Supervisor, tool: str, arguments: list<str>) -> result<Child> !{task,ffi}
```

Start an explicitly granted executable with literal arguments.

[Source `@std/process.nex:41`](../lib/process.nex#L41)

### `std::process::stop`

```nex
pub server fn stop(supervisor: Supervisor, child: Child, timeout_ms: i64) -> result<i64> !{task,ffi}
```

Terminate the child process group, reap the child and return its exit status.

[Source `@std/process.nex:71`](../lib/process.nex#L71)

### `std::process::wait`

```nex
pub server fn wait(supervisor: Supervisor, child: Child, timeout_ms: i64) -> result<i64> !{task,ffi}
```

Wait for the child's exit status after draining its output.

[Source `@std/process.nex:66`](../lib/process.nex#L66)

### `std::process::write`

```nex
pub server fn write(supervisor: Supervisor, child: Child, data: bytes, timeout_ms: i64) -> result<i64> !{task,ffi}
```

Write to stdin and return the number of bytes accepted. A write may be partial.

[Source `@std/process.nex:56`](../lib/process.nex#L56)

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

[Source `@std/regex.nex:5`](../lib/regex.nex#L5)

#### `std::regex::Span::end`

```nex
end: i64
```

[Source `@std/regex.nex:5`](../lib/regex.nex#L5)

### `std::regex::fullmatch`

```nex
pub server fn fullmatch(pattern: str, value: str) -> result<bool>
```

Test whether the pattern matches the entire string.

[Source `@std/regex.nex:15`](../lib/regex.nex#L15)

### `std::regex::search`

```nex
pub server fn search(pattern: str, value: str) -> result<list<Span>>
```

Find the first match and return its span followed by the numbered capture spans. An empty list means no match.

[Source `@std/regex.nex:9`](../lib/regex.nex#L9)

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

[Source `@std/sequence.nex:5`](../lib/sequence.nex#L5)

#### `std::sequence::Node::left`

```nex
left: list<std::sequence::Node<$std::sequence::Node::T>>
```

[Source `@std/sequence.nex:5`](../lib/sequence.nex#L5)

#### `std::sequence::Node::right`

```nex
right: list<std::sequence::Node<$std::sequence::Node::T>>
```

[Source `@std/sequence.nex:5`](../lib/sequence.nex#L5)

#### `std::sequence::Node::height`

```nex
height: i64
```

[Source `@std/sequence.nex:5`](../lib/sequence.nex#L5)

#### `std::sequence::Node::count`

```nex
count: i64
```

[Source `@std/sequence.nex:5`](../lib/sequence.nex#L5)

### `std::sequence::Popped`

```nex
pub struct Popped<T>
```

[Source `@std/sequence.nex:7`](../lib/sequence.nex#L7)

#### `std::sequence::Popped::sequence`

```nex
sequence: std::sequence::Sequence<$std::sequence::Popped::T>
```

[Source `@std/sequence.nex:7`](../lib/sequence.nex#L7)

#### `std::sequence::Popped::value`

```nex
value: $std::sequence::Popped::T
```

[Source `@std/sequence.nex:7`](../lib/sequence.nex#L7)

### `std::sequence::Sequence`

```nex
pub struct Sequence<T>
```

[Source `@std/sequence.nex:6`](../lib/sequence.nex#L6)

#### `std::sequence::Sequence::root`

```nex
root: list<std::sequence::Node<$std::sequence::Sequence::T>>
```

[Source `@std/sequence.nex:6`](../lib/sequence.nex#L6)

### `std::sequence::empty`

```nex
pub fn empty<T>() -> Sequence<T>
```

[Source `@std/sequence.nex:77`](../lib/sequence.nex#L77)

### `std::sequence::get`

```nex
pub fn get<T>(sequence: Sequence<T>, index: i64) -> result<T>
```

[Source `@std/sequence.nex:105`](../lib/sequence.nex#L105)

### `std::sequence::height`

```nex
pub fn height<T>(sequence: Sequence<T>) -> i64
```

[Source `@std/sequence.nex:80`](../lib/sequence.nex#L80)

### `std::sequence::is_empty`

```nex
pub fn is_empty<T>(sequence: Sequence<T>) -> bool
```

[Source `@std/sequence.nex:79`](../lib/sequence.nex#L79)

### `std::sequence::items`

```nex
pub fn items<T>(sequence: Sequence<T>) -> list<T>
```

[Source `@std/sequence.nex:128`](../lib/sequence.nex#L128)

### `std::sequence::peek_back`

```nex
pub fn peek_back<T>(sequence: Sequence<T>) -> result<T>
```

[Source `@std/sequence.nex:89`](../lib/sequence.nex#L89)

### `std::sequence::peek_front`

```nex
pub fn peek_front<T>(sequence: Sequence<T>) -> result<T>
```

[Source `@std/sequence.nex:83`](../lib/sequence.nex#L83)

### `std::sequence::pop_back`

```nex
pub fn pop_back<T>(sequence: Sequence<T>) -> result<Popped<T>>
```

[Source `@std/sequence.nex:100`](../lib/sequence.nex#L100)

### `std::sequence::pop_front`

```nex
pub fn pop_front<T>(sequence: Sequence<T>) -> result<Popped<T>>
```

[Source `@std/sequence.nex:95`](../lib/sequence.nex#L95)

### `std::sequence::push_back`

```nex
pub fn push_back<T>(sequence: Sequence<T>, value: T) -> Sequence<T>
```

[Source `@std/sequence.nex:82`](../lib/sequence.nex#L82)

### `std::sequence::push_front`

```nex
pub fn push_front<T>(sequence: Sequence<T>, value: T) -> Sequence<T>
```

[Source `@std/sequence.nex:81`](../lib/sequence.nex#L81)

### `std::sequence::replace`

```nex
pub fn replace<T>(sequence: Sequence<T>, index: i64, value: T) -> result<Sequence<T>>
```

[Source `@std/sequence.nex:117`](../lib/sequence.nex#L117)

### `std::sequence::size`

```nex
pub fn size<T>(sequence: Sequence<T>) -> i64
```

[Source `@std/sequence.nex:78`](../lib/sequence.nex#L78)

### `std::sequence::validate`

```nex
pub fn validate<T>(sequence: Sequence<T>) -> bool
```

[Source `@std/sequence.nex:147`](../lib/sequence.nex#L147)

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

[Source `@std/set.nex:63`](../lib/set.nex#L63)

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

[Source `@std/set.nex:51`](../lib/set.nex#L51)

### `std::set::items`

```nex
pub fn items<T>(set: Set<T>) -> list<T>
```

[Source `@std/set.nex:75`](../lib/set.nex#L75)

### `std::set::remove`

```nex
pub fn remove<T>(set: Set<T>, value: T) -> Set<T>
```

[Source `@std/set.nex:35`](../lib/set.nex#L35)

### `std::set::size`

```nex
pub fn size<T>(set: Set<T>) -> i64
```

[Source `@std/set.nex:79`](../lib/set.nex#L79)

### `std::set::union`

```nex
pub fn union<T>(left: Set<T>, right: Set<T>) -> Set<T>
```

[Source `@std/set.nex:41`](../lib/set.nex#L41)

## `std::sql`

Parameterized SQL and typed rows for native applications.

Import from `std/sql.nex`.

### `std::sql::Column`

```nex
pub struct Column
```

The SQL result alias and its value.

[Source `@std/sql.nex:8`](../lib/sql.nex#L8)

#### `std::sql::Column::name`

```nex
name: str
```

[Source `@std/sql.nex:8`](../lib/sql.nex#L8)

#### `std::sql::Column::value`

```nex
value: std::sql::Value
```

[Source `@std/sql.nex:8`](../lib/sql.nex#L8)

### `std::sql::Cursor`

```nex
pub server resource Cursor
```

An incremental reader holding a read-only database snapshot.

[Source `@std/sql.nex:137`](../lib/sql.nex#L137)

### `std::sql::Database`

```nex
pub enum Database
```

Select the host-configured SQLite or PostgreSQL database.

[Source `@std/sql.nex:131`](../lib/sql.nex#L131)

#### `std::sql::Database::SQLite`

```nex
SQLite()
```

[Source `@std/sql.nex:131`](../lib/sql.nex#L131)

#### `std::sql::Database::PostgreSQL`

```nex
PostgreSQL()
```

[Source `@std/sql.nex:131`](../lib/sql.nex#L131)

### `std::sql::Transaction`

```nex
pub server resource Transaction
```

A database transaction owned by the current structured task scope.

[Source `@std/sql.nex:134`](../lib/sql.nex#L134)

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

[Source `@std/sql.nex:5`](../lib/sql.nex#L5)

#### `std::sql::Value::Boolean`

```nex
Boolean(value: bool)
```

[Source `@std/sql.nex:5`](../lib/sql.nex#L5)

#### `std::sql::Value::Integer`

```nex
Integer(value: i64)
```

[Source `@std/sql.nex:5`](../lib/sql.nex#L5)

#### `std::sql::Value::Real`

```nex
Real(value: f64)
```

[Source `@std/sql.nex:5`](../lib/sql.nex#L5)

#### `std::sql::Value::Text`

```nex
Text(value: str)
```

[Source `@std/sql.nex:5`](../lib/sql.nex#L5)

#### `std::sql::Value::Blob`

```nex
Blob(value: bytes)
```

[Source `@std/sql.nex:5`](../lib/sql.nex#L5)

### `std::sql::begin`

```nex
pub server fn begin(database: Database, timeout_ms: i64) -> result<Transaction> !{task,db}
```

Begin a read-write transaction. Ownership cleanup rolls back an unfinished transaction.

[Source `@std/sql.nex:160`](../lib/sql.nex#L160)

### `std::sql::blob`

```nex
pub fn blob(row: list<Column>, name: str) -> result<bytes>
```

Read an arbitrary binary column.

[Source `@std/sql.nex:64`](../lib/sql.nex#L64)

### `std::sql::boolean`

```nex
pub fn boolean(row: list<Column>, name: str) -> result<bool>
```

Read a boolean column. SQLite represents booleans as integers 0 and 1.

[Source `@std/sql.nex:44`](../lib/sql.nex#L44)

### `std::sql::close_cursor`

```nex
pub server fn close_cursor(cursor: Cursor, timeout_ms: i64) -> result<bool> !{task,db}
```

Release a cursor early. Its task scope also releases abandoned cursors.

[Source `@std/sql.nex:195`](../lib/sql.nex#L195)

### `std::sql::column`

```nex
pub fn column(row: list<Column>, name: str) -> result<Value>
```

Find one unambiguously named column in a row.

[Source `@std/sql.nex:11`](../lib/sql.nex#L11)

### `std::sql::commit`

```nex
pub server fn commit(transaction: Transaction, timeout_ms: i64) -> result<bool> !{task,db}
```

Commit and release the transaction.

[Source `@std/sql.nex:175`](../lib/sql.nex#L175)

### `std::sql::cursor_next`

```nex
pub server fn cursor_next(cursor: Cursor, maximum: i64, timeout_ms: i64) -> result<list<list<Column>>> !{task,db}
```

Read 1..128 rows at a time. An empty list marks the end of the stream.

[Source `@std/sql.nex:190`](../lib/sql.nex#L190)

### `std::sql::decode_rows`

```nex
pub fn decode_rows<T>(rows: list<list<Column>>, decode: fn(list<Column>) -> result<T> !{? E}) -> result<list<T>> !{? E}
```

Convert each row using an explicitly typed decoder.

[Source `@std/sql.nex:79`](../lib/sql.nex#L79)

### `std::sql::integer`

```nex
pub fn integer(row: list<Column>, name: str) -> result<i64>
```

Read an integer column without converting strings or real numbers.

[Source `@std/sql.nex:26`](../lib/sql.nex#L26)

### `std::sql::is_null`

```nex
pub fn is_null(row: list<Column>, name: str) -> result<bool>
```

Test whether the named column is SQL NULL.

[Source `@std/sql.nex:73`](../lib/sql.nex#L73)

### `std::sql::open_cursor`

```nex
pub server fn open_cursor(database: Database, statement: str, params: list<Value>, timeout_ms: i64) -> result<Cursor> !{task,db}
```

Start one parameterized read-only query and retain its incremental reader.

[Source `@std/sql.nex:185`](../lib/sql.nex#L185)

### `std::sql::postgres_execute`

```nex
pub server fn postgres_execute(statement: str, params: list<Value>) -> result<i64> !{db}
```

Execute one PostgreSQL statement with $1, $2, ... parameters.

[Source `@std/sql.nex:106`](../lib/sql.nex#L106)

### `std::sql::postgres_execute_async`

```nex
pub server fn postgres_execute_async(statement: str, params: list<Value>, timeout_ms: i64) -> result<i64> !{task,db}
```

Execute one PostgreSQL write outside the scheduler thread.

[Source `@std/sql.nex:145`](../lib/sql.nex#L145)

### `std::sql::postgres_migrate`

```nex
pub server fn postgres_migrate(version: i64, statements: list<str>) -> result<bool> !{db}
```

Apply one numbered PostgreSQL migration atomically. An already applied identical migration returns false.

[Source `@std/sql.nex:116`](../lib/sql.nex#L116)

### `std::sql::postgres_migrate_async`

```nex
pub server fn postgres_migrate_async(version: i64, statements: list<str>, timeout_ms: i64) -> result<bool> !{task,db}
```

Apply an atomic PostgreSQL migration outside the scheduler thread.

[Source `@std/sql.nex:155`](../lib/sql.nex#L155)

### `std::sql::postgres_query`

```nex
pub server fn postgres_query(statement: str, params: list<Value>) -> result<list<list<Column>>> !{db}
```

Run one PostgreSQL statement in a read-only transaction.

[Source `@std/sql.nex:111`](../lib/sql.nex#L111)

### `std::sql::postgres_query_async`

```nex
pub server fn postgres_query_async(statement: str, params: list<Value>, timeout_ms: i64) -> result<list<list<Column>>> !{task,db}
```

Run one read-only PostgreSQL query on the task I/O pool, with a deadline in milliseconds.

[Source `@std/sql.nex:126`](../lib/sql.nex#L126)

### `std::sql::real`

```nex
pub fn real(row: list<Column>, name: str) -> result<f64>
```

Read a finite real column.

[Source `@std/sql.nex:35`](../lib/sql.nex#L35)

### `std::sql::rollback`

```nex
pub server fn rollback(transaction: Transaction, timeout_ms: i64) -> result<bool> !{task,db}
```

Roll back and release the transaction.

[Source `@std/sql.nex:180`](../lib/sql.nex#L180)

### `std::sql::sqlite_execute`

```nex
pub server fn sqlite_execute(statement: str, params: list<Value>) -> result<i64> !{db}
```

Execute one SQLite statement with positional ? parameters. Return the affected row count.

[Source `@std/sql.nex:91`](../lib/sql.nex#L91)

### `std::sql::sqlite_execute_async`

```nex
pub server fn sqlite_execute_async(statement: str, params: list<Value>, timeout_ms: i64) -> result<i64> !{task,db}
```

Execute one SQLite write outside the scheduler thread.

[Source `@std/sql.nex:140`](../lib/sql.nex#L140)

### `std::sql::sqlite_migrate`

```nex
pub server fn sqlite_migrate(version: i64, statements: list<str>) -> result<bool> !{db}
```

Apply one numbered SQLite migration atomically. An already applied identical migration returns false.

[Source `@std/sql.nex:101`](../lib/sql.nex#L101)

### `std::sql::sqlite_migrate_async`

```nex
pub server fn sqlite_migrate_async(version: i64, statements: list<str>, timeout_ms: i64) -> result<bool> !{task,db}
```

Apply an atomic SQLite migration outside the scheduler thread.

[Source `@std/sql.nex:150`](../lib/sql.nex#L150)

### `std::sql::sqlite_query`

```nex
pub server fn sqlite_query(statement: str, params: list<Value>) -> result<list<list<Column>>> !{db}
```

Run one read-only SQLite statement with positional ? parameters.

[Source `@std/sql.nex:96`](../lib/sql.nex#L96)

### `std::sql::sqlite_query_async`

```nex
pub server fn sqlite_query_async(statement: str, params: list<Value>, timeout_ms: i64) -> result<list<list<Column>>> !{task,db}
```

Run one read-only SQLite query on the task I/O pool, with a deadline in milliseconds.

[Source `@std/sql.nex:121`](../lib/sql.nex#L121)

### `std::sql::text`

```nex
pub fn text(row: list<Column>, name: str) -> result<str>
```

Read a UTF-8 text column.

[Source `@std/sql.nex:55`](../lib/sql.nex#L55)

### `std::sql::tx_execute`

```nex
pub server fn tx_execute(transaction: Transaction, statement: str, params: list<Value>, timeout_ms: i64) -> result<i64> !{task,db}
```

Apply one statement within the transaction. An execution failure aborts the transaction.

[Source `@std/sql.nex:170`](../lib/sql.nex#L170)

### `std::sql::tx_query`

```nex
pub server fn tx_query(transaction: Transaction, statement: str, params: list<Value>, timeout_ms: i64) -> result<list<list<Column>>> !{task,db}
```

Query on the connection retained by the transaction, including its own writes.

[Source `@std/sql.nex:165`](../lib/sql.nex#L165)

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

## `std::tcp`

Import from `std/tcp.nex`.

### `std::tcp::Client`

```nex
pub struct Client
```

[Source `@std/tcp.nex:4`](../lib/tcp.nex#L4)

#### `std::tcp::Client::exchange`

```nex
exchange: server fn(std::tcp::Request)->result<bytes>!{ffi,task}
```

[Source `@std/tcp.nex:4`](../lib/tcp.nex#L4)

### `std::tcp::Request`

```nex
pub struct Request
```

[Source `@std/tcp.nex:3`](../lib/tcp.nex#L3)

#### `std::tcp::Request::endpoint`

```nex
endpoint: str
```

[Source `@std/tcp.nex:3`](../lib/tcp.nex#L3)

#### `std::tcp::Request::body`

```nex
body: bytes
```

[Source `@std/tcp.nex:3`](../lib/tcp.nex#L3)

#### `std::tcp::Request::reply_limit`

```nex
reply_limit: i64
```

[Source `@std/tcp.nex:3`](../lib/tcp.nex#L3)

#### `std::tcp::Request::timeout_ms`

```nex
timeout_ms: i64
```

[Source `@std/tcp.nex:3`](../lib/tcp.nex#L3)

### `std::tcp::client_context`

```nex
pub server fn client_context(exchange:server fn(Request)->result<bytes> !{task,ffi})->Client
```

[Source `@std/tcp.nex:8`](../lib/tcp.nex#L8)

### `std::tcp::execute`

```nex
pub server fn execute(value:Client,request:Request)->result<bytes> !{task,ffi}
```

[Source `@std/tcp.nex:22`](../lib/tcp.nex#L22)

### `std::tcp::request`

```nex
pub fn request(endpoint:str,body:bytes,reply_limit:i64,timeout_ms:i64)->Request
```

[Source `@std/tcp.nex:11`](../lib/tcp.nex#L11)

### `std::tcp::validate`

```nex
pub fn validate(value:Request)->result<bool>
```

[Source `@std/tcp.nex:14`](../lib/tcp.nex#L14)

## `std::text`

Import from `std/text.nex`.

### `std::text::ends_with`

```nex
pub fn ends_with(value: str, suffix: str) -> bool
```

[Source `@std/text.nex:8`](../lib/text.nex#L8)

### `std::text::find`

```nex
pub fn find(value:str, needle:str)->i64
```

[Source `@std/text.nex:101`](../lib/text.nex#L101)

### `std::text::join`

```nex
pub fn join(values: list<str>, separator: str) -> str
```

[Source `@std/text.nex:21`](../lib/text.nex#L21)

### `std::text::replace`

```nex
pub fn replace(value:str, needle:str, replacement:str)->str
```

[Source `@std/text.nex:141`](../lib/text.nex#L141)

### `std::text::split`

```nex
pub fn split(value:str, separator:str)->list<str>
```

[Source `@std/text.nex:127`](../lib/text.nex#L127)

### `std::text::starts_with`

```nex
pub fn starts_with(value: str, prefix: str) -> bool
```

[Source `@std/text.nex:3`](../lib/text.nex#L3)

### `std::text::trim`

```nex
pub fn trim(value:str)->str
```

[Source `@std/text.nex:162`](../lib/text.nex#L162)

## `std::time`

Gregorian dates, Unix timestamps and elapsed-time measurement.

Import from `std/time.nex`.

### `std::time::Civil`

```nex
pub struct Civil
```

A calendar date and clock time interpreted with an explicit offset.

[Source `@std/time.nex:9`](../lib/time.nex#L9)

#### `std::time::Civil::date`

```nex
date: std::time::Date
```

[Source `@std/time.nex:9`](../lib/time.nex#L9)

#### `std::time::Civil::hour`

```nex
hour: i64
```

[Source `@std/time.nex:9`](../lib/time.nex#L9)

#### `std::time::Civil::minute`

```nex
minute: i64
```

[Source `@std/time.nex:9`](../lib/time.nex#L9)

#### `std::time::Civil::second`

```nex
second: i64
```

[Source `@std/time.nex:9`](../lib/time.nex#L9)

#### `std::time::Civil::nanoseconds`

```nex
nanoseconds: i64
```

[Source `@std/time.nex:9`](../lib/time.nex#L9)

### `std::time::Date`

```nex
pub struct Date
```

A Gregorian calendar date in years 0000 through 9999.

[Source `@std/time.nex:7`](../lib/time.nex#L7)

#### `std::time::Date::year`

```nex
year: i64
```

[Source `@std/time.nex:7`](../lib/time.nex#L7)

#### `std::time::Date::month`

```nex
month: i64
```

[Source `@std/time.nex:7`](../lib/time.nex#L7)

#### `std::time::Date::day`

```nex
day: i64
```

[Source `@std/time.nex:7`](../lib/time.nex#L7)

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

[Source `@std/time.nex:5`](../lib/time.nex#L5)

#### `std::time::Instant::nanoseconds`

```nex
nanoseconds: i64
```

[Source `@std/time.nex:5`](../lib/time.nex#L5)

### `std::time::Tick`

```nex
pub struct Tick
```

A monotonic reading. Compare readings from the same process or browser context.

[Source `@std/time.nex:11`](../lib/time.nex#L11)

#### `std::time::Tick::nanoseconds`

```nex
nanoseconds: i64
```

[Source `@std/time.nex:11`](../lib/time.nex#L11)

### `std::time::at_offset`

```nex
pub fn at_offset(value: Instant, offset_seconds: i64) -> result<Civil>
```

Convert an instant to calendar fields at an offset given in seconds east of UTC.

[Source `@std/time.nex:81`](../lib/time.nex#L81)

### `std::time::date_from_unix_days`

```nex
pub fn date_from_unix_days(days: i64) -> result<Date>
```

Convert the number of days since the Unix epoch to a Gregorian date.

[Source `@std/time.nex:49`](../lib/time.nex#L49)

### `std::time::elapsed`

```nex
pub fn elapsed(start: Tick, finish: Tick) -> result<i64>
```

Measure elapsed time using two ticks from the same process or browser context.

**Parameter `start`** The earlier monotonic reading.

**Parameter `finish`** The later monotonic reading.

**Returns** Elapsed nanoseconds.

**Error `E_CLOCK_ORDER`** The ticks are negative or supplied out of order.

[Source `@std/time.nex:220`](../lib/time.nex#L220)

### `std::time::format_date`

```nex
pub fn format_date(value: Date) -> result<str>
```

Format a Gregorian date as YYYY-MM-DD.

[Source `@std/time.nex:173`](../lib/time.nex#L173)

### `std::time::format_iso8601`

```nex
pub fn format_iso8601(value: Instant, offset_seconds: i64) -> result<str>
```

Format an instant at the given whole-minute UTC offset. A zero offset is written as Z.

[Source `@std/time.nex:179`](../lib/time.nex#L179)

### `std::time::format_utc`

```nex
pub fn format_utc(value: Instant) -> result<str>
```

Format an instant in UTC with a trailing Z.

[Source `@std/time.nex:198`](../lib/time.nex#L198)

### `std::time::from_offset`

```nex
pub fn from_offset(value: Civil, offset_seconds: i64) -> result<Instant>
```

Interpret a civil time at a UTC offset given in seconds east of UTC.

[Source `@std/time.nex:68`](../lib/time.nex#L68)

### `std::time::monotonic`

```nex
pub fn monotonic() -> Tick !{io}
```

Sample the host monotonic clock in nanosecond units.

[Source `@std/time.nex:210`](../lib/time.nex#L210)

### `std::time::now_utc`

```nex
pub fn now_utc() -> Instant !{io}
```

Sample the system wall clock in UTC with millisecond precision.

[Source `@std/time.nex:203`](../lib/time.nex#L203)

### `std::time::parse_date`

```nex
pub fn parse_date(value: str) -> result<Date>
```

Parse four-digit Gregorian dates in YYYY-MM-DD form.

[Source `@std/time.nex:115`](../lib/time.nex#L115)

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

[Source `@std/time.nex:143`](../lib/time.nex#L143)

### `std::time::unix_days`

```nex
pub fn unix_days(value: Date) -> result<i64>
```

Count calendar days from 1970-01-01. Pre-epoch dates return negative values.

[Source `@std/time.nex:32`](../lib/time.nex#L32)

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

[Source `@std/time_zone.nex:7`](../lib/time_zone.nex#L7)

#### `std::time_zone::Transition::offset`

```nex
offset: i64
```

[Source `@std/time_zone.nex:7`](../lib/time_zone.nex#L7)

### `std::time_zone::Zone`

```nex
pub struct Zone
```

A named zone containing an initial offset and an ordered transition table.

[Source `@std/time_zone.nex:9`](../lib/time_zone.nex#L9)

#### `std::time_zone::Zone::name`

```nex
name: str
```

[Source `@std/time_zone.nex:9`](../lib/time_zone.nex#L9)

#### `std::time_zone::Zone::initial_offset`

```nex
initial_offset: i64
```

[Source `@std/time_zone.nex:9`](../lib/time_zone.nex#L9)

#### `std::time_zone::Zone::transitions`

```nex
transitions: list<std::time_zone::Transition>
```

[Source `@std/time_zone.nex:9`](../lib/time_zone.nex#L9)

#### `std::time_zone::Zone::fixed_future`

```nex
fixed_future: bool
```

[Source `@std/time_zone.nex:9`](../lib/time_zone.nex#L9)

### `std::time_zone::fixed_offset`

```nex
pub fn fixed_offset(name: str, offset_seconds: i64) -> result<Zone>
```

Create a fixed-offset zone with a display name.

[Source `@std/time_zone.nex:130`](../lib/time_zone.nex#L130)

### `std::time_zone::format_iana`

```nex
pub server fn format_iana(name: str, value: time::Instant) -> result<str>
```

Format an instant at the whole-minute offset for a named IANA zone.

[Source `@std/time_zone.nex:177`](../lib/time_zone.nex#L177)

### `std::time_zone::format_iso8601`

```nex
pub fn format_iso8601(zone: Zone, value: time::Instant) -> result<str>
```

Format local time at the whole-minute offset selected from the supplied zone.

[Source `@std/time_zone.nex:160`](../lib/time_zone.nex#L160)

### `std::time_zone::iana_local`

```nex
pub server fn iana_local(name: str, value: time::Instant) -> result<time::Civil>
```

Convert an instant to local calendar fields in a named IANA zone.

[Source `@std/time_zone.nex:171`](../lib/time_zone.nex#L171)

### `std::time_zone::iana_offset`

```nex
pub server fn iana_offset(name: str, value: time::Instant) -> result<i64>
```

Use the native ICU database to find the offset in seconds east of UTC for a named IANA zone.

[Source `@std/time_zone.nex:166`](../lib/time_zone.nex#L166)

### `std::time_zone::load_tzif`

```nex
pub server fn load_tzif(name: str, path: str) -> result<Zone> !{fs}
```

Read a TZif file within the configured filesystem scope.

[Source `@std/time_zone.nex:121`](../lib/time_zone.nex#L121)

### `std::time_zone::local_time`

```nex
pub fn local_time(zone: Zone, value: time::Instant) -> result<time::Civil>
```

Convert an instant to local calendar fields with the supplied zone.

[Source `@std/time_zone.nex:154`](../lib/time_zone.nex#L154)

### `std::time_zone::offset_at`

```nex
pub fn offset_at(zone: Zone, value: time::Instant) -> result<i64>
```

Find the offset in seconds east of UTC using the supplied transition table.

[Source `@std/time_zone.nex:138`](../lib/time_zone.nex#L138)

### `std::time_zone::parse_tzif`

```nex
pub fn parse_tzif(name: str, data: bytes) -> result<Zone>
```

Read explicit TZif time-zone transitions from a byte buffer.

[Source `@std/time_zone.nex:92`](../lib/time_zone.nex#L92)

### `std::time_zone::utc`

```nex
pub fn utc() -> Zone
```

Create a zone with a constant zero offset.

[Source `@std/time_zone.nex:127`](../lib/time_zone.nex#L127)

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

[Source `@std/uuid.nex:21`](../lib/uuid.nex#L21)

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

[Source `@std/web.nex:3`](../lib/web.nex#L3)

#### `std::web::Attribute::value`

```nex
value: str
```

[Source `@std/web.nex:3`](../lib/web.nex#L3)

### `std::web::Binding`

```nex
pub struct Binding
```

[Source `@std/web.nex:4`](../lib/web.nex#L4)

#### `std::web::Binding::event`

```nex
event: str
```

[Source `@std/web.nex:4`](../lib/web.nex#L4)

#### `std::web::Binding::action`

```nex
action: str
```

[Source `@std/web.nex:4`](../lib/web.nex#L4)

### `std::web::Event`

```nex
pub struct Event
```

[Source `@std/web.nex:5`](../lib/web.nex#L5)

#### `std::web::Event::name`

```nex
name: str
```

[Source `@std/web.nex:5`](../lib/web.nex#L5)

#### `std::web::Event::value`

```nex
value: str
```

[Source `@std/web.nex:5`](../lib/web.nex#L5)

#### `std::web::Event::path`

```nex
path: str
```

[Source `@std/web.nex:5`](../lib/web.nex#L5)

### `std::web::View`

```nex
pub struct View
```

[Source `@std/web.nex:6`](../lib/web.nex#L6)

#### `std::web::View::tag`

```nex
tag: str
```

[Source `@std/web.nex:7`](../lib/web.nex#L7)

#### `std::web::View::text`

```nex
text: str
```

[Source `@std/web.nex:8`](../lib/web.nex#L8)

#### `std::web::View::attributes`

```nex
attributes: list<std::web::Attribute>
```

[Source `@std/web.nex:9`](../lib/web.nex#L9)

#### `std::web::View::events`

```nex
events: list<std::web::Binding>
```

[Source `@std/web.nex:10`](../lib/web.nex#L10)

#### `std::web::View::children`

```nex
children: list<std::web::View>
```

[Source `@std/web.nex:11`](../lib/web.nex#L11)

### `std::web::attr`

```nex
pub fn attr(name: str, value: str) -> Attribute
```

[Source `@std/web.nex:14`](../lib/web.nex#L14)

### `std::web::button`

```nex
pub fn button(label: str, action: str) -> View
```

[Source `@std/web.nex:20`](../lib/web.nex#L20)

### `std::web::element`

```nex
pub fn element(tag: str, attributes: list<Attribute>, events: list<Binding>, children: list<View>) -> View
```

[Source `@std/web.nex:17`](../lib/web.nex#L17)

### `std::web::input`

```nex
pub fn input(id: str, value: str, action: str) -> View
```

[Source `@std/web.nex:26`](../lib/web.nex#L26)

### `std::web::link`

```nex
pub fn link(label: str, path: str) -> View
```

[Source `@std/web.nex:23`](../lib/web.nex#L23)

### `std::web::on`

```nex
pub fn on(event: str, action: str) -> Binding
```

[Source `@std/web.nex:15`](../lib/web.nex#L15)

### `std::web::text`

```nex
pub fn text(value: str) -> View
```

[Source `@std/web.nex:16`](../lib/web.nex#L16)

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

[Source `@std/worker.nex:6`](../lib/worker.nex#L6)

#### `std::worker::Command::input`

```nex
input: result<$std::worker::Command::T>
```

[Source `@std/worker.nex:6`](../lib/worker.nex#L6)

#### `std::worker::Command::action`

```nex
action: str
```

[Source `@std/worker.nex:6`](../lib/worker.nex#L6)

#### `std::worker::Command::timeout_ms`

```nex
timeout_ms: i64
```

[Source `@std/worker.nex:6`](../lib/worker.nex#L6)

### `std::worker::Response`

```nex
pub struct Response<T: wire>
```

[Source `@std/worker.nex:8`](../lib/worker.nex#L8)

#### `std::worker::Response::id`

```nex
id: str
```

[Source `@std/worker.nex:8`](../lib/worker.nex#L8)

#### `std::worker::Response::value`

```nex
value: result<$std::worker::Response::T>
```

[Source `@std/worker.nex:8`](../lib/worker.nex#L8)

### `std::worker::cancel`

```nex
pub fn cancel<T: wire>(id: str) -> Command<T>
```

[Source `@std/worker.nex:12`](../lib/worker.nex#L12)

### `std::worker::cancel_all`

```nex
pub fn cancel_all<T: wire>() -> Command<T>
```

[Source `@std/worker.nex:15`](../lib/worker.nex#L15)

### `std::worker::request`

```nex
pub fn request<T: wire>(id: str, input: T, action: str, timeout_ms: i64) -> Command<T>
```

[Source `@std/worker.nex:9`](../lib/worker.nex#L9)

### `std::worker::response`

```nex
pub fn response<T: wire>(event: web::Event) -> result<Response<T>>
```

[Source `@std/worker.nex:18`](../lib/worker.nex#L18)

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

[Source `@std/xml.nex:5`](../lib/xml.nex#L5)

#### `std::xml::Event::name`

```nex
name: str
```

[Source `@std/xml.nex:5`](../lib/xml.nex#L5)

#### `std::xml::Event::value`

```nex
value: str
```

[Source `@std/xml.nex:5`](../lib/xml.nex#L5)

### `std::xml::parse`

```nex
pub server fn parse(value: str, event_limit: i64) -> result<list<Event>>
```

Parse XML into ordered events. Document type declarations are outside this API.

[Source `@std/xml.nex:8`](../lib/xml.nex#L8)
