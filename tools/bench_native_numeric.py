#!/usr/bin/env python3
"""A paired release-mode CPU comparison. Compilation and startup are outside the clock."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import random
import shutil
import statistics
import subprocess
import sys
import tempfile

PROGRAM = """module numeric;
import "std/time.nex" as clock;
fn iterate(seed: f64, count: i64) -> f64 {
  var x = seed;
  var i = 0;
  while i < count {
    x = x * 0.9999999 + 0.0000002;
    i = i + 1;
  }
  return x;
}
fn main() -> unit !{io} {
  let start = clock::monotonic();
  let result = iterate(0.125, 2000000);
  let finish = clock::monotonic();
  print(encode_json(result));
  print(unwrap(clock::elapsed(start, finish)));
}
"""
CPP = """#include <chrono>
#include <cstdio>
using namespace std::chrono;
volatile double seed = 0.125;
volatile long long count = 2000000;
int main() {
  const double initial = seed;
  const long long n = count;
  const auto start = steady_clock::now();
  double x = initial;
  for (long long i = 0; i < n; ++i) x = x * 0.9999999 + 0.0000002;
  const auto ns = duration_cast<nanoseconds>(steady_clock::now() - start).count();
  std::printf("%.17g\\n%lld\\n", x, static_cast<long long>(ns));
}
"""
PYTHON = """from time import perf_counter_ns
def iterate(x, n):
    for _ in range(n):
        x = x * 0.9999999 + 0.0000002
    return x
start = perf_counter_ns()
result = iterate(0.125, 2000000)
elapsed = perf_counter_ns() - start
print(result)
print(elapsed)
"""


def records_case(presorted=False):
    """Order by priority, then retain separated points. Ties keep input order."""
    rng = random.Random(8472)
    points = [(i, rng.randrange(8), float(rng.randrange(128)), float(rng.randrange(128)))
              for i in range(64)]
    repetitions = 120
    # Compute the expected IDs independently. Integral coordinates make the
    # distance test exact, including at the boundary, in all three languages.
    def expected(limit):
        result = []
        for i in sorted(range(len(points)), key=lambda j: -points[j][1]):
            if all(sum((points[i][k] - points[j][k])**2 for k in (2, 3)) >= limit
                   for j in result):
                result.append(i)
        return result

    # For the diagnostic variant, give all three implementations the same
    # stable order before the timer starts. Keep IDs and oracle unchanged.
    inputs = sorted(points, key=lambda p: -p[1]) if presorted else points
    nex = """module records;
import "std/time.nex" as clock;
import "std/list.nex" as lists;
struct Point { id: i64; rank: i64; x: f64; y: f64; }
fn distance(a: Point, b: Point) -> f64 {
  let dx = a.x - b.x;
  let dy = a.y - b.y;
  return dx * dx + dy * dy;
}
fn near(points: list<Point>, candidate: Point, limit: f64) -> bool {
  for p in points {
    if distance(p, candidate) < limit { return true; }
  }
  return false;
}
fn select_points(input: list<Point>, limit: f64) -> list<i64> {
  let ordered = ORDERED;
  var kept: list<Point> = [];
  var ids: list<i64> = [];
  for point in ordered {
    if !near(kept, point, limit) {
      kept = push(kept, point);
      ids = push(ids, point.id);
    }
  }
  return ids;
}
fn main() -> unit !{io} {
  let input = [POINTS];
  var all_ids: list<list<i64>> = [];
  var i = 0;
  let start = clock::monotonic();
  while i < REPS {
    var limit = 64.0;
    if i % 2 == 1 { limit = 144.0; }
    let ids = select_points(input, limit);
    all_ids = push(all_ids, ids);
    i = i + 1;
  }
  let finish = clock::monotonic();
  print(encode_json(all_ids));
  print(unwrap(clock::elapsed(start, finish)));
}
""".replace('POINTS', ',\n'.join('Point' + str(p) for p in inputs))
    nex = nex.replace('ORDERED', 'input' if presorted else
                      'lists::sort_by<Point> !{}(input,\n'
                      '    fn(a: Point, b: Point) -> bool { return a.rank > b.rank; })')
    if presorted:
        nex = nex.replace('import "std/list.nex" as lists;\n', '')
    cpp = r"""#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>
