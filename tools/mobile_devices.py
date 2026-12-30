"""Opt-in, application-scoped device bindings for checked mobile clients."""
import hashlib
import json
import plistlib
import shutil
from pathlib import Path
import urllib.request

ROOT = Path(__file__).resolve().parents[1] / 'mobile'
ACTIONS = {
    'device': 'info', 'location': 'current track', 'camera': 'photo video',
    'gallery': 'pick', 'audio': 'record play', 'barcode': 'scan',
    'files': 'pick read release', 'share': 'file', 'notifications': 'schedule',
    'push': 'token next', 'background': 'schedule completed', 'bluetooth': 'list',
    'ble': 'scan', 'nfc': 'read', 'usb': 'list', 'biometrics': 'authenticate',
    'secure': 'get put remove', 'sensors': 'acceleration gyroscope compass',
    'haptics': 'vibrate', 'contacts': 'pick', 'calendar': 'add',
    'maps': 'open route geocode', 'gpu': 'affine matmul', 'bulk': 'read write', 'gatt': 'read write',
}
ANDROID = {
    'device': ['ACCESS_NETWORK_STATE'],
    'location': ['ACCESS_FINE_LOCATION', 'ACCESS_COARSE_LOCATION'],
    'audio': ['RECORD_AUDIO'], 'haptics': ['VIBRATE'], 'nfc': ['NFC'],
    'notifications': ['POST_NOTIFICATIONS'], 'push': ['POST_NOTIFICATIONS'],
    'bluetooth': ['BLUETOOTH_CONNECT'], 'gatt':['BLUETOOTH_CONNECT'], 'ble': ['BLUETOOTH_SCAN', 'BLUETOOTH_CONNECT'],
    'biometrics': ['USE_BIOMETRIC'],
}
IOS = {
    'camera': ['NSCameraUsageDescription','NSMicrophoneUsageDescription'],
    'barcode': ['NSCameraUsageDescription'], 'audio': ['NSMicrophoneUsageDescription'],
    'location': ['NSLocationWhenInUseUsageDescription'], 'gallery': ['NSPhotoLibraryUsageDescription'],
    'biometrics': ['NSFaceIDUsageDescription'], 'nfc': ['NFCReaderUsageDescription'],
    'ble': ['NSBluetoothAlwaysUsageDescription'], 'gatt':['NSBluetoothAlwaysUsageDescription'], 'bluetooth': ['NSBluetoothAlwaysUsageDescription'],
    'sensors': ['NSMotionUsageDescription'], 'calendar': ['NSCalendarsWriteOnlyAccessUsageDescription'],
    'contacts': ['NSContactsUsageDescription'],
}
ZXING = '8d8064c1636fdaef7189dd9055c7d59950a8940a12f2293956446ec3c109fd82'


def load(path):
    def unique(items):
        obj = dict(items)
        if len(obj) != len(items):
            raise ValueError('duplicate manifest key')
        return obj
    obj = json.loads(Path(path).read_text(encoding='utf8'), object_pairs_hook=unique)
    if (not isinstance(obj, dict) or set(obj) != {'schema', 'features'}
            or obj['schema'] != 'nex.mobile-features/1' or not isinstance(obj['features'], dict)
            or not obj['features'] or set(obj['features']) - set(ACTIONS)):
        raise ValueError('expected nex.mobile-features/1 with known features')
    for reason in obj['features'].values():
        if (not isinstance(reason, str) or not reason.strip() or len(reason) > 240
                or any(ord(c) < 32 for c in reason)):
            raise ValueError('each feature requires a short, printable purpose')
    return dict(sorted(obj['features'].items()))


def actions(features):
    enabled = {name + '.' + action for name in features for action in ACTIONS[name].split()}
    if set(features) & {'camera','gallery','audio'}:
        enabled.update({'files.release','files.read'})
    return sorted(enabled)


def replace(path, old, new):
    text = path.read_text(encoding='utf8')
    if text.count(old) != 1:
        raise ValueError('unexpected mobile template in ' + path.name)
    path.write_text(text.replace(old, new), encoding='utf8')


