"""Generate the NEX API and install the corresponding Capacitor action allowlist."""
import argparse
import hashlib
import json
from pathlib import Path
import re

TEMPLATES = Path(__file__).resolve().parents[1] / 'mobile'
TYPES = {'string': 'str', 'i32': 'i64', 'bool': 'bool'}


def load(path):
    spec = json.loads(path.read_text(encoding='utf8'))
    if (not isinstance(spec, dict) or set(spec) != {'schema', 'actions'}
            or spec.get('schema') != 'nex.android-modules/1' or not isinstance(spec['actions'], list)
            or not 1 <= len(spec['actions']) <= 64):
        raise ValueError('expected nex.android-modules/1 with 1..64 actions')
    actions, sources = {}, {}
    for row in spec['actions']:
        if not isinstance(row, dict) or set(row) != {'action', 'result', 'adapter'}:
            raise ValueError('each action needs action, result and adapter')
        action, result, adapter = (row[x] for x in ('action', 'result', 'adapter'))
        if (not all(isinstance(x, str) for x in (action, result, adapter))
                or not re.fullmatch(r'[a-z][a-z0-9]{0,31}\.[a-z][a-z0-9]{0,31}', action)
                or action in actions or result not in TYPES
                or not re.fullmatch(r'[A-Z][a-zA-Z0-9]{0,63}', adapter)
                or adapter in {'MainActivity', 'NexModules'}):
            raise ValueError('invalid or duplicate Android module action, result or adapter name')
        source = path.parent / (adapter + '.java')
        if source.is_symlink() or not source.is_file() or source.stat().st_size > 262144:
            raise ValueError('expected a local Java adapter source beside the manifest')
        sources[adapter] = source.read_text(encoding='utf-8')
        actions[action] = row
    return {'actions': actions, 'sources': sources}


def bindings(contract):
    code = ['''// Generated from nex.android-modules/1. No device permissions are implied.
module android_api;
import "std/net.nex" as net;
import "std/web.nex" as web;

pub struct Reply<T> {
  request_id: str;
  delivery: i64;
  value: result<T>;
}

struct Envelope<T> {
  request_id: str;
  delivery: i64;
  status: str;
  value: T;
}

fn decode<T: wire>(event: web::Event, action: str) -> result<Reply<T>> {
  if event.name != "android:" + action {
    return err<Reply<T>>("E_ANDROID_ACTION", "different action");
  }
  let e = decode_json<Envelope<T>>(event.value)?;
  if e.status == "ok" {
    return ok(Reply<T>(e.request_id, e.delivery, ok(e.value)));
  }
  var code = "E_ANDROID_UNAVAILABLE";
  if e.status == "denied" {
    code = "E_ANDROID_DENIED";
  }
  if e.status == "cancelled" {
    code = "E_ANDROID_CANCELLED";
  }
  return ok(Reply<T>(e.request_id, e.delivery, err<T>(code, e.status)));
}
''']
    # Each public declaration has a concrete response type. The generator
    # prevents collisions by restricting each token to lowercase alphanumerics.
    for action, row in sorted(contract['actions'].items()):
        name = action.replace('.', '_')
        kind = TYPES[row['result']]
        code.append(f'''
pub fn {name}(id: str) -> net::Command {{
  return net::Command("android", id, "", "{action}", "", "", "", 0);
}}

pub fn {name}_reply(event: web::Event) -> result<Reply<{kind}>> {{
  return decode<{kind}>(event, "{action}");
}}

pub fn {name}_ack(reply: Reply<{kind}>) -> net::Command {{
  return net::Command("android_ack", reply.request_id, "", "{action}", str(reply.delivery), "", "", 0);
}}
''')
    return ''.join(code)


def install_client(contract, www):
    path = www / 'nex-android.js'
    if path.exists():
        raise ValueError('reserved Android bridge asset already exists')
    index = www / 'index.html'
    html = index.read_text(encoding='utf-8')
    if html.count('</head>') != 1:
        raise ValueError('expected a single HTML head for the Android bridge')
    table = {key: row['result'] for key, row in contract['actions'].items()}
    template = (TEMPLATES / 'android-bridge.js').read_text()
    path.write_text(template.replace('/*NEX_ACTIONS*/{}', json.dumps(table, sort_keys=True)), encoding='utf-8')
    index.write_text(html.replace('</head>', '<script src="./nex-android.js"></script></head>'), encoding='utf-8')


def install_native(contract, project, app_id):
    dest = project / 'android/app/src/main/java' / app_id.replace('.', '/')
    activity = dest / 'MainActivity.java'
    if not activity.is_file() or 'extends BridgeActivity' not in activity.read_text():
        raise ValueError('unrecognized Capacitor Android host')
    prefix = 'package ' + app_id + ';\n\n'
    activity.write_text(prefix + '''import android.os.Bundle;
import com.getcapacitor.BridgeActivity;

public class MainActivity extends BridgeActivity {
    @Override
    public void onCreate(Bundle savedInstanceState) {
        registerPlugin(NexModules.class);
        super.onCreate(savedInstanceState);
    }
}
''', encoding='utf-8')
    entries, hashes = [], {}
    for key, row in sorted(contract['actions'].items()):
        entries.append('        actions.put("%s", new Action("%s", new %s()));' %
                       (key, row['result'], row['adapter']))
    template = (TEMPLATES / 'NexModules.java.in').read_text()
    files = {**contract['sources'], 'NexModules': template.replace('        // NEX_ACTIONS', '\n'.join(entries))}
    for name, text in files.items():
        path = dest / (name + '.java')
        if path.exists():
            raise ValueError('Android adapter name collision')
        path.write_text(prefix + text, encoding='utf-8')
        hashes[name] = hashlib.sha256(path.read_bytes()).hexdigest()
    return {'actions': list(contract['actions'].values()), 'sources_sha256': hashes,
            'api_sha256': hashlib.sha256(bindings(contract).encode()).hexdigest(),
            'acknowledgement': 'explicit', 'delivery': 'at-least-once'}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('manifest', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.write_text(bindings(load(args.manifest)), encoding='utf8')
