"""Check the deployment output, independently of the local build cache."""
import hashlib
import http.client
import json
import os
from pathlib import Path
import queue
import re
import shutil
import ssl
import subprocess
import sys
import tempfile
import threading
import unittest

import support as h
from host_fixture import deployed_environment, stop_server


class Standalone(h.ToolchainCase):
    def single_file(self, name, *args):
        directory = self.root / 'clean export'
        directory.mkdir()
        binary = directory / (name + ('.exe' if os.name == 'nt' else ''))
        record = self.cli('build', self.file, *args, '--standalone', '-o', binary, timeout=300)
        self.assertTrue(record['standalone'] and record['notices_embedded'])
        self.assertEqual(record['notices'], '')
        self.assertEqual(list(directory.iterdir()), [binary])
        metadata = json.loads(Path(record['metadata']).read_bytes())
        self.assertEqual(metadata['profile'], 'release')
        self.assertTrue(metadata['standalone'])
        data = binary.read_bytes()
        self.assertEqual(hashlib.sha256(data).hexdigest(), record['binary_sha256'])
        self.assertIn(b'BEGIN NEX THIRD PARTY NOTICES', data)
        self.assertIn(b'END NEX THIRD PARTY NOTICES', data)
        self.assertIn(b'Dragonbox', data)
        for path in (self.root, self.root.resolve(), Path(h.NEX).parent):
            for text in (str(path), path.as_posix()):
                self.assertNotIn(text.encode(), data)
                self.assertNotIn(text.encode('utf-16-le'), data)
        return binary, record

    def test_cache_and_one_file_export(self):
        self.source('module sample; fn main()->unit !{io} { print(42); }')
        normal = self.cli('build', self.file, '--profile', 'release', timeout=180)
        self.assertTrue(Path(normal['notices']).is_file())
        binary, record = self.single_file('example')
        self.assertNotEqual(normal['build_key'], record['build_key'])
        again = self.cli('build', self.file, '--profile', 'release', '--standalone')
        self.assertTrue(again['cached'])
        self.assertEqual(again['binary_sha256'], record['binary_sha256'])
        self.assertTrue(self.cli('build', self.file, '--profile', 'release')['cached'])
        with tempfile.TemporaryDirectory() as fresh:
            copy = Path(fresh) / binary.name
            shutil.copy2(binary, copy)
            self.assertEqual(subprocess.check_output([copy], cwd=fresh, timeout=10,
                                                     env=deployed_environment()).strip(), b'42')

    def test_rejected_combinations_and_external_dependency(self):
        self.source('module sample; fn main()->unit {}')
        for args in (('--library',), ('--profile', 'profile'), ('--profile', 'debug'),
                     ('--target', 'web'), ('--target', 'wasm')):
            result = self.cli('build', self.file, '--standalone', *args, ok=False)
            self.assertEqual(result['code'], 'E_OPTION')
        self.source('''module sample;
import "std/http.nex" as http;
import "std/sql.nex" as sql;
server fn handle(r: http::Request) -> http::Response !{db} {
  let rows = sql::postgres_query("select 1", []);
  if is_ok(rows) { return http::json_response(200, "true"); }
  return http::json_response(503, "false");
}''')
        bad = self.cli('build', self.file, '--target', 'server', '--standalone',
                       '-o', self.root / 'failed', ok=False)
        self.assertEqual(bad['code'], 'E_STANDALONE')
        self.assertIn('postgres', bad['message'])
        self.assertFalse((self.root / 'failed').exists())


if '--server' in sys.argv:
    sys.argv.remove('--server')

    class StandaloneServer(h.ToolchainCase):
        single_file = Standalone.single_file

        def test_https_and_sqlite_after_restart(self):
            self.source('''module server_app;
import "std/http.nex" as http;
server fn handle(r: http::Request) -> http::Response !{db} {
  if r.method == "POST" {
    if !is_ok(store_put("key", r.body)) { return http::json_response(500, "false"); }
  }
  let saved = store_get("key");
  if is_ok(saved) { return http::json_response(200, unwrap(saved)); }
  return http::json_response(404, "null");
}''')
            binary, built = self.single_file('backend', '--target', 'server')
            meta = json.loads(Path(built['metadata']).read_bytes())
            self.assertEqual(len(meta['static_link_inputs']), 3)
            self.assertIn(b'OpenSSL (Apache-2.0)', binary.read_bytes())
            with tempfile.TemporaryDirectory() as fresh:
                root = Path(fresh)
                app = root / binary.name
                shutil.copy2(binary, app)
                auth, db = root / 'auth.json', root / 'data.sqlite'
                token = self.cli('token', '--user', 'test', '--auth', auth)['token']
                cert, key = root / 'test.crt', root / 'test.key'
                subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '1',
                                '-subj', '/CN=localhost', '-addext', 'subjectAltName=IP:127.0.0.1',
                                '-keyout', key, '-out', cert], check=True, capture_output=True, timeout=30)
                for method in ('POST', 'GET'):
                    proc = subprocess.Popen([app, '--auth', auth, '--database', db, '--port', '0',
                                             '--cert', cert, '--key', key], cwd=root,
                                            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                            env=deployed_environment())
                    try:
                        ready = queue.Queue()
                        threading.Thread(target=lambda: ready.put(proc.stdout.readline()), daemon=True).start()
                        line = ready.get(timeout=20)
                        match = re.match(rb'NEX server https://127\.0\.0\.1:([0-9]+)', line)
                        self.assertIsNotNone(match, line or (proc.stderr.read() if proc.poll() is not None else b''))
                        conn = http.client.HTTPSConnection('127.0.0.1', int(match[1]), timeout=10,
                                                           context=ssl.create_default_context(cafile=cert))
                        try:
                            conn.request(method, '/api/value', b'{"answer":42}' if method == 'POST' else None,
                                         {'Authorization': 'Bearer ' + token, 'Content-Type': 'application/json'})
                            response = conn.getresponse()
                            self.assertEqual((response.status, response.read()), (200, b'{"answer":42}'))
                        finally:
                            conn.close()
                    finally:
                        if proc.poll() is None:
                            stop_server(proc)
                        try:
                            _, errors = proc.communicate(timeout=20)
                        except subprocess.TimeoutExpired:
                            proc.kill()
                            proc.communicate()
                            raise
                    self.assertEqual(proc.returncode, 0, errors)
                self.assertTrue(db.is_file())


if __name__ == '__main__':
    unittest.main()