using namespace std::chrono;
struct Point { long long id, rank; double x, y; };
std::vector<long long> select_points(INPUT_TYPE input, double limit) {SORT
  std::vector<Point> kept;
  std::vector<long long> ids;
  for (const auto &p : input) {
    bool near = false;
    for (const auto &q : kept) {
      double dx = q.x - p.x, dy = q.y - p.y;
      if (dx*dx + dy*dy < limit) { near = true; break; }
    }
    if (!near) { kept.push_back(p); ids.push_back(p.id); }
  }
  return ids;
}
int main() {
  const std::vector<Point> input{POINTS};
  std::vector<std::vector<long long>> results;
  const auto start = steady_clock::now();
  for (int i=0; i<REPS; ++i)
    results.push_back(select_points(input, i%2 ? 144.0 : 64.0));
  const auto ns = duration_cast<nanoseconds>(steady_clock::now() - start).count();
  std::printf("[");
  for (size_t j=0; j<results.size(); ++j) {
    std::printf("%s[", j ? "," : "");
    for (size_t k=0; k<results[j].size(); ++k)
      std::printf("%s%lld", k ? "," : "", results[j][k]);
    std::printf("]");
  }
  std::printf("]\n%lld\n", static_cast<long long>(ns));
}
""".replace('POINTS', ',\n'.join('{' + str(p)[1:-1] + '}' for p in inputs))
    cpp = cpp.replace('INPUT_TYPE', 'const std::vector<Point>&' if presorted else 'std::vector<Point>')
    cpp = cpp.replace('SORT', '' if presorted else """
  std::stable_sort(input.begin(), input.end(),
                   [](const auto &a, const auto &b) { return a.rank > b.rank; });""")
    python = """from time import perf_counter_ns
def select_points(points, limit):
    kept = []
    ids = []
    for p in ORDERED:
        for q in kept:
            dx, dy = q[2] - p[2], q[3] - p[3]
            if dx*dx + dy*dy < limit:
                break
        else:
            kept.append(p)
            ids.append(p[0])
    return ids
points = POINTS
start = perf_counter_ns()
results = [select_points(points, 144.0 if i % 2 else 64.0) for i in range(REPS)]
elapsed = perf_counter_ns() - start
print(results)
print(elapsed)
""".replace('POINTS', repr(inputs))
    python = python.replace('ORDERED', 'points' if presorted else
                            'sorted(points, key=lambda t: t[1], reverse=True)')
    return ([s.replace('REPS', str(repetitions)) for s in (nex, cpp, python)],
            [expected(64), expected(144)] * (repetitions // 2), repetitions)


def affine_f32_case():
    # Every step is exact at these magnitudes. Use an odd pass count and
    # validate all lanes, including the scalar tail after the last full tile.
    iterations = 127
    nex = """module bulk;
import "std/dense.nex" as d;
import "std/time.nex" as clock;
fn main() -> unit !{io} {
  var items = unwrap(d::pack_f32(list(8193, fn(i: i64) -> f64 { return as_f64(i % 1024); })));
  var step = 0;
  let start = clock::monotonic();
  while step < REPS {
    items = unwrap(d::affine_f32(items, -1.0, 2.0));
    step = step + 1;
  }
  let stop = clock::monotonic();
  let expected = unwrap(d::pack_f32(list(8193, fn(i: i64) -> f64 { return 2.0 - as_f64(i % 1024); })));
  assert(items == expected);
  print(1);
  print(unwrap(clock::elapsed(start,stop)));
}
"""
    cpp = r"""#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>
int main() {
  std::vector<float> values(8193);
  for (size_t i=0;i<values.size();++i) values[i]=float(i%1024);
  const auto start=std::chrono::steady_clock::now();
  for (int step=0;step<REPS;++step) {
    std::vector<float> result(values.size());
    unsigned invalid=0;
    for (size_t i=0;i<values.size();++i) {
      const float v=values[i]*(-1.0f)+2.0f;
      invalid|=!std::isfinite(v);
      result[i]=v==0.0f?0.0f:v;
    }
    if (invalid) return 1;
    values.swap(result);
  }
  const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(
    std::chrono::steady_clock::now()-start).count();
  for (size_t i=0;i<values.size();++i) if (values[i]!=2.0f-float(i%1024)) return 2;
  std::printf("1\n%lld\n",static_cast<long long>(ns));
}
"""
    python = """from array import array
