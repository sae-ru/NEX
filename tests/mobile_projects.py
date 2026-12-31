"""Public mobile artifact boundaries and URL-origin isolation."""
import importlib.util
from types import SimpleNamespace
from unittest.mock import patch
import base64
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
import zipfile
sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('nex_mobile_project', ROOT / 'tools/mobile_project.py')
mobile = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mobile)


class MobileProjects(unittest.TestCase):
    def test_api_origin_and_configured_asset_provenance(self):
        for value in ('https://api.example.test','https://localhost:9443','https://127.0.0.1:9443'):
            self.assertEqual(mobile.api_origin(value),value)
        for value in ('http://api.test','https://api.test/','https://a:b@api.test','https://api.test?q',
                      'https://api.test#hash','https://API.test','https://api.test:443','https://api.test:0',
                      'https://api.test:65536','https://api.test:0443','https://127.1','https://0x7f000001',
                      'https://api..test','https://-api.test','https://api.test\n','https://[::1]:9443'):
            with self.subTest(value=value),self.assertRaises(mobile.Failure) as caught:mobile.api_origin(value)
            self.assertEqual(caught.exception.code,'E_MOBILE_API')
        with tempfile.TemporaryDirectory() as directory:
            index=Path(directory)/'index.html';index.write_text('<html><head></head><body></body></html>')
            before=mobile.sha(index);receipt=mobile.configure_api(index,'https://api.test:9443')
            self.assertEqual(receipt['original_sha256'],before)
            self.assertEqual(receipt['configured_sha256'],mobile.sha(index))
            self.assertNotEqual(before,mobile.sha(index))
            self.assertIn('<meta name="nex-api-origin" content="https://api.test:9443">',index.read_text())
            with self.assertRaises(mobile.Failure):mobile.configure_api(index,'https://other.test')

    def test_device_capabilities_are_explicit_and_closed(self):
        api = mobile.mobile_devices
        example = ROOT/'examples/mobile-device/features.json'
        features = api.load(example)
        self.assertEqual(set(features), {'camera','device','location','haptics','gpu'})
        self.assertNotIn('audio.record', api.actions(features))
        self.assertIn('files.release', api.actions(features))
        self.assertEqual(mobile.configuration('dev.nex.phone','Phone','hyperos')['webDir'], 'www')
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            manifest = root/'features.json'
            for text in ['{}','null',
                         '{"schema":"nex.mobile-features/1","features":{"camera":"ok","camera":"no"}}',
                         '{"schema":"nex.mobile-features/1","features":{"unknown":"test"}}',
                         '{"schema":"nex.mobile-features/1","features":{"gps/../test":"no"}}',
                         '{"schema":"nex.mobile-features/1","features":{"gpu":false}}',
                         '{"schema":"nex.mobile-features/1","features":{"gpu":""}}']:
                manifest.write_text(text)
                with self.assertRaises(ValueError):
                    api.load(manifest)
            public = root/'www'
            public.mkdir()
            (public/'index.html').write_text('<html><head></head></html>')
            plan = api.client(public, features, False)
            self.assertIn('gpu.matmul', plan['actions'])
            self.assertIn('nex-device.js',(public/'index.html').read_text())
            self.assertNotIn('audio.record',(public/'nex-device.js').read_text())
            with self.assertRaises(ValueError):
                api.barcode(root, True)
            (root/(api.ZXING+'.jar')).write_bytes(b'invalid')
            with self.assertRaises(ValueError):
                api.barcode(root, True)

    def test_device_templates_limit_manifest_permissions(self):
        api = mobile.mobile_devices
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            main = root/'android/app/src/main'
            src = main/'java/dev/nex/phone'
            src.mkdir(parents=True)
            (src/'MainActivity.java').write_text('public class MainActivity extends BridgeActivity {}')
            manifest = main/'AndroidManifest.xml'
            manifest.write_text('<manifest><application></application></manifest>')
            report = api.android(root, {'gpu':'Test'}, 'dev.nex.phone',root,True)
            self.assertEqual(report['permissions'],[])
            self.assertNotIn('uses-permission',manifest.read_text())
            self.assertIn('registerPlugin(NexDevice.class)',(src/'MainActivity.java').read_text())
            self.assertTrue((src/'NexCompute.java').is_file())
            apple = root/'ios/App/App'
            (apple/'Base.lproj').mkdir(parents=True)
            (apple/'Base.lproj/Main.storyboard').write_text('customClass="CAPBridgeViewController" customModule="Capacitor"')
            (apple/'Info.plist').write_bytes(api.plistlib.dumps({}))
            (apple/'SceneDelegate.swift').write_text('window?.rootViewController = CAPBridgeViewController()')
            (apple/'AppDelegate.swift').write_text('import Capacitor\n')
            report = api.ios(root, {'gpu':'Compute','location':'Find me'}, 'dev.nex.phone')
            self.assertEqual(report['purpose_keys'], ['NSLocationWhenInUseUsageDescription'])
            self.assertFalse(report['entitlements'])
            self.assertIn('NexViewController()', (apple/'SceneDelegate.swift').read_text())
            self.assertIn('MTLCreateSystemDefaultDevice()', (apple/'AppDelegate.swift').read_text())
            self.assertEqual(api.plistlib.loads((apple/'Info.plist').read_bytes()),
                             {'NSLocationWhenInUseUsageDescription':'Find me'})

    def test_harmony_devices_keep_unsupported_operations_visible(self):
        api = mobile.mobile_devices
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            pages = root/'entry/src/main/ets/pages'
            pages.mkdir(parents=True)
            base = root/'entry/src/main/resources/base/element'
            base.mkdir(parents=True)
            (pages/'Index.ets').write_text('@Entry\n  build() {\n        .fileAccess(false)\n')
            (root/'entry/src/main/module.json5').write_text('{"module":{}}')
            features = {'location':'GPS','gpu':'Matrix','push':'News'}
            host = api.harmony(root,features)
            self.assertEqual(host['unsupported'], ['push'])
            self.assertEqual(set(host['permissions']), {'ohos.permission.LOCATION', 'ohos.permission.APPROXIMATELY_LOCATION'})
            self.assertEqual(host['native_actions'], ['location.current','location.track'])
            self.assertNotIn('push.token',(pages/'NexArk.ets').read_text())


    def test_android_bindings_reproducible_and_allowlisted(self):
        import mobile_android
        example = ROOT/'examples/mobile-scanner'
        contract = mobile_android.load(example/'android.json')
        self.assertEqual(mobile_android.bindings(contract), (example/'android_api.nex').read_text())
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root/'DemoScanner.java').write_text('class DemoScanner {}')
            manifest = root/'actions.json'
            for action in ('not_declared', 'scanner.read;bad', 'scanner.read/other'):
                row = {'adapter':'DemoScanner', 'action':action, 'result':'string'}
                manifest.write_text(json.dumps(dict(schema='nex.android-modules/1', actions=[row])))
                with self.assertRaises(ValueError):
                    mobile_android.load(manifest)
            for adapter, kind in (('../DemoScanner', 'string'), ('DemoScanner', 'invalid')):
                row = dict(action='scanner.read', adapter=adapter, result=kind)
                manifest.write_text(json.dumps(dict(schema='nex.android-modules/1', actions=[row])))
                with self.assertRaises(ValueError):
                    mobile_android.load(manifest)
            row = dict(action='scanner.read', adapter='DemoScanner', result='string')
            manifest.write_text(json.dumps(dict(schema='nex.android-modules/1', actions=[row, row])))
            with self.assertRaises(ValueError):
                mobile_android.load(manifest)
            www = root/'www'
            www.mkdir()
            (www/'index.html').write_text('<head></head>')
            mobile_android.install_client(contract, www)
            self.assertIn('scanner.read', (www/'nex-android.js').read_text())
            self.assertNotIn('scanner.other', (www/'nex-android.js').read_text())
            java = root/'android/app/src/main/java/dev/nex/app'
            java.mkdir(parents=True)
            (java/'MainActivity.java').write_text('class MainActivity extends BridgeActivity {}')
            hashes = mobile_android.install_native(contract, root, 'dev.nex.app')
            self.assertIn('NexModules', hashes['sources_sha256'])
            self.assertIn('registerPlugin(NexModules.class)', (java/'MainActivity.java').read_text())
            self.assertIn('new DemoScanner()', (java/'NexModules.java').read_text())

    def test_harmony_command_line_tools_discovery(self):
        import mobile_harmony
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder).resolve() / 'Huawei tools'
            sdk = root / 'sdk'
            sdk.mkdir(parents=True)
            name = 'hvigorw.bat' if os.name == 'nt' else 'hvigorw'
            cli = root / 'bin' / name
            studio = root / 'tools/hvigor/bin' / name
            for wrapper in (cli, studio):
                wrapper.parent.mkdir(parents=True)
                wrapper.touch()
            with patch.object(mobile_harmony.shutil, 'which', return_value=str(cli)):
                self.assertEqual(mobile_harmony.build_tools({}), (sdk, str(cli)))
            with patch.object(mobile_harmony.shutil, 'which', return_value=None):
                env = {'DEVECO_SDK_HOME': str(sdk)}
                self.assertEqual(mobile_harmony.build_tools(env), (sdk, str(cli)))
                cli.unlink()
                self.assertEqual(mobile_harmony.build_tools(env), (sdk, str(studio)))

    def test_harmony_local_assets_build_and_launch_are_independent(self):
        import mobile_harmony
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            www = root/'www'
            (www/'assets').mkdir(parents=True)
            (www/'index.html').write_text('<script type="module" crossorigin src="./assets/demo.js"></script>')
            (www/'assets/demo.js').write_bytes(b'window.test = 42')
            (www/'THIRD_PARTY_NOTICES.txt').write_text('runtime')
            args = SimpleNamespace(app_id='dev.nex.app', name='Counter', build_hap=False)
            report = {'commands':[]}
            env = {'DEVECO_SDK_HOME':str(root/'absent'), 'PATH':''}
            def unexpected(*args):
                self.fail('unexpected external command')
            with patch.object(mobile_harmony.shutil, 'which', return_value=None):
                mobile_harmony.prepare(root,args,report,env,unexpected,mobile.Failure)
                self.assertEqual(len(report['missing_tools']), 2)
                self.assertTrue(report['project_generated'])
                self.assertFalse(report['native_application_built'] or report['target_executed'])
                project = root / 'harmonyos'
                package = json.loads((project / 'oh-package.json5').read_text())
                hvigor = json.loads((project / 'hvigor/hvigor-config.json5').read_text())
                self.assertEqual(package['modelVersion'], hvigor['modelVersion'])
                main = root/'harmonyos/entry/src/main'
                self.assertNotIn('requestPermissions', json.loads((main/'module.json5').read_text())['module'])
                raw = main/'resources/rawfile/www'
                self.assertIn(base64.b64encode(b'window.test = 42'), (raw/'index.html').read_bytes())
                self.assertEqual(set(report['web_assets']), {'THIRD_PARTY_NOTICES.txt','index.html'})
                args.build_hap = True
                with self.assertRaises(mobile.Failure) as caught:
                    mobile_harmony.prepare(root,args,report,env,unexpected,mobile.Failure)
                self.assertEqual(caught.exception.code,'E_MOBILE_TOOL')
                self.assertFalse(report['native_application_built'] or report['target_executed'])

    def test_harmony_hap_contains_the_checked_client_and_expected_permissions(self):
        import mobile_harmony
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'entry-default-unsigned.hap'
            app_id = 'dev.nex.counter'
            manifest = {'app': {'bundleName': app_id},
                        'module': {'mainElement': 'EntryAbility', 'name': 'entry', 'type': 'entry'}}
            html = 'resources/rawfile/www/index.html'
            files = {html: b'checked', 'ets/modules.abc': b'abc', 'module.json': json.dumps(manifest)}
            assets = {'index.html': hashlib.sha256(files[html]).hexdigest()}

            def check(entries):
                with zipfile.ZipFile(path, 'w') as package:
                    for name, content in entries.items():
                        package.writestr(name, content)
                return mobile_harmony.verify_hap(path, app_id, assets, [])

            self.assertEqual(check(files)['verified_web_assets'], 1)
            manifest['module']['requestPermissions'] = [{'name': 'ohos.permission.INTERNET'}]
            for changes in ({html: b'changed'}, {'resources/rawfile/unrelated.js': b'extra'},
                            {'ets/modules.abc': b''}, {'module.json': json.dumps(manifest)}):
                with self.subTest(keys=list(changes)), self.assertRaises(ValueError):
                    check({**files, **changes})

    def test_harmony_launch_requires_target_install_start_and_process(self):
        import mobile_harmony
        args = SimpleNamespace(app_id='dev.nex.counter', run_hap='127.0.0.1:5555')
        with tempfile.TemporaryDirectory() as folder, patch.object(mobile_harmony.shutil, 'which', return_value='hdc'):
            root = Path(folder)
            path = root / 'app.hap'
            path.write_bytes(b'example')
            responses = ['other-device\n', 'install bundle successfully.', 'start ability successfully.', '123']

            def run(command, cwd, logs, env, label, commands, timeout):
                n = len(commands)
                if n:
                    self.assertEqual(command[1:3], ['-t', args.run_hap])
                stdout, stderr = root / 'stdout', root / 'stderr'
                stdout.write_text(responses[min(n, 3)])
                stderr.write_text('')
                commands.append({'command': command, 'stdout': stdout, 'stderr': stderr})

            def launch():
                report = {'commands': [], 'target_executed': False, 'hap': {path.name: mobile.sha(path)}}
                mobile_harmony.launch(root, root, args, report, {}, run, mobile.Failure)
                return report

            with self.assertRaises(mobile.Failure):
                launch()
            responses[0] += args.run_hap + '\r\n'
            for index in (1, 2, 3):
                saved, responses[index] = responses[index], 'failed'
                with self.subTest(step=index), patch.object(mobile_harmony.time, 'sleep'), self.assertRaises(mobile.Failure):
                    launch()
                responses[index] = saved
            report = launch()
            self.assertTrue(report['target_executed'])
            self.assertEqual(report['installed_hap'], path.name)
            self.assertEqual(report['commands'][-1]['command'][-2:], ['pidof', args.app_id])

    def test_real_url_policy_and_opaque_origins(self):
        result = subprocess.run([os.environ.get('NEX_NODE','node'), str(ROOT/'tests/url_policy.mjs'), str(ROOT/'web/urls.ts')],
                                capture_output=True,text=True,timeout=30)
        self.assertEqual(result.returncode,0,result.stdout+result.stderr)

    def test_unsafe_native_identifiers_labels_and_platforms_rejected(self):
        for value in ('one','a.class','a.while','a.b; touch unsafe','dev.nex/../app','dev.nex-x','dev.\napp','dev.🧠','dev..app','Dev.nex'):
            with self.subTest(value=value), self.assertRaises(mobile.Failure) as caught:
                mobile.configuration(value,'NEX','both')
            self.assertEqual(caught.exception.code,'E_MOBILE_ID')
        for value in ('','  ','x\nname','x\x00name','\ud800','a'*81):
            with self.subTest(label=repr(value)), self.assertRaises(mobile.Failure) as caught:
                mobile.configuration('dev.nex.app',value,'ios')
            self.assertEqual(caught.exception.code,'E_MOBILE_NAME')
        with self.assertRaises(mobile.Failure):mobile.configuration('dev.nex.app','NEX','windows')
        self.assertEqual(mobile.configuration('dev.nex.app','NEX 🧠','both')['appName'],'NEX 🧠')

    def test_existing_and_symlink_outputs_are_preserved(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);output=root/'existing';output.mkdir();marker=output/'keep.txt';marker.write_text('keep')
            args=type('Args',(),dict(app_id='dev.nex.app',name='NEX',platform='ios',directory=str(output)))()
            with self.assertRaises(mobile.Failure) as caught:mobile.generate(args)
            self.assertEqual(caught.exception.code,'E_EXISTS');self.assertEqual(marker.read_text(),'keep')
            symlink=root/'link';symlink.symlink_to(output,target_is_directory=True);args.directory=str(symlink)
            with self.assertRaises(mobile.Failure) as caught:mobile.generate(args)
            self.assertEqual(caught.exception.code,'E_EXISTS');self.assertEqual(marker.read_text(),'keep')

    def test_offline_missing_and_tampered_frameworks_never_become_projects(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);cache=root/'cache';cache.mkdir()
            for name in ('missing','tampered'):
                project=root/name;project.mkdir()
                if name=='tampered':
                    manifest=json.loads((ROOT/'mobile/ios-artifacts.json').read_text())
                    (cache/(manifest['artifacts'][0]['sha256']+'.zip')).write_bytes(b'changed native framework')
                with self.assertRaises(mobile.Failure) as caught:mobile.ios_artifacts(project,cache,True)
                self.assertEqual(caught.exception.code,'E_MOBILE_CACHE')
                self.assertFalse((project/'native-dependencies/capacitor-ios/Package.swift').exists())
                self.assertFalse(any(project.rglob('*.xcframework')))


if __name__ == '__main__':
    unittest.main(verbosity=2)
