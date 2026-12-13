"""Checked operations in standalone native release applications."""
import json
import os
import platform
from pathlib import Path
import re
import subprocess
import unittest

import support as harness


SOURCE = """module numeric;
import "std/cli.nex" as cli;

struct Pair { x: f64; y: f64; }
struct Entry { id: i64; active: bool; value: Pair; }

fn read(rows: list<Entry>, index: i64) -> f64 {
  let item = rows[index];
  if item.active && item.id == 2 {
    return checked(item.value, 2.0);
  }
  return item.value.y;
}

fn pick(a: f64, b: f64) -> f64 {
  if a > b { return a; }
  return b;
}

fn affine(x: f64) -> f64 {
  return x * 0.9999999 + 0.0000002;
}

fn checked(p: Pair, scale: f64) -> f64 {
  return ((p.x - p.y) * scale + p.y) / scale;
}

fn boundary(x: f64) -> f64 {
  return x + 9.9792015476736e291;
}

fn exercise() -> unit {
  let rows = [Entry(2, true, Pair(7.0, 4.0)), Entry(3, false, Pair(6.0, 9.0))];
  assert(read(rows, 0) == 5.0);
  assert(read(rows, 1) == 9.0);
  assert(affine(0.0) == 0.0000002);
  assert(checked(Pair(7.0, 4.0), 2.0) == 5.0);
  assert(-5e-324 * 0.5 == 0.0);
  assert(-5e-324 / 2.0 == 0.0);
  assert(-5e-324 * 0.5000000000000001 == -5e-324);
  assert(-5e-324 / 1.9999999999999998 == -5e-324);
  assert(1.7976931348623157e308 + 1.0 == 1.7976931348623157e308);
  assert(false && checked(Pair(1.0, 1.0), 0.0) == 0.0 || true);
}

test fn verified() -> unit {
  exercise();
}

server fn main() -> unit !{io} {
  let args: list<str> = unwrap(cli::args());
  if len(args) > 0 {
    if args[0] == "bounds" { print(read([Entry(2, true, Pair(1.0, 2.0))], -1)); }
    if args[0] == "zero" { print(checked(Pair(1.0, 0.0), 0.0)); }
    if args[0] == "multiply" { print(checked(Pair(1.7976931348623157e308, 0.0), 2.0)); }
    if args[0] == "boundary" { print(boundary(1.7976931348623157e308)); }
  }
  exercise();
  print(pick(2.0, 3.0) == 3.0);
}
"""


COLLECTIONS = """module readings;
import "std/cli.nex" as cli;
import "std/list.nex" as lists;
import "std/float_math.nex" as floats;

struct Point { x: f64; y: f64; }
struct Row { id: i64; ok: bool; p: Point; }

fn by_id(rows: list<Row>) -> list<Row> {
  return lists::sort_by<Row> !{}(rows, fn(a: Row, b: Row) -> bool {
    return a.id < b.id;
  });
}

fn distance(a: Point, b: Point) -> f64 {
  return a.x - b.x;
}

fn scan(input: list<Row>, origin: Point, start: i64, stop: i64) -> f64 {
  let rows = input;
  var i = start;
  var total = 0.0;
  while i < stop {
    let row = rows[i];
    if row.ok && row.id < 0 {
      total = total + distance(row.p, origin);
    }
    i = i + 1;
  }
  return total;
}

fn packed_series(point: Point, item: Row, stop: i64) -> f64 {
  var samples: list<Row> = [];
  var i = 0;
  while i < 37 {
    samples = push(samples, item);
    i = i + 1;
  }
  return scan(samples, point, 0, stop);
}

fn rounded(n: f64) -> f64 {
  return unwrap(floats::round_f32(n));
}

fn exercise() -> i64 {
  let a = Row(4, false, Point(3.0, 4.0));
  let b = Row(-2, true, Point(7.0, 0.0));
  let c = Row(-2, true, Point(9.0, 1.0));
  var items = [a, b];
  let saved = items;
  items = push(items, c);
  let order = by_id(items);
  assert(saved == [a, b]);
  assert(items == [a, b, c]);
  assert(scan(items, a.p, 0, 3) == 10.0);
  assert(packed_series(a.p, b, 37) == 148.0);
  assert(scan(saved, a.p, 0, 2) == 4.0);
  assert(scan([], a.p, 0, 0) == 0.0);
  var growing: list<Row> = [];
  var limit = 0;
  while limit < 30 {
    let old = growing;
    growing = push(growing, b);
    assert(scan(old, a.p, 0, limit) + 4.0 == scan(growing, a.p, 0, limit + 1));
    limit = limit + 1;
  }
  assert(scan(growing, a.p, 0, 30) == 120.0);
  var ids: list<i64> = [];
  for item in items { ids = push(ids, item.id); }
  let snapshot = ids;
  for id in ids { ids = push(ids, id); }
  assert(snapshot == [4, -2, -2]);
  assert(ids == [4, -2, -2, 4, -2, -2]);
  assert(rounded(16777217.0) == 16777216.0);
  assert(rounded(-1e-100) == 0.0);
  assert(error_code(floats::round_f32(1e300)) == "E_FLOAT_RANGE");
  if order[0].id < 0 { assert(order == [b, c, a]); }
  else { assert(order == [a, b, c]); }
  return order[0].id;
}

test fn replay() -> unit { assert(exercise() == -2); }

server fn main() -> unit !{io} {
  let args: list<str> = unwrap(cli::args());
  if len(args) > 0 {
    let p = Point(1.0, 2.0);
    let data = [Row(-1, true, p)];
    if args[0] == "negative" { print(scan(data, p, -1, 0)); }
    if args[0] == "past" { print(scan(data, p, 1, 2)); }
    if args[0] == "array_past" { print(packed_series(p, data[0], 38)); }
    if args[0] == "empty" { print(scan([], p, 0, 1)); }
    if args[0] == "large" { print(rounded(1e300)); }
  }
  print(exercise());
}
"""


RECORDS = """module rows;
import "std/cli.nex" as cli;
import "std/float_math.nex" as floats;

struct Sample { id: i64; good: bool; x: f64; y: f64; }
struct Source { id: i64; data: list<f64>; }

fn to_sample(r: Source) -> Sample {
  let x = unwrap(floats::round_f32(r.data[0]));
  let y = unwrap(floats::round_f32(r.data[1]));
  return Sample(r.id, x > 0.0, x, y);
}

fn same(a: Sample, b: Sample) -> bool {
  return a.id == b.id && a.good == b.good && a.x == b.x && a.y == b.y;
}

fn member(items: list<Sample>, key: Sample) -> bool {
  for prior in items {
    if same(prior, key) { return true; }
  }
  return false;
}

fn count_keys(inputs: list<Source>) -> i64 {
  var unique: list<Sample> = [];
  var n = 0;
  for src in inputs {
    let value = to_sample(src);
    if value.good && !member(unique, value) {
      unique = push(unique, value);
      n = n + 1;
    }
  }
  return n;
}

fn replace_while_reading(a: Source, b: Source) -> i64 {
  var rows = [a];
  var answer = 0;
  var i = 0;
  while i < 1 {
    let prior = rows[i];
    rows = [b];
    answer = to_sample(prior).id;
    i = i + 1;
  }
  return answer;
}

fn copy_unique(input: list<Sample>, key: Sample) -> bool {
  var selected: list<Sample> = [];
  for item in input {
    if !member(selected, item) { selected = push(selected, item); }
  }
  return member(selected, key);
}

fn escape(r: Source) -> list<Sample> {
  let value = to_sample(r);
  return [value, value];
}

fn exercise() -> i64 {
  let a = Source(-7, [16777217.0, 4.0]);
  let b = Source(42, [2.0, 3.0]);
  let c = Source(1, [-2.0, 0.0]);
  let saved = escape(a);
  assert(replace_while_reading(a, b) == -7);
  let changed = escape(b);
  assert(saved[0].id == -7 && saved[0].good && saved[1].x == 16777216.0);
  assert(changed[0].x == 2.0 && changed[1].y == 3.0);
  assert(same(to_sample(a), saved[0]));
  assert(member(saved, to_sample(a)));
  assert(!member(saved, to_sample(b)));
  let direct = Sample(-7, true, 16777216.0, 4.0);
  assert(member(saved, direct));
  assert(!copy_unique([], direct));
  assert(copy_unique(saved, direct));
  assert(!copy_unique(changed, direct));
  var many: list<Sample> = [];
  var i = 0;
  while i < 100 {
    many = push(many, Sample(i, true, 3.5, 0.0));
    i = i + 1;
  }
  assert(copy_unique(many, Sample(99, true, 3.5, 0.0)));
  assert(!copy_unique(many, Sample(100, true, 3.5, 0.0)));
  return count_keys([a, a, b, c, a, b]);
}

test fn all_paths() -> unit { assert(exercise() == 2); }

server fn main() -> unit !{io} {
  let args: list<str> = unwrap(cli::args());
  if len(args) > 0 {
    if args[0] == "short" { print(count_keys([Source(2, [1.0])])); }
    if args[0] == "first" { print(count_keys([Source(3, [1e300])])); }
  }
  print(exercise());
}
"""