from time import perf_counter_ns
values = array("f", (i%1024 for i in range(8193)))
start = perf_counter_ns()
for _ in range(REPS):
    values = array("f", (x*(-1.0)+2.0 for x in values))
elapsed = perf_counter_ns()-start
if any(x!=2.0-i%1024 for i,x in enumerate(values)):
    raise ValueError("wrong affine values")
print(1)
print(elapsed)
"""
    return [s.replace('REPS', str(iterations)) for s in (nex, cpp, python)], 1, iterations


def count_case():
    iterations = 256
    values = [((i * 5903) % 8192) for i in range(8193)]
    expected = sum(sum(x >= step * 31 for x in values) for step in range(iterations))
    nex = """module counts;
import "std/time.nex" as clock;
fn above(items: list<i64>, limit: i64) -> i64 {
  var matches = 0;
  for value in items {
    if value >= limit { matches = matches + 1; }
  }
  return matches;
}
fn main() -> unit !{io} {
  let items: list<i64> = list(8193, fn(i: i64) -> i64 { return (i * 5903) % 8192; });
  var count = 0;
  var step = 0;
  let start = clock::monotonic();
  while step < REPS {
    let limit = step * 31;
    count = count + above(items, limit);
    step = step + 1;
  }
  let finish = clock::monotonic();
  print(count);
  print(unwrap(clock::elapsed(start, finish)));
}
"""
    cpp = r"""#include <chrono>
#include <cstdio>
#include <vector>
int main(){
  std::vector<long long> items(8193);
  for(long long i=0; i<8193; ++i) items[i]=(i*5903)%8192;
  long long total=0;
  auto start = std::chrono::steady_clock::now();
  for(long long step=0; step<REPS; ++step){
    long long matches=0;
    for(auto value:items) if(value>=step*31) ++matches;
    total+=matches;
  }
  auto elapsed=std::chrono::steady_clock::now()-start;
  auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
  std::printf("%lld\n%lld\n",total,static_cast<long long>(ns));
}
"""
    python = """from time import perf_counter_ns
items = [(i * 5903) % 8192 for i in range(8193)]
start = perf_counter_ns()
total = 0
for step in range(REPS):
    limit = step * 31
    total += sum(v >= limit for v in items)
elapsed = perf_counter_ns() - start
print(total)
print(elapsed)
"""
    return [s.replace('REPS', str(iterations)) for s in (nex, cpp, python)], expected, iterations


def nms_case(packed=False):
    # Whole-number coordinates are exact in both binary32 and binary64.
    rng = random.Random(6803)
    points = []
    for i in range(64):
        x, y = rng.randrange(720), rng.randrange(320)
        if i % 4 == 3:
            x, y = points[-1][2] + 3, points[-1][3] + 2
        points.append((i, float(rng.randrange(10)), float(x), float(y),
                       float(x + rng.randint(35, 80)), float(y + rng.randint(50, 105))))
    iterations = 120
    python = """from time import perf_counter_ns
def pick(rows, threshold):
    kept = []
    for item in sorted(rows, key=lambda r: -r[1]):
        _, _, l, t, r, b = item
        area = (r-l)*(b-t)
        for _, _, x, y, u, v in kept:
            intersection = max(0, min(r, u)-max(l, x))*max(0, min(b, v)-max(t, y))
            if intersection / (area+(u-x)*(v-y)-intersection) >= threshold:
                break
        else:
            kept.append(item)
    return [item[0] for item in kept]
"""
    # The reference computes the expected IDs outside the timed runs.
    def expected(limit):
        kept = []
        for row in sorted(points, key=lambda x: -x[1]):
            def close(other):
                w = min(row[4], other[4]) - max(row[2], other[2])
                h = min(row[5], other[5]) - max(row[3], other[3])
                if w <= 0 or h <= 0:
                    return False
                total = sum((v[4] - v[2]) * (v[5] - v[3]) for v in (row, other))
                return w * h / (total - w * h) >= limit
            if not any(map(close, kept)):
                kept.append(row)
        return [v[0] for v in kept]

    python += """rows = INPUT