def client(public, features, harmony):
    code = (ROOT/'device-bridge.js').read_text(encoding='utf8')
    code = code.replace('/*NEX_ALLOWED*/[]', json.dumps(actions(features)))
    code = code.replace('/*NEX_HARMONY*/false', json.dumps(harmony))
    if harmony:
        code = code.replace('// NEX_HARMONY_PROVIDER', (ROOT/'ark-device.js').read_text(encoding='utf8'))
        tag = '<script>' + code + '</script>'
    else:
        (public/'nex-device.js').write_text(code, encoding='utf8')
        tag = '<script src="./nex-device.js"></script>'
    replace(public/'index.html', '</head>', tag + '</head>')
    return {'features': sorted(features), 'actions': actions(features),
            'bridge_sha256': hashlib.sha256(code.encode()).hexdigest(), 'hosts': {}}


def barcode(cache, offline):
    path = cache / (ZXING + '.jar')
    if not path.is_file():
        if offline:
            raise ValueError('offline cache is missing ZXing Core 3.5.3, SHA256 ' + ZXING)
        url = 'https://repo.maven.apache.org/maven2/com/google/zxing/core/3.5.3/core-3.5.3.jar'
        with urllib.request.urlopen(url, timeout=30) as res:
            data = res.read(1048576)
        if hashlib.sha256(data).hexdigest() != ZXING:
            raise ValueError('unexpected ZXing download')
        cache.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    if path.is_symlink() or hashlib.sha256(path.read_bytes()).hexdigest() != ZXING:
        raise ValueError('invalid ZXing cache')
    return path


def refresh_source(directory, language):
    if directory:
        file = Path(directory)/('NexRefresh.' + language)
        if not file.is_file() or file.is_symlink():
            raise ValueError('missing background handler ' + file.name)
        return file.read_text(encoding='utf8')
    if language == 'swift':
        return 'enum NexRefresh { static func run(_ id: String) async -> Bool { !Task.isCancelled } }\n'
    return ('final class NexRefresh { static boolean run(android.content.Context app, String id) {'
            ' return !Thread.currentThread().isInterrupted(); } }\n')