PAIRED = """module paired;
import "std/cli.nex" as cli;

struct Pair { x: f64; y: f64; }

fn ratios(a: Pair, b: Pair) -> f64 {
  let x = a.x / b.x;
  let y = a.y / b.y;
  return x + y;
}

fn larger(a: f64, b: f64) -> f64 {
  if b <= a { return a; }
  return b;
}

fn difference(a: Pair, b: Pair) -> f64 {
  let x = larger(a.x, b.x) - a.x;
  let y = larger(a.y, b.y) - a.y;
  return x - y;
}

fn scale(a: Pair, b: Pair) -> f64 {
  let x = a.x * b.x;
  let y = a.y * b.y;
  return x + y;
}

fn dependent(a: Pair) -> f64 {
  let x = a.x + 2.0;
  let y = x + 3.0;
  return y;
}

fn exercise() -> i64 {
  assert(ratios(Pair(4.0, 6.0), Pair(2.0, 2.0)) == 5.0);
  assert(difference(Pair(4.0, 6.0), Pair(2.0, 9.0)) == -3.0);
  assert(scale(Pair(-5e-324, 5e-324), Pair(0.5, 1.0)) == 5e-324);
  assert(dependent(Pair(1.0, 5.0)) == 6.0);
  return 17;
}

test fn checked_pairs() -> unit { assert(exercise() == 17); }

server fn main() -> unit !{io} {
  let args: list<str> = unwrap(cli::args());
  if len(args) > 0 {
    let hi = 1.7976931348623157e308;
    if args[0] == "first" { print(ratios(Pair(1.0, hi), Pair(0.0, 0.5))); }
    if args[0] == "second" { print(ratios(Pair(1.0, hi), Pair(2.0, 0.5))); }
    if args[0] == "overflow" { print(ratios(Pair(hi, 1.0), Pair(0.5, 0.0))); }
    if args[0] == "nan" { print(ratios(Pair(1.0, 0.0), Pair(2.0, 0.0))); }
  }
  print(exercise());
}
"""


NMS = """module vision;
import "std/cli.nex" as cli;
import "std/nms.nex" as nms;

fn checked() -> list<i64> {
  let a = nms::Candidate(7, 0.9, [0.0, 0.0, 3.0, 1.0]);
  let b = nms::Candidate(9, 0.9, [1.0, 0.0, 4.0, 1.0]);
  let c = nms::Candidate(-3, 0.5, [8.0, 0.0, 11.0, 1.0, 0.0]);
  let empty = nms::Candidate(22, 0.2, [2.0, 3.0, 1.0, 0.0]);
  let same = nms::Candidate(21, 0.1, [0.0, 0.0, 3.00000001, 1.0]);
  assert(nms::select([], 0.5) == []);
  assert(nms::select([a, b], 0.5) == [7]);
  assert(nms::select([b, a], 0.5) == [9]);
  assert(nms::select([a, b], 0.5000000000000001) == [7, 9]);
  assert(nms::select([a, same], 1.0) == [7]);
  assert(nms::select([c, empty, a], 0.0) == [7]);
  assert(nms::select([empty, empty], 0.1) == [22, 22]);
  let many = list(65, fn(i: i64) -> nms::Candidate {
    return nms::Candidate(8000000000 - i, 0.5, [0.0, 0.0, 0.0, 1.0]);
  });
  let expected = list(65, fn(i: i64) -> i64 { return 8000000000 - i; });
  assert(nms::select(many, 0.5) == expected);
  return nms::select([c, b, a, same, empty], 0.5);
}

test fn order_and_thresholds() -> unit { assert(checked() == [9, -3, 22]); }

server fn main() -> unit !{io} {
  let args = unwrap(cli::args());
  if len(args) > 0 {
    let short = nms::Candidate(1, 0.6, [0.0]);
    let huge = nms::Candidate(2, 0.7, [1e300]);
    let wide = nms::Candidate(3, 0.8, [-3e38, 0.0, 3e38, 1.0]);
    if args[0] == "range" { print(nms::select([short, huge], 0.5)); }
    if args[0] == "short" { print(nms::select([short], 0.5)); }
    if args[0] == "width" { print(nms::select([short, wide], 0.0)); }
  }
  print(encode_json(checked()));
}
"""


REDUCTION = """module reduction;

struct Reading { value: f64; }
struct Channel { id: i64; value: f64; }
fn above(items: list<f64>, limit: f64) -> i64 {
  var n = 0;
  for v in items {
    if v >= limit { n = n + 1; }
  }
  return n;
}
fn below(items: list<i64>, limit: i64) -> i64 {
  var n = 0;
  for v in items {
    if v < limit { n = n + 1; }
  }
  return n;
}
fn by_field(items: list<Reading>, limit: f64) -> i64 {
  var n = 0;
  for r in items {
    if r.value != limit { n = n + 1; }
  }
  return n;
}
fn count_channels(items: list<Channel>, limit: f64) -> i64 {
  var n = 0;
  for r in items {
    if r.value <= limit { n = n + 1; }
  }
  return n;
}
fn ordinary(items: list<i64>, limit: i64) -> i64 {
  var n = 0;
  for r in items {
    if r > limit { n = n + 2; }
  }
  return n;
}
fn exercise() -> i64 {
  assert(above([], 1.0) == 0);
  assert(above([1.0, 2.5, 4.0, -1.5, 3.0], 2.5) == 3);
  assert(below([-1, 0, 0, 1, 2], 1) == 3);
  assert(by_field([Reading(1.0), Reading(-1.0), Reading(0.0)], 0.0) == 2);
  assert(count_channels([Channel(100, 2.0), Channel(-10, 0.0), Channel(-1, 3.0)], 2.0) == 2);
  assert(ordinary([0, 1, 2, 3, 4], 1) == 6);
  let many: list<i64> = list(257, fn(i: i64) -> i64 { return i; });
  return below(many, 239);
}

test fn count_results() -> unit { assert(exercise() == 239); }
fn main() -> unit !{io} { print(exercise()); }
"""


DENSE = """module proof;
import "std/dense.nex" as d;

fn exercise() -> i64 {
  let source = unwrap(d::pack_f32([1.0, 2.0, 3.0, 4.0]));
  assert(len(source.data) == 16);
  assert(unwrap(d::dot_f32(source,source)) == 30.0);
  assert(unwrap(d::top_k_f32(source,2)) == [3,2]);
  let a = unwrap(d::slice_f32(source,1,2));
  let b = unwrap(d::affine_f32(a,2.0,1.0));
  assert(unwrap(d::f32_at(b,1)) == 7.0);
  let tail = unwrap(d::pack_f32([1.0,2.0,3.0,4.0,5.0]));
  let fused = unwrap(d::affine_f32(tail,-2.0,1.0));
  assert(fused == unwrap(d::pack_f32([-1.0,-3.0,-5.0,-7.0,-9.0])));
  let wide = unwrap(d::pack_f32([1.0,1.0,3e38,1.0,1.0]));
  assert(error_code(d::affine_f32(wide,2.0,0.0)) == "E_FLOAT_RANGE");
  let unaligned = d::F32(slice(unwrap(bytes([255])) + tail.data,1,20));
  assert(unwrap(d::affine_f32(unaligned,1.0,0.0)) == tail);
  let long_input = unwrap(d::pack_f32(list(4099,fn(i:i64)->f64 { return 1.0; })));
  let zeros = unwrap(d::pack_f32(list(4099,fn(i:i64)->f64 { return 0.0; })));
  assert(unwrap(d::affine_f32(long_input,-1.0,1.0)) == zeros);
  assert(unwrap(d::affine_f32(long_input,1.0,-1.0)) == zeros);
  let transformed = unwrap(d::affine_f32(long_input,2.0,1.0));
  assert(unwrap(d::f32_at(transformed,4098)) == 3.0);
  assert(unwrap(d::f32_at(unwrap(d::matmul_f32(source,source,2,2,2)),3)) == 22.0);
  let raw = unwrap(d::pack_i8([-128,127,1,-1]));
  let matrix = unwrap(d::matmul_i8(raw,raw,2,2,2));
  assert(unwrap(d::i32_at(matrix,0)) == 16511);
  assert(unwrap(d::i8_at(raw,0)) == -128);
  assert(unwrap(d::i32_at(unwrap(d::pack_i32([-2147483648,2147483647])),0)) == -2147483648);
  assert(unwrap(d::u8_at(unwrap(d::pack_u8([0,255])),1)) == 255);
  assert(error_code(d::pack_u8([256])) == "E_RANGE");
  assert(error_code(d::pack_i8([-129])) == "E_RANGE");
  assert(error_code(d::pack_i32([2147483648])) == "E_RANGE");
  assert(error_code(d::pack_f32([1e99])) == "E_FLOAT_RANGE");
  assert(error_code(d::f32_at(d::F32(unwrap(bytes([0,0,128,127]))),0)) == "E_FLOAT_RANGE");
  assert(error_code(d::view_f32(source.data,3)) == "E_SHAPE");
  assert(error_code(d::matmul_f32(a,b,4,5,6)) == "E_SHAPE");
  assert(error_code(d::slice_i8(raw,2,3)) == "E_BOUNDS");
  assert(error_code(d::dot_f32(source,a)) == "E_SHAPE");
  assert(error_code(d::slice_f32(source,9223372036854775807,3)) == "E_BOUNDS");
  let scores = unwrap(d::pack_f32([0.2, 0.6, 0.6, 0.4]));
  assert(unwrap(d::top_k_f32(scores,2)) == [1,2]);
  assert(unwrap(d::top_k_f32(scores,0)) == []);
  assert(error_code(d::top_k_f32(scores,5)) == "E_RANGE");
  let boxes = unwrap(d::pack_f32([0.0,0.0,3.0,1.0,0.9, 1.0,0.0,4.0,1.0,0.9]));
  assert(unwrap(d::nms_f32(boxes,0.5)) == [0]);
  assert(unwrap(d::nms_f32(boxes,0.5000000000000001)) == [0,1]);
  assert(error_code(d::nms_f32(source,0.5)) == "E_SHAPE");
  let x = [3,1,3,-1,7];
  assert(unwrap(d::unique_i64(x)) == [3,1,-1,7]);
  assert(unwrap(d::histogram_i64(x)) == [3,2,1,1,-1,1,7,1]);
  assert(unwrap(d::window_max_i64(x,2)) == [3,3,3,7]);
  assert(unwrap(d::sorted_i64(x)) == [-1,1,3,3,7]);
  assert(x == [3,1,3,-1,7]);
  assert(unwrap(d::prefix_i64(x)) == [3,4,7,6,13]);
  assert(error_code(d::sum_i64([9223372036854775807,1,-1])) == "E_OVERFLOW");
  assert(error_code(d::prefix_i64([-9223372036854775808,-1])) == "E_OVERFLOW");
  return unwrap(d::sum_i64(x));
}
test fn verify_all() -> unit { assert(exercise() == 13); }
fn main() -> unit !{io} { print(exercise()); }
"""