start = perf_counter_ns()
out = [pick(rows, 0.5 if i % 2 else 0.3) for i in range(REPS)]
elapsed = perf_counter_ns() - start
print(out)
print(elapsed)
""".replace("INPUT", repr(points))
    nex = """module scored;
import "std/nms.nex" as nms;
import "std/time.nex" as clock;
fn main() -> unit !{io} {
  let input = [INPUT];
  var output: list<list<i64>> = [];
  var i = 0;
  let start = clock::monotonic();
  while i < REPS {
    var threshold = 0.3;
    if i % 2 == 1 { threshold = 0.5; }
    output = push(output, nms::select(input, threshold));
    i = i + 1;
  }
  let finish = clock::monotonic();
  print(encode_json(output));
  print(unwrap(clock::elapsed(start, finish)));
}
""".replace('INPUT', ',\n'.join(f'nms::Candidate({v[0]}, {v[1]}, {list(v[2:])})' for v in points))
    if packed:
        # Reuse the same scores and geometry. Represent each input row by
        # five contiguous binary32 values, as on a model output port.
        data = [value for p in points for value in (*p[2:], p[1])]
        start = nex.index("  let input = ")
        end = nex.index("  var output:", start)
        nex = (nex[:start] + f"  let input = unwrap(d::pack_f32({data}));\n" + nex[end:])
        nex = nex.replace('import "std/nms.nex" as nms;', 'import "std/dense.nex" as d;')
        nex = nex.replace('nms::select(input, threshold)', 'unwrap(d::nms_f32(input, threshold))')
    cpp = r"""#include "nex_nms.h"
