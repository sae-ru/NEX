"""Measure repeated parallel maps or fused reductions using checked release binaries."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import random
import statistics
import subprocess
import tempfile

PARALLEL = """module repeated;
import "std/time.nex" as t;
fn square(n: i64) -> i64 { return n * n; }
fn main() -> unit !{io} {
  let input = list(32, fn(i:i64) -> i64 {return i;});
  var sum = 0;
  var i = 0;
  let start = t::monotonic();
  while i < 128 {
    let values = parallel_map(input, square, 4);
    for v in values {sum = sum + v;}
    i = i + 1;
  }
  let stop = t::monotonic();
  print(sum);
  print(unwrap(t::elapsed(start,stop)));
}
"""

REDUCE = """module aggregate;
import "std/dense.nex" as d;
import "std/time.nex" as t;
fn main() -> unit !{io} {
  let input = unwrap(d::pack_f32(list(8193,fn(i:i64)->f64{return as_f64(i % 1024);})));
  EXTRA
  var total = 0.0;
  var i = 0;
  let start = t::monotonic();
  while i < 128 {
    total = total + TRANSFORM;
    i = i + 1;
  }
  let stop = t::monotonic();
  print(unwrap(as_i64(total)));
  print(unwrap(t::elapsed(start,stop)));
}
"""


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(sdk, root, source):
    root.mkdir()
    env = dict(os.environ, NEX_RESOURCE_DIR=str(sdk / 'share/nex'))
    compiler = sdk / 'bin' / ('nex.exe' if os.name == 'nt' else 'nex')
    filename = root / 'main.nex'
    filename.write_text(source, encoding='utf-8')
    (root / 'nex.json').write_text(json.dumps({'schema':'nex.project/1','language':'0.30','entry':'main.nex'}))
    receipt = json.loads(subprocess.check_output(
        [compiler, 'build', '--profile', 'release', '--json'], cwd=root, env=env, timeout=300))
    app = Path(receipt['executable'])
    if sha(app) != receipt['binary_sha256']:
        raise ValueError('binary receipt mismatch')
    return app, {'compiler_sha256':sha(compiler), 'source_sha256':sha(filename),
                 'build_key':receipt['build_key'], 'binary_sha256':sha(app)}


def measure(root, variants, expected, trials):
    rng = random.Random(4139)
    apps, builds = {}, {}
    for name, (sdk, source) in variants.items():
        apps[name], builds[name] = build(sdk, root / name, source)
    samples = []
    for i in range(trials + 1):
        row = {}
        for key in rng.sample(list(apps), len(apps)):
            value, elapsed = map(int, subprocess.check_output(
                [apps[key]], cwd=root, timeout=30, text=True).splitlines())
            if value != expected or elapsed <= 0:
                raise ValueError(f'{key} got {value}, expected {expected}, time {elapsed}')
            row[key] = elapsed
        if i:
            samples.append(row)
    first, second = variants
    ratios = [r[first]/r[second] for r in samples]
    boot = sorted(statistics.median(rng.choices(ratios, k=trials)) for _ in range(10000))
    return {'builds':builds, 'iterations':128, 'checked_result':expected, 'samples_ns':samples,
            'median_ns':{key:statistics.median(r[key] for r in samples) for key in variants},
            'speedup':statistics.median(ratios), 'ci95':[boot[249], boot[9749]]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, required=True)
    parser.add_argument('--baseline', type=Path, help='Older SDK for the parallel map comparison')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--trials', type=int, default=30)
    args = parser.parse_args()
    if args.trials < 3:
        parser.error('at least three pairs required')
    current = args.sdk.resolve()
    report = {'schema':'nex.container-comparison/1'}
    with tempfile.TemporaryDirectory(prefix='nex-containers-') as tmp:
        root = Path(tmp)
        if args.baseline:
            report['parallel_map'] = measure(root, {
                'baseline':(args.baseline.resolve(), PARALLEL), 'current':(current, PARALLEL)},
                128 * sum(i*i for i in range(32)), args.trials)
        # A product with prepacked ones gives the same left-to-right sum.
        extra = 'let ones = unwrap(d::pack_f32(list(8193,fn(i:i64)->f64{return 1.0;})));'
        separate = 'unwrap(d::dot_f32(unwrap(d::affine_f32(input, 2.0, 1.0)), ones))'
        fused = 'unwrap(d::affine_sum_f32(input, 2.0, 1.0))'
        report['reduce'] = measure(root, {
            'separate':(current, REDUCE.replace('EXTRA', extra).replace('TRANSFORM', separate)),
            'fused':(current, REDUCE.replace('EXTRA', '').replace('TRANSFORM', fused))},
            128 * sum(2*(i%1024)+1 for i in range(8193)), args.trials)
    args.output.write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
    for key, result in report.items():
        if key != 'schema':
            print(key, result['median_ns'], result['speedup'], result['ci95'])


if __name__ == '__main__':
    main()