STORAGE = """module storage_check;
import "std/dense.nex" as d;
import "std/storage.nex" as s;

fn pure_cases() -> i64 {
  let text = d::text_view("Aя🙂B");
  assert(unwrap(d::text_find(text, "🙂", 0)) == 3);
  assert(unwrap(d::text_find(text, "", 8)) == 8);
  assert(unwrap(d::text_find(text, "A", 1)) == -1);
  assert(error_code(d::text_find(text, "A", -1)) == "E_BOUNDS");
  assert(unwrap(d::text_value(unwrap(d::text_slice(text, 1, 6)))) == "я🙂");
  assert(error_code(d::text_slice(text, 2, 1)) == "E_UTF8");
  assert(error_code(d::text_slice(text, 1, 4)) == "E_UTF8");
  let f = d::Array4<i64>(4,5,6,7);
  let pair = d::Array2<i64>(f.a, f.b);
  let triple = d::Array3<i64>(f.b, f.c, f.d);
  assert(pair.b == triple.a);
  let x = [7, 2, 7, -4, 0];
  let v = unwrap(d::span<i64>(x, 1, 2));
  assert(unwrap(d::span_at<i64>(v, 1)) == 7);
  assert(error_code(d::span_at<i64>(v, 2)) == "E_BOUNDS");
  assert(error_code(d::span<i64>(x, 1, 9223372036854775807)) == "E_BOUNDS");
  assert(unwrap(d::order_i64(x)) == [3,4,1,0,2]);
  assert(unwrap(d::partial_order_i64(x, 3)) == [3,4,1]);
  assert(unwrap(d::nth_i64(x, 4)) == 2);
  assert(error_code(d::nth_i64(x, 5)) == "E_RANGE");
  assert(error_code(d::partial_order_i64(x, -1)) == "E_RANGE");
  let values = [5.5, -2.0, -2.0];
  assert(unwrap(d::order_f64(values)) == [1,2,0]);
  assert(unwrap(d::partial_order_f64(values, 0)) == []);
  assert(unwrap(d::nth_f64(values, 1)) == 2);
  let words = ["🙂","Ａ","a","🙂"];
  assert(unwrap(d::order_str(words)) == [2,1,0,3]);
  assert(unwrap(d::partial_order_str(words, 2)) == [2,1]);
  assert(unwrap(d::nth_str(words, 2)) == 0);
  assert(unwrap(d::affine_sum_f32(unwrap(d::pack_f32(values)), 2.0, 1.0)) == 6.0);
  assert(d::transform_reduce<i64,i64,i64>([1,2,3], 0,
    fn(a:i64)->i64 {return a*a;}, fn(a:i64,b:i64)->i64 {return a+b;}) == 14);
  return 23;
}

fn owned_cases() -> i64 !{state} {
  assert(pure_cases() == 23);
  let f = unwrap(s::vector_f32(2));
  let alias = f;
  assert(unwrap(s::capacity<d::F32>(f)) == 2);
  assert(unwrap(s::reserve<d::F32>(f,10)));
  assert(unwrap(s::length<d::F32>(f)) == 0);
  assert(unwrap(s::push_f32(f, 1.5)) == 0);
  assert(unwrap(s::put_f32(f, 0, 2.25)));
  assert(unwrap(s::get_f32(alias,0)) == 2.25);
  assert(error_code(s::push_f32(f,1.0e50)) == "E_FLOAT_RANGE");
  assert(unwrap(s::length<d::F32>(alias)) == 1);
  let frozen = unwrap(s::freeze_f32(f));
  assert(error_code(s::push_f32(alias, 2.0)) == "E_BUFFER_CLOSED");
  assert(unwrap(d::f32_at(frozen,0)) == 2.25);
  let rows = unwrap(s::rows4_f32(0));
  assert(unwrap(s::emplace4(rows,1.0,2.0,3.0,4.0)) == 0);
  assert(error_code(s::emplace4(rows,1.0,1.0e40,3.0,4.0)) == "E_FLOAT_RANGE");
  assert(unwrap(s::component(rows,0,2)) == 3.0);
  assert(error_code(s::component(rows,0,4)) == "E_BOUNDS");
  assert(len(unwrap(s::freeze_rows4(rows)).data) == 16);
  let signed = unwrap(s::vector_i32(0));
  assert(unwrap(s::push_i32(signed, -2147483648)) == 0);
  assert(error_code(s::push_i32(signed, 2147483648)) == "E_RANGE");
  assert(unwrap(s::get_i32(signed,0)) == -2147483648);
  assert(unwrap(s::put_i32(signed,0,2147483647)));
  assert(unwrap(d::i32_at(unwrap(s::freeze_i32(signed)),0)) == 2147483647);
  let small = unwrap(s::vector_i8(0));
  assert(unwrap(s::push_i8(small,-128)) == 0);
  assert(unwrap(s::get_i8(small,0)) == -128);
  assert(unwrap(s::put_i8(small,0,127)));
  assert(unwrap(d::i8_at(unwrap(s::freeze_i8(small)),0)) == 127);
  let u = unwrap(s::vector_u8(0));
  var i = 0;
  while i < 130 {
    assert(unwrap(s::push_u8(u,i)) == i);
    i = i + 1;
  }
  assert(unwrap(s::get_u8(u,129)) == 129);
  assert(error_code(s::push_u8(u,256)) == "E_RANGE");
  assert(unwrap(s::clear<d::U8>(u)));
  assert(unwrap(s::capacity<d::U8>(u)) >= 130);
  assert(unwrap(s::push_u8(u,255)) == 0);
  assert(unwrap(s::put_u8(u,0,42)));
  assert(unwrap(d::u8_at(unwrap(s::freeze_u8(u)),0)) == 42);
  assert(error_code(s::vector_i32(4194305)) == "E_BUFFER_LIMIT");
  let q = unwrap(s::deque(2));
  assert(unwrap(s::push_back(q,1)));
  assert(unwrap(s::push_front(q,0)));
  assert(unwrap(s::pop_front(q)) == 0);
  assert(unwrap(s::push_back(q,2)));
  assert(unwrap(s::push_front(q,0)));
  assert(unwrap(s::front(q)) == 0);
  assert(unwrap(s::back(q)) == 2);
  assert(unwrap(s::pop_back(q)) == 2);
  assert(unwrap(s::pop_front(q)) == 0);
  assert(unwrap(s::pop_front(q)) == 1);
  assert(error_code(s::pop_front(q)) == "E_EMPTY");
  assert(unwrap(s::deque_close(q)));
  let m = unwrap(s::int_map(1));
  assert(unwrap(s::map_set(m, -4, 7)));
  assert(!unwrap(s::map_set(m, -4, 8)));
  assert(unwrap(s::map_has(m, -4)));
  assert(unwrap(s::map_get(m, -4)) == 8);
  assert(unwrap(s::map_erase(m,-4)));
  assert(!unwrap(s::map_erase(m,-4)));
  assert(error_code(s::map_get(m,-4)) == "E_NOT_FOUND");
  assert(unwrap(s::map_set(m,1,2)));
  assert(unwrap(s::map_reset(m)));
  assert(unwrap(s::map_length(m)) == 0);
  assert(unwrap(s::map_close(m)));
  let a = unwrap(s::arena(16));
  assert(unwrap(s::arena_alloc(a,3,1)) == 0);
  assert(unwrap(s::arena_alloc(a,2,8)) == 8);
  assert(unwrap(s::arena_put(a,8,255)));
  assert(unwrap(s::arena_get(a,8)) == 255);
  assert(error_code(s::arena_alloc(a,8,3)) == "E_RANGE");
  assert(unwrap(s::arena_reset(a)));
  assert(unwrap(s::arena_alloc(a,10,4)) == 0);
  assert(unwrap(s::arena_get(a,8)) == 0);
  assert(len(unwrap(s::arena_freeze(a))) == 10);
  assert(error_code(s::arena_get(a,8)) == "E_BUFFER_CLOSED");
  return 47;
}
test fn all_owned() -> unit !{state} {assert(owned_cases()==47);}
fn main() -> unit !{io,state} {print(owned_cases());}
"""


WIDTHS = """module typed;
struct Frame<T> { values: Array<T,5>; tag: u8; }
fn add(a: i32, b: i32) -> i32 { return a + b; }
fn step(a: f32,b: f32) -> f32 {return a * b + 0.125;}
fn byte_add(a: u8, b: u8) -> u8 { return a+b; }
fn head<T>(v: Array<T,5>) -> T {return v[0];}
fn exercise() -> i64 {
  let a: Array<i32,5> = [1,2,3,4,5];
  let b = set(a, 1, 7);
  let f = Frame<i32>(b,2);
  assert(f.values[1] == 7);
  assert(a[1] == 2);
  assert(len(a)==5);
  assert(head<i32>(b)==1);
  assert(add(f.values[0],f.values[1]) == 8);
  assert(byte_add(f.tag,2)==4);
  let x: f32 = 16777216.0;
  assert(x + 1.0 == x);
  assert(step(0.5,0.5) == 0.375);
  let empty: Array<u8,0> = [];
  assert(len(empty)==0);
  let v: Array<Array<i32,2>,3> = [[1,2],[3,4],[5,6]];
  assert(v[1][0] == 3);
  let num: i32 = -2147483648;
  assert(i64(num) == -2147483648);
  assert(f64(f32(0.5))==0.5);
  let u = u8(15);
  var score:i32=0;
  for val in b { score = score + val; }
  let many: Array<i32,257> = list(257, fn(i:i64)->i32 {return i32(i);});
  let scalar: Array<f32,3> = [1.5, 2.25, 3.5];
  let flags: Array<u8,2> = [0,255];
  assert(many[256]==256 && scalar[1]==2.25 && flags[1]==255);
  return i64(score) + i64(u);
}
test fn check() -> unit { assert(exercise()==35); }
fn main()->unit !{io} {print(exercise());}
"""


