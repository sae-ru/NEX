"""Compare the native formatter with CPython using the same source document."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def compare(sdk, app):
    obj = {'😀': [None, False, True, [], {}, 0, -12, 1.0, -0.0, 0.35, 1e-5, 1e16, 2**80],
           'ю': {'ع': 'مرحبا', 'b': 'Кириллица', 'a': '"quoted"\\\n\x7f'},
           'é': ['😀', '𝄞'], '\ue000': 'BMP', '22': {'10': 1, '2': 2}}
    source = ['module compare;', 'import "std/json.nex" as json;', 'server fn main() -> unit !{io} {']
    expected = []
    for index, document in enumerate([obj, dict(reversed(list(obj.items())))]):
        raw = json.dumps(document, ensure_ascii=False)
        source.append(f'  let input{index}: str = {json.dumps(raw, ensure_ascii=False)};')
        for sort, ascii_only, item, key in [(True, True, ', ', ': '), (True, False, ',', ':'), (False, False, ',', ':')]:
            options = f'json::Format({str(sort).lower()}, {str(ascii_only).lower()}, "{item}", "{key}")'
            call = f'dumps(input{index},' if ascii_only else f'dumps_bytes(utf8_bytes(input{index}),'
            source.append(f'  print(unwrap(json::{call} {options})));')
            expected.append(json.dumps(document, sort_keys=sort, ensure_ascii=ascii_only, separators=(item, key)))
    source.extend(['  let options = json::Format(true, true, ",", ":");',
                   '  assert(!is_ok(json::dumps("{", options)));',
                   '  assert(!is_ok(json::dumps_bytes(unwrap(bytes([255])), options)));',
                   '  assert(!is_ok(json::dumps("[1,2]", json::Format(true, false, ";", ":"))));',
                   '  var nested = "0";',
                   '  var i = 0;',
                   '  while i < 70 { nested = "[" + nested + "]"; i = i + 1; }',
                   '  assert(!is_ok(json::dumps(nested, options)));',
                   '  var large = "界";',
                   '  i = 0;',
                   '  while i < 18 { large = large + large; i = i + 1; }',
                   r'  assert(!is_ok(json::dumps("\"" + large + "\"", options)));',
                   '  assert(!is_ok(json::dumps(large + large, options)));', '}'])
    (app/'format.nex').write_text('\n'.join(source)+'\n', encoding='utf-8')
    for mode in [['eval', 'format.nex'], ['run', 'format.nex', '--profile', 'release']]:
        proc = subprocess.run([sdk, *mode, '--json'], cwd=app, capture_output=True, timeout=420)
        assert not proc.returncode, (proc.stdout[-1500:], proc.stderr[-600:])
        result = json.loads(proc.stdout)
        assert result['stdout'].encode() == ('\n'.join(expected)+'\n').encode(), result['stdout']
    print('JSON byte parity and limits passed')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        compare(Path(sys.argv[1]).resolve(), Path(tmp))
