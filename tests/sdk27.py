"""Check public modules on real backends, including data above SIMD/rank cutoffs."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def call(argv, cwd, success=True):
    p = subprocess.run(argv, cwd=cwd, capture_output=True, encoding='utf8', errors='replace', timeout=560)
    if (p.returncode == 0) != success:
        raise AssertionError((argv, p.returncode, p.stdout[-2000:], p.stderr[-1000:]))
    return json.loads(p.stdout)


def vectors():
    from bisect import bisect_left
    size = 4117
    numbers = [(i * 7919 + 17) % 91 - 45 for i in range(size)]
    numbers[2], numbers[-1] = -(2**31), 2**31 - 1
    order = sorted(range(size), key=lambda i: -numbers[i])
    bits = sum(bin(x & 0xffffffff).count('1') for x in numbers)
    keys = [-50, -16, 0, 16, 18, 19, 19, 30, 43, 59, 61, 70, -1, 1, 2, -3, 57, 95]
    sorted_col = [i // 2 for i in range(119)]
    lower = [bisect_left(sorted_col, key) for key in keys]
    return f'''
test fn wide_columns() -> unit {{
  let data = unwrap(d::pack_i32(list({size}, fn(i: i64) -> i64 {{
    if i == 2 {{return -2147483648;}}
    if i == {size - 1} {{return 2147483647;}}
    return (i * 7919 + 17) % 91 - 45;
  }}))).data;
  assert(unwrap(p::top_k_i32(data, 19)) == {order[:19]});
  assert(unwrap(p::nth_i32(data, 0)) == {order[0]});
  assert(unwrap(p::nth_i32(data, 3000)) == {order[3000]});
  assert(unwrap(p::nth_i32(data, {size-1})) == {order[-1]});
  assert(unwrap(bin::count_bits(data)) == {bits});
  assert(unwrap(p::rows_sum_i32(data, 1, {size}, {size})) == {sum(numbers)});
  assert(unwrap(p::sum_above_i32(data, 17, {size})) == {sum(x for x in numbers if x > 17)});
  assert(unwrap(p::sum_above_i32(data, 2147483648, {size})) == 0);
  let sorted = unwrap(d::pack_i32({sorted_col})).data;
  let keys = unwrap(d::pack_i32({keys})).data;
  assert(unwrap(p::lower_bounds_i32(sorted, keys)) == unwrap(d::pack_i32({lower})).data);
  let lines = unwrap(p::format_lines_i32(data));
  assert(unwrap(p::parse_lines_i32(lines)) == data);
  assert(!is_ok(p::parse_lines_i32(utf8_bytes("2147483648\\n"))));
  assert(!is_ok(p::parse_lines_i32(utf8_bytes("1234\\n\\n12345\\n"))));
  let v = unwrap(d::pack_f32([0.0, 1.0])).data;
  let r = unwrap(p::log1p_sum_f32(v));
  assert(r > 0.69314718055 && r < 0.69314718057);
}}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('compiler', type=Path)
    parser.add_argument('--native-only', action='store_true')
    args = parser.parse_args()
    nex = args.compiler.resolve()
    with tempfile.TemporaryDirectory(prefix='nex-sdk27-') as temp:
        root = Path(temp)
        (root/'nex.json').write_text(json.dumps({'schema':'nex.project/1','entry':'main.nex','language':'0.30'}))
        source = root/'main.nex'
        source.write_text('module direct;\nfn main() -> result<i64> {return dense_x_count_bits(utf8_bytes(""));}\n')
        failure = call([nex,'check','main.nex','--json'], root, False)
        if 'dense_x_count_bits' not in json.dumps(failure) and 'SDK' not in json.dumps(failure):
            raise AssertionError(failure)
        source.write_text((ROOT/'examples/sdk27.nex').read_text(encoding='utf8') + vectors(), encoding='utf8')
        expected = None
        cases = [('reference',['--interpreter-only']),('native',['--profile','release'])]
        if not args.native_only:
            cases.append(('web',['--target','web']))
        for target, options in cases:
            report = call([nex,'test','main.nex',*options,'--json'],root)
            names = [row['name'] for row in report['tests']]
            if (not report['ok'] or len(names)!=8 or (expected and names!=expected)
                    or not all(row['ok'] and row['web']==(target=='web') and row['native']==(target=='native')
                               for row in report['tests'])):
                raise AssertionError(report)
            expected = names
            print(target, len(names), 'PASS', flush=True)


if __name__ == '__main__':
    main()