def android(project, features, app_id, cache, offline, firebase=None, background=None):
    app = project/'android/app'
    main = app/'src/main'
    src = main/'java'/app_id.replace('.', '/')
    manifest = main/'AndroidManifest.xml'
    permissions = sorted({p for name in features for p in ANDROID.get(name, [])})
    decl = []
    for perm in permissions:
        flag = ' android:usesPermissionFlags="neverForLocation"' if perm == 'BLUETOOTH_SCAN' else ''
        decl.append('    <uses-permission android:name="android.permission.' + perm + '"' + flag + ' />')
    if 'bluetooth' in features or 'gatt' in features:
        decl.append('    <uses-permission android:name="android.permission.BLUETOOTH" android:maxSdkVersion="30" />')
    if 'bulk' in features:
        decl.append('    <uses-feature android:name="android.hardware.usb.host" android:required="false" />')
    replace(manifest, '</manifest>', '\n'.join(decl) + '\n</manifest>')
    if 'extends BridgeActivity {}' in (src/'MainActivity.java').read_text():
        replace(src/'MainActivity.java', 'extends BridgeActivity {}', '''extends BridgeActivity {
    @Override public void onCreate(android.os.Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
    }
}''')
    replace(src/'MainActivity.java', 'super.onCreate(savedInstanceState);',
            'registerPlugin(NexDevice.class);\n        super.onCreate(savedInstanceState);')
    services = []
    extra = []
    code = (ROOT/'NexDevice.java.in').read_text(encoding='utf8')
    code = code.replace('/*NEX_ALLOWED*/', ', '.join(map(json.dumps, actions(features))))
    if 'barcode' in features:
        (app/'libs').mkdir(exist_ok=True)
        shutil.copyfile(barcode(cache, offline), app/'libs/zxing-core-3.5.3.jar')
        code = code.replace('/*NEX_BARCODE*/', (ROOT/'Barcode.java.inc').read_text())
        notice = project/'www/NEX_ZXING_NOTICE.txt'
        notice.write_text('ZXing Core 3.5.3, Copyright ZXing authors. https://github.com/zxing/zxing\n' +
                          (ROOT/'APACHE-2.0.txt').read_text())
    if 'background' in features:
        extra.append('NexJob')
        services.append('<service android:name=".NexJob" android:exported="false" android:permission="android.permission.BIND_JOB_SERVICE" />')
        code = code.replace('/*NEX_JOB*/', 'case "background.schedule": return NexJob.schedule(ctx, id, data);')
    if 'notifications' in features:
        extra.append('NexAlarm')
        services.append('<receiver android:name=".NexAlarm" android:exported="false" />')
        code = code.replace('/*NEX_ALARM*/', 'case "notifications.schedule": return NexAlarm.schedule(ctx, data);')
    if 'push' in features:
        if not firebase:
            raise ValueError('Android push requires --android-firebase-config google-services.json')
        config = json.loads(Path(firebase).read_text(encoding='utf8'))
        if not any(x.get('client_info',{}).get('android_client_info',{}).get('package_name') == app_id
                   for x in config.get('client', [])):
            raise ValueError('Firebase client does not match the app ID')
        shutil.copyfile(firebase, app/'google-services.json')
        with (app/'build.gradle').open('a') as f:
            f.write("\ndependencies { implementation 'com.google.firebase:firebase-messaging:24.1.2' }\n")
        services.append('<service android:name=".NexPush" android:exported="false"><intent-filter>'
                        '<action android:name="com.google.firebase.MESSAGING_EVENT"/></intent-filter></service>')
        extra.append('NexPush')
        code = code.replace('/*NEX_PUSH*/', 'case "push.token": return NexPush.token();')
    replace(manifest, '</application>', '\n        '.join(services) + '\n    </application>')
    prefix = 'package ' + app_id + ';\n\n'
    if 'background' in features:
        (src/'NexRefresh.java').write_text(prefix+refresh_source(background,'java'), encoding='utf8')
    if 'gpu' in features:
        extra.append('NexCompute')
        code = code.replace('/*NEX_GPU*/', 'case "gpu.affine": case "gpu.matmul": return NexCompute.run(action,data);')
    (src/'NexDevice.java').write_text(prefix + code, encoding='utf8')
    for name in extra:
        (src/(name+'.java')).write_text(prefix+(ROOT/(name+'.java.in')).read_text(), encoding='utf8')
    return {'permissions': permissions, 'backend': 'Android', 'native_modules': ['NexDevice', *extra],
            'barcode_sha256': ZXING if 'barcode' in features else None}