USER_COLLECTIONS = """module mutable_case;
import "std/mutable.nex" as m;
struct Key { id: i32; }
struct Item { title: str; scores: Array<f32,3>; }
fn hash(k: Key) -> i64 {return 7;}
fn equal(x: Key,y: Key) -> bool {return x.id == y.id;}

fn use_owned() -> i64 !{state} {
  let v = m::vector<Item>();
  let other = v;
  let a = Item("first", [1.0,2.0,3.0]);
  let b = Item("second", [4.0,5.0,6.0]);
  m::push_back(v, a);
  m::push_front(other, b);
  assert(m::length(v)==2);
  let saved = m::snapshot(v);
  assert(unwrap(m::put(v, 0, a)));
  assert(!is_ok(m::put(v, 2, a)));
  assert(saved[0] == b);
  assert(unwrap(m::at(other, 0)) == a);
  assert(unwrap(m::pop_back(v)) == a);
  assert(unwrap(m::pop_front(v)) == a);
  assert(!is_ok(m::pop_back(v)));
  let ints = m::vector<i32>();
  var i = 0;
  while i < 64 { m::push_back(ints, i32(i)); i = i + 1; }
  i = 0;
  while i < 45 { assert(unwrap(m::pop_front(ints)) == i32(i)); i = i + 1; }
  i = 64;
  while i < 193 { m::push_back(ints, i32(i)); i = i + 1; }
  let old = m::snapshot(ints);
  m::clear(ints);
  assert(m::length(ints) == 0);
  assert(old[0] == 45 && old[147] == 192);
  assert(error_code(m::at(ints, -1)) == "E_BOUNDS");
  let table = m::table<Key,Item>(hash, equal);
  let alias = table;
  m::map_put(table, Key(1), a);
  m::map_put(table, Key(2), b);
  assert(m::map_length(alias)==2);
  let all = m::entries(alias);
  m::map_put(alias, Key(2), a);
  m::map_remove(alias,Key(1));
  assert(!m::map_has(table,Key(1)));
  assert(unwrap(m::map_get(table,Key(2)))==a);
  assert(len(all)==2 && all[1].value == b);
  let separate = m::table<i64,Item>(fn(i:i64)->i64 {return i;}, fn(x:i64,y:i64)->bool {return x == y;});
  m::map_put(separate, -4, a);
  m::map_put(separate, 7, b);
  m::map_remove(separate, -4);
  assert(unwrap(m::map_get(separate, 7)) == b);
  m::map_remove(separate, 7);
  assert(m::map_length(separate) == 0);
  return len(saved) + m::map_length(table);
}
test fn mutable_collections() -> unit !{state} {assert(use_owned()==3);}
fn main()->unit !{io,state} {print(use_owned());}
"""


SUMS = """module sums;
fn accumulate(v:Array<i32,5>, start:i64, seed:i32) -> i32 {
  var i = start;
  var x = seed;
  while i < len(v) {
    x = x + v[i];
    i = i + 1;
  }
  assert(i >= 5);
  return x;
}
fn all(v:Array<i32,5>, seed:i32) -> i32 {
  var x = seed;
  for item in v {x = x + item;}
  return x;
}
fn plain(v:Array<i32,5>) -> i32 {
  var x:i32 = 0;
  var i = 0;
  while i < 5 {x = x + v[i];i = i + 1;}
  return x;
}
fn exercise() -> i64 {
  let v:Array<i32,5> = [2,-1,4,-3,2];
  assert(accumulate(v, 1, 3) == 5);
  assert(accumulate(v, 5, 3) == 3);
  assert(accumulate(v, 6, 2) == 2);
  assert(plain(v) == 4);
  assert(all(v, 2) == 6);
  assert(all([2147483647,-2147483647,1,-2,2],0)==1);
  assert(all([-2147483648,1,2,-3,0],0)==-2147483648);
  return i64(all(v, 0));
}
fn main()->unit !{io} {print(exercise());}
"""


WIDTH_ERRORS = """module trap_width;
import "std/cli.nex" as cli;
fn overflow() -> u8 { let x:u8=255;return x+1; }
fn underflow() -> i32 { let x:i32=-2147483648;return x-1; }
fn narrow() -> i32 { return i32(2147483648); }
fn large() -> f32 { let x:f32=3.0e38;return x * 2.0; }
fn indexing() -> u8 {let x:Array<u8,1> = [1];return x[1];}
server fn main()->unit !{io} {
  let args = unwrap(cli::args());
  if len(args) > 0 {
    if args[0] == "over" {print(i64(overflow()));}
    if args[0] == "under" {print(i64(underflow()));}
    if args[0] == "cast" {print(i64(narrow()));}
    if args[0] == "float" {print(f64(large()));}
    if args[0] == "bounds" {print(i64(indexing()));}
  }
}
"""