#include <chrono>
#include <cstdio>
#include <vector>
struct Row { long long id; double score, xyxy[4]; };
int main(){
  const std::vector<Row> rows{INPUT};
  std::vector<std::vector<long long>> results;
  auto start = std::chrono::steady_clock::now();
  for (int k=0; k<REPS; ++k){
    std::vector<long long> ids;
    ids.reserve(rows.size());
    bool ok = nexrt::nms::select(rows.size(), k%2 ? 0.5 : 0.3,
        [&](size_t i){ return rows[i].score; },
        [&](size_t i, double (&dest)[4]){ std::copy_n(rows[i].xyxy,4,dest); return true; },
        [&](size_t i){ ids.push_back(rows[i].id); });
    if (!ok) return 1;
    results.push_back(std::move(ids));
  }
  auto elapsed = std::chrono::steady_clock::now()-start;
  std::printf("[");
  for (size_t i=0; i<results.size(); ++i){
    std::printf("%s[",i?",":"");
    for (size_t j=0; j<results[i].size(); ++j) std::printf("%s%lld",j?",":"",results[i][j]);
    std::printf("]");
  }
  auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
  std::printf("]\n%lld\n", static_cast<long long>(ns));
}
""".replace("INPUT", ",\n".join("{%d,%s,{%s,%s,%s,%s}}" % p for p in points))
    if packed:
        cpp = cpp.replace("long long id; double score, xyxy[4];", "float xyxy[4], score;")
        cpp = cpp.replace("nexrt::nms::select(", "nexrt::nms::select<true>(")
        cpp = cpp.replace("rows[i].id", "static_cast<long long>(i)")
        start = cpp.index("rows{")+5
        end = cpp.index("};", start)
        cpp = cpp[:start]+",\n".join("{{%s,%s,%s,%s},%s}" % (*p[2:], p[1]) for p in points)+cpp[end:]
    return ([s.replace('REPS', str(iterations)) for s in (nex, cpp, python)],
            [expected(0.3), expected(0.5)] * (iterations // 2), iterations)


def benchmark(a, root):
    def run(command):
        return subprocess.check_output(command, cwd=root, timeout=300, text=True)
    if a.case == 'affine-f32':
        sources, expected, iterations = affine_f32_case()
    elif a.case == 'count':
        sources, expected, iterations = count_case()
    elif a.case in ('nms', 'dense-nms'):
        # Compile the identical CPU kernel against contiguous C++ inputs.
        header = Path(__file__).resolve().parents[1] / 'runtime' / 'nex_nms.h'
        shutil.copyfile(header, root / header.name)
        sources, expected, iterations = nms_case(a.case == 'dense-nms')
    elif a.case in ('records', 'records-presorted'):
        sources, expected, iterations = records_case(a.case == 'records-presorted')
    else:
        sources, expected, iterations = (PROGRAM, CPP, PYTHON), 0.46487985336962534, 2000000
    for name, text in zip(('main.nex', 'main.cpp', 'main.py'), sources):
        (root / name).write_text(text, encoding='utf-8')
    (root / 'nex.json').write_text(json.dumps(
        dict(schema='nex.project/1', language='0.30', entry='main.nex')))
    suffix = '.exe' if os.name == 'nt' else ''
    nex, cpp = [root / (name + suffix) for name in ('nex-app', 'cpp-app')]
    build = json.loads(run([a.nex, 'build', '--profile', 'release', '-o', nex, '--json']))
    flags = ['-std=c++20', '-O2', '-ffp-contract=off', '-fno-fast-math']
    run([a.cxx, *flags, 'main.cpp', '-o', cpp])
    hashes = {name: hashlib.sha256(path.read_bytes()).hexdigest()
              for name, path in [('nex', nex), ('cpp', cpp)]}
    if hashes['nex'] != build['binary_sha256']:
        raise RuntimeError('NEX build receipt differs from tested binary')
    commands = {'nex': [nex], 'cpp': [cpp], 'python': [sys.executable, 'main.py']}
    # NEX encodes i64 as decimal JSON strings to preserve every bit on the web.
    nex_expected = ([[str(i) for i in ids] for ids in expected]
                    if a.case in ('records', 'records-presorted', 'nms', 'dense-nms') else expected)
    rng = random.Random(42102)
    rows = []
    for trial in range(a.trials + 1):
        row = {}
        for name in rng.sample(list(commands), len(commands)):
            value, elapsed = run(commands[name]).splitlines()
            if json.loads(value) != (nex_expected if name == 'nex' else expected) or int(elapsed) <= 0:
                raise RuntimeError(f'{name} failed {a.case} trial {trial} in {elapsed} ns, '
                                   f'output prefix {value[:120]}')
            row[name] = int(elapsed)
        if trial:
            rows.append(row)
    ratios = [r['nex'] / r['cpp'] for r in rows]
    samples = sorted(statistics.median(rng.choices(ratios, k=len(rows))) for _ in range(10000))
    return dict(schema=f'nex.native-{a.case}/1', machine=platform.machine(), system=platform.system(),
                nex_build_key=build['build_key'], binary_sha256=hashes, python=sys.version.split()[0],
                cxx=run([a.cxx, '--version']).splitlines()[0], flags=flags, iterations=iterations,
                matched=True, median_ns={k: statistics.median(r[k] for r in rows) for k in commands},
                paired_ratio=statistics.median(ratios), ci95=[samples[249], samples[9749]], trials_ns=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--nex', default='nex')
    parser.add_argument('--cxx', default='clang++')
    parser.add_argument('--case', choices=('affine', 'affine-f32', 'records', 'records-presorted', 'nms', 'dense-nms', 'count'), default='affine')
    parser.add_argument('--trials', type=int, default=30)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--max-ratio', type=float, help='Fail if the upper 95%% bound exceeds this ratio')
    args = parser.parse_args()
    if args.trials < 3:
        parser.error('at least three timed trials required')
    for key in ('nex', 'cxx'):
        path = shutil.which(getattr(args, key))
        if not path:
            parser.error(f'{key} executable not found')
        setattr(args, key, os.path.abspath(path))
    with tempfile.TemporaryDirectory(prefix='nex-native-') as tmp:
        result = benchmark(args, Path(tmp))
    args.output.write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps({k: v for k, v in result.items() if k != 'trials_ns'}))
    if args.max_ratio is not None and result['ci95'][1] > args.max_ratio:
        raise SystemExit('CPU time ratio exceeds the selected budget')


if __name__ == '__main__':
    main()