def ios(project, features, app_id, background=None):
    app = project/'ios/App/App'
    plist = app/'Info.plist'
    values = plistlib.loads(plist.read_bytes())
    purposes = {}
    for name, reason in features.items():
        for key in IOS.get(name, []):
            purposes[key] = (purposes.get(key,'') + ' ' + reason).strip()
    values.update(purposes)
    if 'background' in features:
        values['BGTaskSchedulerPermittedIdentifiers'] = [app_id+'.nex.refresh']
        values['UIBackgroundModes'] = ['fetch']
    plist.write_bytes(plistlib.dumps(values))
    entitlements = {}
    if 'nfc' in features:
        entitlements['com.apple.developer.nfc.readersession.formats'] = ['NDEF']
    if 'push' in features:
        entitlements['aps-environment'] = 'development'
    if entitlements:
        (app/'Nex.entitlements').write_bytes(plistlib.dumps(entitlements))
        pbx = app.parent/'App.xcodeproj/project.pbxproj'
        text = pbx.read_text()
        needle = 'INFOPLIST_FILE = App/Info.plist;'
        if needle not in text:
            raise ValueError('Xcode settings missing')
        pbx.write_text(text.replace(needle, needle+'\n\t\t\t\tCODE_SIGN_ENTITLEMENTS = App/Nex.entitlements;'))
    replace(app/'Base.lproj/Main.storyboard', 'customClass="CAPBridgeViewController" customModule="Capacitor"',
            'customClass="NexViewController" customModule="App" customModuleProvider="target"')
    delegate = app/'AppDelegate.swift'
    replace(app/'SceneDelegate.swift', 'rootViewController = CAPBridgeViewController()',
            'rootViewController = NexViewController()')
    if 'push' in features:
        replace(delegate, '// Override point for customization after application launch.',
                'UNUserNotificationCenter.current().delegate = self\n        // Override point for customization after application launch.')
    if 'background' in features:
        replace(delegate, '// Override point for customization after application launch.',
                'NexDevice.registerBackground()')
    if 'push' in features:
        with delegate.open('a') as f:
            f.write((ROOT/'NexPush.swift.inc').read_text())
    code = (ROOT/'NexDevice.swift.in').read_text(encoding='utf8')
    code = code.replace('/*NEX_ALLOWED*/', ', '.join(map(json.dumps, actions(features))))
    if 'gpu' in features:
        code = code.replace('/*NEX_GPU*/', (ROOT/'NexCompute.swift.inc').read_text())
        code = code.replace('/*NEX_DISPATCH*/','case "gpu.affine", "gpu.matmul": compute(call, data)')
    with delegate.open('a', encoding='utf8') as f:
        f.write('\n' + code)
        f.write('\n' + refresh_source(background,'swift'))
    return {'purpose_keys': sorted(purposes), 'entitlements': sorted(entitlements),
            'backend': 'iOS', 'unsupported': sorted(set(features) & {'usb','bulk'})}



def harmony(project, features):
    main = project/'entry/src/main'
    page = main/'ets/pages/Index.ets'
    supported = {'device','camera','gallery','files','haptics','sensors','barcode','location','gpu'}
    selected = {key: value for key, value in features.items() if key in supported}
    native = [a for a in actions(selected) if not a.startswith('gpu.')]
    purposes = {'haptics': ['VIBRATE'], 'sensors':['ACCELEROMETER','GYROSCOPE'],
                'location': ['APPROXIMATELY_LOCATION','LOCATION']}
    requests = []
    strings = []
    for name in selected:
        for suffix in purposes.get(name, []):
            permission = 'ohos.permission.' + suffix
            entry = {'name': permission}
            if name == 'location':
                key = 'purpose_' + suffix.lower()
                strings.append({'name':key, 'value':features[name]})
                entry.update(reason='$string:'+key, usedScene={'abilities':['EntryAbility'],'when':'inuse'})
            requests.append(entry)
    if requests:
        module = main/'module.json5'
        obj = json.loads(module.read_text())
        obj['module']['requestPermissions'] = requests
        module.write_text(json.dumps(obj,ensure_ascii=False,indent=2)+'\n')
    if strings:
        (main/'resources/base/element/string.json').write_text(json.dumps({'string':strings},ensure_ascii=False,indent=2)+'\n')
    if native:
        code = (ROOT/'NexArk.ets.in').read_text().replace('/*NEX_ALLOWED*/', ', '.join(map(json.dumps,native)))
        (page.parent/'NexArk.ets').write_text(code)
        replace(page, '@Entry', '''import { common } from '@kit.AbilityKit';
import { NexArk } from './NexArk';

@Entry''')
        replace(page, '  build() {', '''  private devices: NexArk = new NexArk();

  aboutToAppear(): void {
    this.devices.context = this.getUIContext().getHostContext() as common.UIAbilityContext;
  }

  build() {''')
        replace(page, '        .fileAccess(false)', '''        .fileAccess(false)
        .javaScriptProxy({object:this.devices, name:'NexArk', methodList:['begin','take','stop'], controller:this.controller})''')
    return {'backend':'ArkWeb', 'unsupported':sorted(set(features)-supported),
            'permissions':[r['name'] for r in requests], 'native_actions':native}