class NumericRelease(harness.ToolchainCase):
    def test_bounded_helper_callers_and_fallback(self):
        source="""module handlers;
import "std/mutable.nex" as m;
import "std/storage.nex" as s;
fn exercise(n:i64)->i64 !{state}{
  let q=m::vector<i64>();
  let t=unwrap(s::int_map(0));
  var i=0;
  while i<n {
    m::push_back(q,i);
    assert(unwrap(s::map_set(t,i,i+1)));
    i=i+1;
  }
  assert(!unwrap(s::map_set(t,0,1)));
  assert(unwrap(s::map_length(t))==n);
  var total=0;
  while i>0 {
    let k=unwrap(m::pop_front(q));
    total=total+unwrap(s::map_get(t,k));
    assert(unwrap(s::map_erase(t,k)));
    i=i-1;
  }
  assert(unwrap(s::map_length(t))==0);
  return total;
}
fn main()->unit !{state,io}{
  print(exercise(3));
  print(exercise(17));
}
"""
        for size in [17, 4096, 8200]:
            self.source(source.replace('exercise(17)',f'exercise({size})'))
            built=self.cli('build','--profile','release',timeout=240)
            ir=Path(built['llvm']).read_text()
            if '@nex_numeric_application_run_at' in ir:
                self.assertEqual('call i64 @nex_small_table_op_at(' in ir,size<=8192)
                self.assertEqual('call ptr @nex_table_workspace_at(' in ir,size==4096)
            self.assertEqual(subprocess.check_output([built['executable']],text=True,timeout=30),
                             f'6\n{size*(size+1)//2}\n')
        self.source(source.replace('  return total;','  return unwrap(s::map_get(t,0));'))
        self.assertIn('E_NOT_FOUND', json.dumps(self.cli('run','--profile','release',ok=False,timeout=240)))
        # Unknown incoming sizes or a condition inside the fill loop must
        # retain checked operations, including an empty-pop diagnostic.
        self.source(source.replace('m::push_back(q,i);','if i>0 {m::push_back(q,i);}'))
        self.assertIn('E_EMPTY', json.dumps(self.cli('run','--profile','release',ok=False,timeout=240)))

    def test_bounded_rings_and_table(self):
        code = """module batch;
import "std/time.nex" as time;
import "std/mutable.nex" as m;
import "std/storage.nex" as s;
struct Row { x:i64; value:i64; }
fn hash(x:i64)->i64{return x;}
fn same(x:i64,y:i64)->bool{return x==y;}
fn main()->unit !{state,io}{
  let a=time::monotonic();
  let q=m::vector<Row>();
  let d=unwrap(s::deque(3));
  let table=m::table<i64,Row>(hash,same);
  var batch=0;
  var acc=0;
  while batch<7 {
    var j=0;
    while j<13 {
      m::push_back(q,Row(batch,j));
      assert(unwrap(s::push_back(d,j)));
      j=j+1;
    }
    while m::length(q)>0 {
      let item=unwrap(m::pop_front(q));
      let key=unwrap(s::pop_front(d));
      assert(item.x==batch);
      assert(item.value==key);
      m::map_put(table,key,item);
      acc=acc+key;
    }
    batch=batch+1;
  }
  assert(m::map_length(table)==13);
  m::map_put(table,-1,Row(-1,7));
  m::map_remove(table,0);
  m::map_remove(table,0);
  assert(!m::map_has(table,0));
  assert(unwrap(m::map_get(table,-1)).value==7);
  assert(unwrap(m::map_get(table,12)).x==6);
  assert(m::map_length(table)==13);
  let b=time::monotonic();
  assert(unwrap(time::elapsed(a,b))>=0);
  print(acc);
}
"""
        self.source(code)
        self.assertEqual(self.cli('eval')['stdout'], '546\n')
        built = self.cli('build', '--profile', 'release', timeout=240)
        self.assertEqual(subprocess.check_output([built['executable']], text=True), '546\n')
        ir = Path(built['llvm']).read_text()
        if '@nex_numeric_application_run_at' in ir:
            self.assertIn('call i64 @nex_small_table_op_at(', ir)
            self.assertIn('call i64 @nex_elapsed_unwrap_at(', ir)
            self.assertNotIn('call ptr @nex_local_init_at(', ir)
            self.assertNotIn('call ptr @nex_storage_init_at(', ir)
        for change, code_name in [('print(unwrap(m::map_get(table,0)).x);','E_NOT_FOUND'),
                                  ('print(unwrap(m::pop_front(q)).x);','E_EMPTY')]:
            self.source(code.replace('print(acc);',change))
            self.assertIn(code_name, json.dumps(self.cli('run','--profile','release',ok=False,timeout=240)))

    def test_whole_sum_and_partial_ranges(self):
        # Prefix and suffix reads must not reuse totals for the whole array.
        self.source(SUMS.replace('fn exercise()', '''fn prefix(v:Array<i32,5>) -> i32 {
  var x:i32=1;
  var i=0;
  while i<3 {x=x+v[i];i=i+1;}
  return x;
}
fn exercise()''').replace('assert(plain(v) == 4);','''assert(plain(v)==4);
  assert(prefix(v)==6);
  assert(accumulate(v,0,-8)==-4);
  assert(accumulate([-2147483647,2147483647,1,2,3],0,-1)==5);
  assert(accumulate([0,0,0,0,0],0,2147483647)==2147483647);'''))
        self.assertEqual(self.cli('eval')['stdout'],'4\n')
        built = self.cli('build','--profile','release',timeout=240)
        self.assertEqual(subprocess.check_output([built['executable']],text=True),'4\n')
        ir=Path(built['llvm']).read_text()
        if '@nex_numeric_application_run_at' in ir:
            self.assertIn('call i64 @nex_fixed_sum_full_at(',ir)

    @unittest.skipUnless(platform.system() == 'Darwin' or os.getenv('NEX_TEST_MAPPING_ROOT'),
                         'set NEX_TEST_MAPPING_ROOT to a read-only fixture with a true file')
    def test_scoped_mapping_and_escaping_slice(self):
        code="""module windows;
import "std/mapped.nex" as m;
server fn sample()->i64 !{fs}{
  let a=unwrap(m::region("true",0,20));
  let b=unwrap(m::region("true",1,21));
  let original=unwrap(m::region("true",2,22));
  let tail=slice(original,0,3);
  assert(a[2]==tail[0]);
  assert(b[2]==tail[1]);
  return a[3]+b[4];
}
server fn main()->unit !{fs,io}{
  var i=0;
  var n=0;
  while i<257 {n=n+sample();i=i+1;}
  print(n);
}
"""
        root=Path(os.getenv('NEX_TEST_MAPPING_ROOT','/usr/bin')).resolve()
        env={'NEX_FILES_ROOT':str(root)}
        self.source(code)
        raw=(root/'true').read_bytes()
        built=self.cli('build','--profile','release',timeout=240)
        ir=Path(built['llvm']).read_text()
        if '@nex_numeric_application_run_at' in ir:
            self.assertEqual(ir.count('call ptr @nex_map_window_at('),2)
            self.assertIn('call ptr @nex_map_literal_at(',ir)
        got=subprocess.check_output([built['executable']],env={**os.environ,**env},text=True,timeout=30)
        self.assertEqual(int(got),257*(raw[3]+raw[5]))
        for replacement, error in [('a[20]+b[4]', 'E_BOUNDS'), ('a[-1]+b[4]', 'E_BOUNDS')]:
            self.source(code.replace('a[3]+b[4]',replacement))
            self.assertIn(error,json.dumps(self.cli('run','--profile','release',env=env,ok=False,timeout=240)))

    def test_same_reduction_with_real_state(self):
        for setup in ('', 'let c=cell_new(7);assert(cell_read(c)==7);',
                      'let q=m::vector<i64>();m::push_back(q,4);assert(unwrap(m::pop_front(q))==4);'):
            text = SUMS.replace('module sums;', 'module sums; import "std/mutable.nex" as m;'
                                if 'm::' in setup else 'module sums;')
            self.source(text.replace('!{io} {print', '!{io,state} {' + setup + 'print'))
            self.assertEqual(self.cli('eval')['stdout'], '4\n')
            built = self.cli('build', '--profile', 'release', timeout=240)
            ir = Path(built['llvm']).read_text()
            if platform.machine().lower() in ('arm64', 'aarch64', 'x86_64', 'amd64'):
                self.assertGreaterEqual(ir.count('call i64 @nex_fixed_sum_safe_at('), 3)
            self.assertEqual(subprocess.check_output([built['executable']], text=True, timeout=30), '4\n')

    def test_proved_bounds_and_checked_fallback(self):
        self.source("""module ranges;
import "std/cli.nex" as cli;
fn wrap(n:i64)->u8 {
  var x:u8=3;
  var i=0;
  while i<n {x=x+7;if x>=241{x=x-241;}i=i+1;}
  return x;
}
fn bounded32(n:i64)->i32 {
  var x:i32=1;
  var i=0;
  while i<n {x=x+17;if x>=103{x=x-103;}i=i+1;}
  return x;
}
fn unsafe_step(n:i64)->u8 {
  var x:u8=3;
  var i=0;
  while i<n {x=x+9;if x>=250{x=x-250;}i=i+1;}
  return x;
}
fn dependent(n:i64)->i32{
  var x:i32=0;
  var step:i32=1;
  var i=0;
  while i<n {x=x+step;if x>=100{x=x-100;}step=2147483647;i=i+1;}
  return x;
}
fn decay(x:f32,n:i64)->f32 {
  var v=x;
  var i=0;
  while i<n {v=v*0.75+0.125;i=i+1;}
  return v;
}
fn byte_sum(data:bytes)->i64 {
  var total=0;
  var i=0;
  while i<2 {total=total+data[i]+data[i+1];i=i+1;}
  return total;
}
fn byte_overflow(data:bytes)->i64 {
  var total=9223372036854775806;
  var i=0;
  while i<2 {total=total+data[i];i=i+1;}
  return total;
}
fn high(x:f32)->f32 {return x+2.0e31;}
fn scale(x:f32)->f32 {return x/0.5;}
fn bounded(data:Array<u8,3>)->i64 {
  var i=0;
  var s=0;
  while i<3 {s=s+i64(data[i])*2;i=i+1;}
  return s;
}
server fn main()->unit !{io,state}{
  let args=unwrap(cli::args());
  if len(args)>0 {
    if args[0]=="step"{print(i64(unsafe_step(80)));}
    if args[0]=="dependent"{print(i64(dependent(2)));}
    if args[0]=="high"{print(f64(high(3.4028234663852886e38)));}
    if args[0]=="scale"{print(f64(scale(3.0e38)));}
    if args[0]=="byte"{print(byte_overflow(unwrap(bytes([1,1]))));}
  }
  assert(bounded32(0)==1 && bounded32(100)==53);
  assert(decay(0.5,100)==0.5);
  assert(byte_sum(unwrap(bytes([0,255,4])))==514);
  print(i64(wrap(100)));print(bounded([1,2,3]));
}
""")
        self.assertEqual(self.cli('eval')['stdout'], '221\n12\n')
        built = self.cli('build', '--profile', 'release', timeout=240)
        ir = Path(built['llvm']).read_text()
        if '@nex_numeric_application_run_at' in ir:
            for name, forbidden in [('wrap', 'with.overflow.i8'), ('bounded(', 'nex_collection_get_i64'),
                                    ('decay', 'nex_f64_add_at'), ('decay', 'nex_f64_mul_at'),
                                    ('byte_sum', 'with.overflow.i64')]:
                blocks = [f for f in re.findall(r'^define .*?^}', ir, re.M | re.S)
                          if name in f.splitlines()[0]]
                self.assertEqual(len(blocks), 1, name)
                self.assertNotIn(forbidden, blocks[0])
            self.assertIn('with.overflow.i8', ir)
            for name, flag, ty in [('bounded32', 'nsw', 'i32'), ('wrap', 'nuw', 'i8')]:
                body = next(f for f in re.findall(r'^define .*?^}', ir, re.M | re.S)
                            if name + '(' in f.splitlines()[0])
                for op in ('add', 'sub'):
                    self.assertIn(f'{op} {flag} {ty}', body)
            self.assertIn('with.overflow.i32', ir)
        app = built['executable']
        self.assertEqual(subprocess.check_output([app], text=True, timeout=30), '221\n12\n')
        for switch in ['high', 'scale']:
            child = subprocess.run([app, switch], capture_output=True, text=True, timeout=30)
            self.assertNotEqual(child.returncode, 0)
            self.assertIn('E_FLOAT_RANGE', child.stderr)
        for switch in ['step', 'dependent', 'byte']:
            child = subprocess.run([app, switch], capture_output=True, text=True, timeout=30)
            self.assertNotEqual(child.returncode, 0)
            self.assertIn('E_OVERFLOW', child.stderr)

    def test_ring_wrap_storage_and_immutable_views(self):
        self.source("""module fastpaths;
import "std/mutable.nex" as m;
import "std/storage.nex" as s;
import "std/dense.nex" as d;
import "std/cli.nex" as cli;
struct Pair { x:i64; y:u8; }
fn hash(k:i64)->i64{return k;}
fn eq(a:i64,b:i64)->bool{return a==b;}
fn peek(data:bytes, index:i64)->i64{return data[index];}
fn test_rows()->unit !{state}{
  let a=m::vector<Pair>();
  let b=m::vector<Pair>();
  var i=0;
  while i<40 {
    m::push_front(a, Pair(i,7));
    m::push_back(b, Pair(i,9));
    i=i+1;
  }
  cell_collect();
  i=0;
  while i<23 {
    assert(unwrap(m::pop_back(a)).x==i);
    assert(unwrap(m::pop_front(b)).x==i);
    i=i+1;
  }
  while i<100 {
    m::push_back(a, Pair(i,1));
    m::push_front(b, Pair(i,2));
    i=i+1;
  }
  assert(m::length(a)==94 && m::length(b)==94);
  assert(unwrap(m::at(a,0)).x==39 && unwrap(m::at(b,0)).x==99);
  assert(unwrap(m::at(a,17)).x==23 && unwrap(m::at(b,77)).x==23);
  assert(unwrap(m::put(a,17,Pair(42,5))));
  let saved=unwrap(m::at(a,17));
  m::clear(a);
  assert(saved.x==42 && saved.y==5 && !is_ok(m::pop_front(a)));
  let t=m::table<i64,Pair>(hash,eq);
  m::map_put(t,0,Pair(10,1));
  m::map_put(t,13,Pair(20,2));
  m::map_remove(t,0);
  cell_collect();
  assert(unwrap(m::map_get(t,13)).x==20);
  m::map_put(t,13,Pair(30,3));
  assert(m::map_length(t)==1 && !m::map_has(t,0));
  assert(unwrap(m::map_get(t,13)).x==30);
  m::map_remove(t,13);
  m::map_remove(t,13);
  assert(m::map_length(t)==0);
  m::map_put(t,0,Pair(40,4));
  assert(unwrap(m::map_get(t,0)).x==40);
}
fn test_packed()->unit !{state}{
  let q=unwrap(s::deque(3));
  assert(unwrap(s::push_back(q,10)));
  assert(unwrap(s::push_back(q,20)));
  assert(unwrap(s::pop_front(q))==10);
  assert(unwrap(s::push_back(q,30)));
  assert(unwrap(s::push_back(q,40)));
  assert(unwrap(s::push_front(q,0)));
  assert(unwrap(s::pop_back(q))==40 && unwrap(s::pop_front(q))==0);
  assert(unwrap(s::front(q))==20 && unwrap(s::back(q))==30);
  assert(unwrap(s::deque_reset(q)));
  assert(!is_ok(s::pop_back(q)));
  let shared_q=unwrap(s::deque(0));
  let alias=shared_q;
  assert(unwrap(s::deque_close(alias)));
  assert(error_code(s::push_back(shared_q,42))=="E_BUFFER_CLOSED");
  let t=unwrap(s::int_map(1));
  var i=0;
  while i<200 {
    assert(unwrap(s::map_set(t,i,i)));
    assert(!unwrap(s::map_set(t,i,i+1)));
    assert(unwrap(s::map_get(t,i))==i+1);
    assert(unwrap(s::map_erase(t,i)));
    assert(!unwrap(s::map_has(t,i)));
    i=i+1;
  }
  while i>0 {i=i-1;assert(unwrap(s::map_set(t,i-100,i)));}
  assert(unwrap(s::map_set(t,-9223372036854775808,17)));
  assert(unwrap(s::map_get(t,-9223372036854775808))==17);
  assert(unwrap(s::map_length(t))==201);
  assert(unwrap(s::map_reset(t)));
  assert(!unwrap(s::map_erase(t,8)) && !is_ok(s::map_get(t,8)));
}
fn test_views()->unit{
  let start=unwrap(d::pack_f32([1.0,2.0,3.0]));
  var out=unwrap(d::affine_f32(start,2.0,1.0));
  let keep=slice(out.data,0,4);
  out=unwrap(d::affine_f32(out,2.0,1.0));
  let keep2=out;
  let saved_bytes=out.data;
  var i=0;
  while i<10 {out=unwrap(d::affine_f32(out,1.0,1.0));i=i+1;}
  assert(keep==unwrap(d::pack_f32([3.0])).data);
  assert(unwrap(d::f32_at(keep2,0))==7.0);
  assert(saved_bytes==unwrap(d::pack_f32([7.0,11.0,15.0])).data);
  assert(unwrap(d::f32_at(out,0))==17.0);
  assert(unwrap(d::f32_at(start,0))==1.0);
  let bytes0=unwrap(bytes([0,13,42,255]));
  let view=slice(bytes0,1,3);
  assert(view[1]==42 && peek(view,2)==255 && view[0]==13);
}
server fn main()->unit !{state,io}{
  let args=unwrap(cli::args());
  if len(args)>0 {
    if args[0]=="capacity" {
      let bad=unwrap(s::deque(-1));
      print(unwrap(s::deque_length(bad)));
    }
    if args[0]=="empty" {print(peek(unwrap(bytes([])),0));}
    if args[0]=="negative" {print(peek(unwrap(bytes([2])),-1));}
    if args[0]=="float" {
      let a=unwrap(d::pack_f32([3.0e38]));
      let b=unwrap(d::affine_f32(a,2.0,0.0));
      print(len(b.data));
    }
  }
  test_rows();test_packed();test_views();print("PASS");
}
""")
        self.assertEqual(self.cli('eval')['stdout'], 'PASS\n')
        built = self.cli('build', '--profile', 'release', timeout=300)
        app = built['executable']
        self.assertEqual(subprocess.check_output([app], text=True, timeout=30), 'PASS\n')
        ir = Path(built['llvm']).read_text()
        if '@nex_numeric_application_run_at' in ir:
            self.assertIn('call ptr @nex_bytes_view_at(', ir)
            self.assertIn('call ptr @nex_dense_affine_unwrap_at(', ir)
            self.assertIn('call i64 @nex_storage_fast_at(', ir)
            self.assertIn('call ptr @nex_storage_init_at(', ir)
            self.assertEqual(ir.count('call ptr @nex_storage_view_at('), 3)
        for switch, code in [('empty','E_BOUNDS'),('negative','E_BOUNDS'),('float','E_FLOAT_RANGE'),
                             ('capacity','E_BUFFER_LIMIT')]:
            child = subprocess.run([app,switch], capture_output=True, text=True, timeout=30)
            self.assertNotEqual(child.returncode, 0)
            self.assertIn(code, child.stderr)

    def test_local_records_and_borrowed_storage(self):
        source = """module private_rows;
import "std/mutable.nex" as m;
import "std/storage.nex" as s;
import "std/cli.nex" as cli;
struct Row {id:i64;rate:f64;active:bool;}
struct Key {id:i64;}
fn hash(k:Key)->i64{return k.id;}
fn equal(a:Key,b:Key)->bool{return a.id==b.id;}
fn collisions(k:Key)->i64{return 1;}
fn exercise()->i64 !{state}{
  let q=m::vector<Row>();
  let table=m::table<Key,Row>(hash,equal);
  let other=m::table<Key,Row>(collisions,equal);
  var i=0;
  while i<100 {
    let row=Row(i,1.5,i==0);
    m::push_back(q,row);
    m::map_put(table,Key(i-50),row);
    i=i+1;
  }
  cell_collect();
  assert(m::length(q)==100);
  assert(!is_ok(m::put(q,-1,Row(0,2.0,false))));
  assert(!is_ok(m::at(q,100)));
  assert(unwrap(m::put(q,99,Row(100,4.5,true))));
  assert(unwrap(m::pop_back(q)).id==100);
  let front=unwrap(m::pop_front(q));
  assert(front.active && front.rate==1.5);
  m::push_front(q,front);
  m::map_put(table,Key(-50),Row(88,3.5,true));
  assert(m::map_length(table)==100 && unwrap(m::map_get(table,Key(-50))).id==88);
  i=0;
  while i<100 {
    let k=Key(i-50);
    assert(m::map_has(table,k));
    m::map_remove(table,k);
    m::map_remove(table,k);
    assert(!is_ok(m::map_get(table,k)));
    m::map_put(table,Key(i+200),Row(i,0.5,false));
    i=i+1;
  }
  assert(unwrap(m::map_get(table,Key(277))).id==77);
  assert(unwrap(m::at(q,0)).active);
  m::clear(q);
  assert(!is_ok(m::pop_front(q)));
  m::push_front(q,Row(2,0.5,true));
  m::map_put(other,Key(1),Row(3,3.0,true));
  m::map_put(other,Key(2),Row(4,1.0,false));
  m::map_remove(other,Key(1));
  let live=m::vector<i64>();
  let alias=live;
  m::push_back(live,1);
  let frozen=m::snapshot(alias);
  assert(unwrap(m::put(alias,0,2)));
  assert(frozen[0]==1 && unwrap(m::at(live,0))==2);
  let packed=unwrap(s::deque(2));
  assert(unwrap(s::push_front(packed,6)));
  cell_collect();
  return unwrap(s::pop_back(packed))+unwrap(m::map_get(other,Key(2))).id+unwrap(m::at(q,0)).id;
}
server fn main()->unit !{io,state}{
  let args=unwrap(cli::args());
  if len(args)>0 {
    if args[0]=="q" {let q=m::vector<i64>();print(unwrap(m::pop_back(q)));}
    if args[0]=="storage" {let d=unwrap(s::deque(1));print(unwrap(s::pop_front(d)));}
    if args[0]=="key" {let a=m::table<Key,i64>(hash,equal);print(unwrap(m::map_get(a,Key(0))));}
  }
  print(exercise());
}
"""
        self.source(source)
        self.assertEqual(self.cli('eval')['stdout'], '12\n')
        build = self.cli('build', '--profile', 'release', timeout=240)
        ir = Path(build['llvm']).read_text()
        if '@nex_numeric_application_run_at' in ir:
            self.assertEqual(ir.count('call ptr @nex_local_rows_at('), 4)
            self.assertIn('call ptr @nex_storage_view_at(', ir)
            self.assertIn('call ptr @nex_local_init_at(', ir)
        self.assertEqual(subprocess.check_output([build['executable']], text=True, timeout=30), '12\n')
        for key, code in [('q', 'E_EMPTY'), ('storage', 'E_EMPTY'), ('key', 'E_NOT_FOUND')]:
            child = subprocess.run([build['executable'], key], capture_output=True, text=True, timeout=30)
            self.assertNotEqual(child.returncode, 0)
            self.assertIn('E_RESULT', child.stderr)
            self.assertIn(code, child.stderr)
        self.source(source.replace('return k.id;', 'return 0;'))
        rebuilt = self.cli('build', '--profile', 'release', timeout=240)
        if '@nex_numeric_application_run_at' in ir:
            self.assertEqual(Path(rebuilt['llvm']).read_text().count('call ptr @nex_local_rows_at('), 2)
        self.assertEqual(subprocess.check_output([rebuilt['executable']], text=True, timeout=30), '12\n')

    def test_sum_preserves_intermediate_failures(self):
        self.source(SUMS)
        self.assertEqual(self.cli('eval')['stdout'], '4\n')
        out = self.root / ('sums' + ('.exe' if os.name == 'nt' else ''))
        built = self.cli('build', '--profile', 'release', '-o', out, timeout=240)
        ir = Path(built['llvm']).read_text()
        if '@nex_numeric_application_run_at' in ir:
            self.assertGreaterEqual(ir.count('call i64 @nex_fixed_sum_safe_at('), 3)
        self.assertEqual(subprocess.check_output([out], text=True, timeout=30).strip(), '4')
        for failure, code in [
            ('all([2147483647,1,-1,0,0],0)', 'E_OVERFLOW'),
            ('plain([-2147483648,-1,1,0,0])', 'E_OVERFLOW'),
            ('accumulate([0,1,-1,2,-2],1,2147483647)', 'E_OVERFLOW'),
            ('accumulate([1,2,3,4,5],-1,0)', 'E_BOUNDS'),
        ]:
            self.source(SUMS.replace('print(exercise())', 'print(' + failure + ')'))
            for args in [('eval',), ('run','--profile','release')]:
                self.assertIn(code, json.dumps(self.cli(*args, ok=False, timeout=240)))

    def test_fixed_widths_and_owned_records(self):
        for source, expected in [(WIDTHS, '35\n'), (USER_COLLECTIONS, '3\n')]:
            self.source(source)
            self.assertEqual(self.cli('eval')['stdout'], expected)
            for profile in ('debug', 'release'):
                self.assertEqual(self.cli('run', '--profile', profile, timeout=240)['stdout'], expected)

    def test_fixed_rejections(self):
        for invalid in [
            'let a: Array<u8,3> = [0,1];',
            'let a: Array<i32,1> = list(2,fn(i:i64)->i32{return i32(i);});',
            'let a: Array<i64,1> = [0]; let b = push(a,2);',
            'let a: Array<i64,1> = [0]; let b = a + a;',
            'let a: Array<i64,1> = [0]; let b: Array<i64,2> = a;',
            'let a: i32 = 2147483648;', 'let a: u8 = 256;', 'let a: u8 = -1;',
            'let a: f32 = 1.0e100;', 'let a: u8 = 5; let b: i32 = a;',
            'let a: i32 = 1; let b: u8 = 2; let c = a + b;',
            'let a: f32 = 1.0; let b = encode_json(a);',
            'let a: Array<i64,1> = [1]; let b = encode_json(a);',
            'let a: list<i64> = []; let b = mutable_append(cell_new(a), 3);',
        ]:
            with self.subTest(invalid=invalid):
                self.source('module wrong; fn main() -> unit !{state} {' + invalid + '}')
                self.assertFalse(self.cli('check', ok=False)['ok'])

    def test_checked_width_failures(self):
        self.source(WIDTH_ERRORS)
        out = self.root / ('checked' + ('.exe' if os.name == 'nt' else ''))
        self.cli('build', '--profile', 'release', '-o', out, timeout=240)
        for switch, code in [('over', 'E_OVERFLOW'), ('under', 'E_OVERFLOW'),
                             ('cast', 'E_OVERFLOW'), ('float', 'E_FLOAT_RANGE'),
                             ('bounds', 'E_BOUNDS')]:
            err = subprocess.run([out, switch], cwd=self.root, capture_output=True, text=True, timeout=30)
            self.assertNotEqual(err.returncode, 0)
            self.assertIn(code, err.stderr)
            self.source(WIDTH_ERRORS.replace('let args = unwrap(cli::args());', f'let args = ["{switch}"];'))
            self.assertIn(code, json.dumps(self.cli('eval', ok=False)))

    def test_owned_storage_and_ranges(self):
        self.source(STORAGE)
        self.assertEqual(self.cli('eval')['stdout'], '47\n')
        self.assertEqual(self.cli('run','--profile','release',timeout=240)['stdout'], '47\n')
        for wrong in [
            STORAGE.replace('s::push_f32(f, 1.5)', 's::push_u8(f, 1)'),
            STORAGE.replace('fn owned_cases() -> i64 !{state}', 'fn owned_cases() -> i64'),
            'module invalid; fn main() -> unit !{state} { discard: storage_open(cell_new(0), 1, 2); }',
        ]:
            self.source(wrong)
            self.assertFalse(self.cli('check', ok=False)['ok'])

    def test_dense_elements_views_kernels_and_diagnostics(self):
        self.source(DENSE)
        self.assertEqual(self.cli('eval')['stdout'], '13\n')
        for profile in ('debug', 'release'):
            self.assertEqual(self.cli('run', '--profile', profile, timeout=240)['stdout'], '13\n')
        self.source(DENSE.replace('d::top_k_f32(scores,2)', 'd::top_k_f32(raw,2)'))
        self.assertFalse(self.cli('check', ok=False)['ok'])
        self.source('module invalid; fn main()->unit { discard: dense_pack_i32([1]); }')
        self.assertFalse(self.cli('check', ok=False)['ok'])

    def test_counted_recurrences_and_unproven_seed(self):
        self.source("""module counters;
fn cycle(a:i32,start:i64,end:i64)->i32 {
  var x=a;
  var i=start;
  while i<end {x=x+13;if x>=97{x=x-97;}i=i+1;}
  assert(i==start || i==end);
  return x;
}
fn smooth(a:f32,n:i64)->f32 {
  var x=a;
  var i=0;
  while i<n {x=x*0.99997+0.000012;i=i+1;}
  return x;
}
fn verify()->unit {
  assert(cycle(-22,0,1)==-9);
  assert(cycle(240,1,2)==156);
  assert(cycle(94,5,5)==94);
  assert(cycle(94,5,3)==94);
  assert(cycle(94,-30,981)==CALC);
  assert(smooth(0.375,7001)==smooth(smooth(0.375,357),6644));
}
test fn compare()->unit { verify(); }
fn main()->unit !{io} {
  verify();
  print("PASS");
}
""".replace("CALC",str((94+1011*13)%97)))
        self.cli('test', '--profile', 'release', timeout=240)
        data = self.cli('build', '--profile', 'release', timeout=240)
        app = subprocess.run([data['executable']], capture_output=True, text=True, timeout=30)
        self.assertEqual((app.returncode,app.stdout.strip()), (0,'PASS'), app.stderr)
        ir = Path(data['llvm']).read_text()
        self.assertIn('call double @nex_f32_recurrence_at(',ir)
        self.assertIn('urem i64',ir)

    def test_mixed_numeric_calls_and_task_resume(self):
        self.source("""module vision;
import "std/nms.nex" as nms;
fn score(a:f64,b:f64)->f64 {return (a*b+1.0)/2.0;}
fn folded(v:Array<i32,4>)->i32 {
  var i=0;
  var total:i32=0;
  while i<4 {total=total+v[i];i=i+1;}
  return total;
}
fn wrap(n:i64)->u8 {
  var x:u8=3;
  var i=0;
  while i<n {x=x+7;if x>=241{x=x-241;}i=i+1;}
  return x;
}
fn main()->unit !{task,io,throw} {
  let result_ids = with_tasks(1,fn(scope:task_scope)->list<i64> !{task}{
    assert(folded([1,2,3,4])==10);
    assert(wrap(100)==221);
    let a=nms::Candidate(7,score(0.4,2.0),[0.0,0.0,3.0,1.0]);
    let b=nms::Candidate(9,0.8,[1.0,0.0,4.0,1.0]);
    return nms::select([b,a],0.5);
  });
  assert(result_ids==[7]);
  print("PASS");
}
""")
        data = self.cli('build', '--profile', 'release', timeout=420)
        app = subprocess.run([data['executable']], capture_output=True, text=True, timeout=30)
        self.assertEqual((app.returncode, app.stdout.strip()), (0, 'PASS'), app.stderr)
        ir = Path(data['llvm']).read_text()
        self.assertIn('call ptr @nex_numeric_nms_at(', ir)
        self.assertIn('call i64 @nex_owned_numeric_at(', ir)
        self.assertIn('fmul double', ir)
        self.assertIn('call void @nex_poll_at(', ir)
        for name in ['folded', 'wrap']:
            step = next(body for body in re.findall(r'^define .*?^}', ir, re.M | re.S)
                        if name+'__task_step(' in body.splitlines()[0])
            self.assertRegex(step, r'call i64 @nex_\w+_'+name+r'\(')
        self.assertIn('call i64 @nex_loop_limit_at(', ir)
        self.assertIn('call i64 @nex_reduction_limit_at(', ir)
        limited = subprocess.run([data['executable'], '--nex-task-steps', '64'],
                                 capture_output=True, text=True, timeout=30)
        self.assertNotEqual(limited.returncode, 0)
        self.assertIn('E_LIMIT', limited.stderr)
        self.assertNotIn('call i64 @nex_numeric_application_run_at(', ir)

    def test_count_reduction_and_nonunit_step(self):
        self.source(REDUCTION)
        self.cli('test', '--profile', 'release', timeout=240)
        out = self.root / ('counts.exe' if os.name == 'nt' else 'counts')
        build = self.cli('build', '--profile', 'release', '-o', out, timeout=240)
        result = subprocess.run([out], cwd=self.root, capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), '239')
        ir = Path(build['llvm']).read_text()
        if '@nex_numeric_application_run_at' in ir:
            for name in ('above', 'below', 'ordinary'):
                fn = re.search(r'define i64 @[^ (]*_' + name + r'\(.*?\n}', ir, re.S)
                self.assertIsNotNone(fn)
                self.assertEqual('@nex_numeric_rows_at' in fn[0], name != 'ordinary')

    def test_nms_release_matches_portable_source_and_diagnostics(self):
        self.source(NMS)
        self.cli('test', '--profile', 'release', timeout=240)
        observations = {}
        for profile in ('debug', 'release'):
            out = self.root / ('vision-' + profile + ('.exe' if os.name == 'nt' else ''))
            result = self.cli('build', '--profile', profile, '-o', out, timeout=240)
            ir = Path(result['llvm']).read_text()
            fast = '@nex_numeric_application_run_at' in ir
            self.assertEqual('call ptr @nex_numeric_nms_at(' in ir, fast)
            run = subprocess.run([out], cwd=self.root, capture_output=True, text=True, timeout=30)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout), ['9', '-3', '22'])
            for switch, code in [('short', 'E_BOUNDS'), ('range', 'E_FLOAT_RANGE'),
                                 ('width', 'E_FLOAT_RANGE')]:
                error = subprocess.run([out, switch], cwd=self.root, capture_output=True,
                                       text=True, timeout=30)
                self.assertNotEqual(error.returncode, 0)
                trap = next(json.loads(row.split(' ', 1)[1]) for row in error.stderr.splitlines()
                            if row.startswith('NEX_NATIVE_TRAP '))
                if code == 'E_FLOAT_RANGE':
                    # round_f32 returns an error result. unwrap traps with
                    # E_RESULT and preserves the original numeric error.
                    self.assertEqual(trap['code'], 'E_RESULT')
                    self.assertTrue(trap['message'].startswith(code + ':'))
                else:
                    self.assertEqual(trap['code'], code)
                site = trap['reported_line'], trap['source']['operation_site']
                self.assertEqual(observations.setdefault(switch, site), site)
        self.assertNotEqual(observations['range'], observations['width'])

    def test_paired_float_operations_and_first_failing_site(self):
        self.source(PAIRED)
        self.cli('test', '--profile', 'release', timeout=240)
        out = self.root / ('paired.exe' if os.name == 'nt' else 'paired')
        build = self.cli('build', '--profile', 'release', '-o', out, timeout=240)
        ir = Path(build['llvm']).read_text()
        if '@nex_numeric_application_run_at' in ir:
            for op in ('fdiv', 'fmul', 'fsub'):
                self.assertIn(f'{op} <2 x double>', ir)
            dependent = re.search(r'define double @[^ (]*_dependent\(.*?\n}', ir, re.S)
            self.assertIsNotNone(dependent)
            self.assertNotIn('fadd <2 x double>', dependent[0])

        def run(*args):
            return subprocess.run([out, *args], cwd=self.root, capture_output=True,
                                  text=True, timeout=30)

        result = run()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), '17')
        for switch, code, lane in [('first', 'E_DIV_ZERO', 'x'), ('second', 'E_FLOAT', 'y'),
                                   ('overflow', 'E_FLOAT', 'x'), ('nan', 'E_DIV_ZERO', 'y')]:
            failed = run(switch)
            self.assertNotEqual(failed.returncode, 0, switch)
            trap = next(json.loads(line.split(' ', 1)[1]) for line in failed.stderr.splitlines()
                        if line.startswith('NEX_NATIVE_TRAP '))
            line = PAIRED.splitlines().index(f'  let {lane} = a.{lane} / b.{lane};') + 1
            self.assertEqual((trap['code'], trap['reported_line']), (code, line), switch)

    def test_record_destination_escape_and_abi_invalidation(self):
        self.source(RECORDS)
        out = self.root / ('rows.exe' if os.name == 'nt' else 'rows')

        def build():
            build = self.cli('build', '--profile', 'release', '-o', out, timeout=240)
            return Path(build['llvm']).read_text()

        def run(*args):
            return subprocess.run([out, *args], cwd=self.root, capture_output=True,
                                  text=True, timeout=30)

        self.cli('test', '--profile', 'release', timeout=240)
        ir = build()
        result = run()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), '2')
        if '@nex_numeric_application_run_at' in ir:
            producer = re.search(r'define void @[^ (]*_to_sample\(.*?\n}', ir, re.S)
            self.assertIsNotNone(producer)
            self.assertIn('sret([4 x i64])', producer[0])
            self.assertNotIn('@nex_record_new_at', producer[0])
            loop = re.search(r'define i64 @[^ (]*_count_keys\(.*?\n}', ir, re.S)
            self.assertIsNotNone(loop)
            self.assertIn('@nex_numeric_append_words_at', loop[0])
            self.assertIn('@nex_numeric_item_at', loop[0])
            self.assertIn('@nex_numeric_view_subscript_at', producer[0])
            changed = re.search(r'define i64 @[^ (]*_replace_while_reading\(.*?\n}', ir, re.S)
            self.assertIsNotNone(changed)
            self.assertNotIn('@nex_numeric_item_at', changed[0])
            self.assertNotIn('@nex_record_new_at', loop[0])
            self.assertNotIn('@nex_numeric_pack_at', loop[0])
            copier = re.search(r'define i1 @[^ (]*_copy_unique\(.*?\n}', ir, re.S)
            self.assertIsNotNone(copier)
            self.assertIn('@nex_numeric_rows_at', copier[0])
            self.assertIn('@nex_numeric_append_words_at', copier[0])
            self.assertNotIn('@nex_collection_get_heap_at', copier[0])
        for switch, code in [('short', 'E_BOUNDS'), ('first', 'E_FLOAT_RANGE')]:
            error = run(switch)
            self.assertNotEqual(error.returncode, 0)
            self.assertIn(code, error.stderr)
        # One return now escapes through a boxed local. Neither caller has
        # changed, so a stale native-unit cache would use the wrong ABI.
        self.source(RECORDS.replace('return Sample(r.id, x > 0.0, x, y);',
                                    'let v = Sample(r.id, x > 0.0, x, y); return v;'))
        updated = build()
        self.assertNotRegex(updated, r'define void @[^ (]*_to_sample\(')
        result = run()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), '2')

    def test_dense_rows_aliases_and_rebuilt_comparator(self):
        self.source(COLLECTIONS)
        out = self.root / ('readings.exe' if os.name == 'nt' else 'readings')

        def build():
            return self.cli('build', '--profile', 'release', '-o', out, timeout=240)

        def run(*args):
            return subprocess.run([out, *args], cwd=self.root, capture_output=True,
                                  text=True, timeout=30)

        self.cli('test', '--profile', 'release', timeout=240)
        ir_path = Path(build()['llvm'])
        ir = ir_path.read_text()
        result = run()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), '-2')
        for switch in ('negative', 'past', 'array_past', 'empty', 'large'):
            failure = run(switch)
            self.assertNotEqual(failure.returncode, 0, switch)
            self.assertIn('E_FLOAT_RANGE' if switch == 'large' else 'E_BOUNDS', failure.stderr)
        if '@nex_numeric_application_run_at' in ir:
            for op in ('rows', 'sort', 'append', 'array'):
                self.assertRegex(ir, rf'(call|invoke) (ptr|void) @nex_numeric_{op}_at')
            self.assertIn('fptrunc double', ir)
            # Linked IR precedes optimisation. The caller's compilation unit
            # receives the body that the machine-code pass will inline.
            units = (ir_path.parent / 'units').glob('*/program.ll')
            self.assertTrue(any('alwaysinline' in body and re.search(
                r'define available_externally double @[^ (]*_distance\(', body)
                for body in (unit.read_text() for unit in units)))
        # A new escaping read in the callee must invalidate the unchanged
        # packed_series caller. Also change the sort comparator in isolation.
        self.source(COLLECTIONS.replace('a.id < b.id', 'a.id > b.id').replace(
            'let rows = input;', 'let rows = input; let copy = rows; assert(copy == rows);'))
        rebuilt = Path(build()['llvm']).read_text()
        self.assertNotRegex(rebuilt, r'(call|invoke) ptr @nex_numeric_array_at')
        result = run()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), '4')


    def test_arithmetic_sites_and_selector_invalidation(self):
        self.source(SOURCE)
        out = self.root / ('numeric.exe' if os.name == 'nt' else 'numeric')
        def compile_release():
            return self.cli('build', '--profile', 'release', '-o', out, timeout=240)
        def run(*args):
            return subprocess.run([out, *args], cwd=self.root, capture_output=True,
                                  text=True, timeout=30)

        self.cli('test', '--profile', 'release', timeout=240)
        build = compile_release()
        result = run()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), 'true')
        for switch, code in [('zero', 'E_DIV_ZERO'), ('multiply', 'E_FLOAT'),
                             ('boundary', 'E_FLOAT'), ('bounds', 'E_BOUNDS')]:
            failure = run(switch)
            self.assertNotEqual(failure.returncode, 0, switch)
            self.assertIn(code, failure.stderr)
        ir = Path(build['llvm']).read_text()
        if platform.system() in ('Darwin', 'Linux', 'Windows') and platform.machine().lower() in (
                'arm64', 'aarch64', 'amd64', 'x86_64'):
            self.assertIn('@nex_numeric_application_run_at', ir)
            self.assertRegex(ir, r'(call|invoke) void @nex_numeric_pack_at')
            for instruction in ('fadd', 'fsub', 'fmul', 'fdiv', 'fcmp'):
                self.assertIn(' = ' + instruction + ' ', ir)
            self.assertIn('@nex_numeric_pack_at', ir)
            self.assertNotIn('call void @nex_poll_at', ir)
            self.assertNotIn(' fast ', ir)
            affine = re.search(r'define double @[^ (]*_affine\(.*?\n}', ir, re.S)
            self.assertIsNotNone(affine)
            self.assertNotRegex(affine[0], r'@nex_f64_(add|mul)_at')
            self.assertRegex(ir, r'(call|invoke) double @nex_f64_div_at')
            self.assertNotRegex(ir, r'(call|invoke) double @[^ (]*_pick\(')
        else:
            self.assertNotIn('@nex_numeric_field_at', ir)
        # Escape the record via an ordinary local. The caller must stop
        # passing a stack array when the callee returns to the handle ABI.
        self.source(SOURCE.replace('a > b', 'a < b').replace(
            'return ((p.x - p.y)', 'let saved = p; return ((saved.x - p.y)'))
        compile_release()
        result = run()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), 'false')


if __name__ == '__main__':
    unittest.main(argv=[__file__, '-v'])
