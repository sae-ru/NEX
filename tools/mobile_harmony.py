"""Stage-model HarmonyOS 5 (API 12) application with local ArkWeb assets."""
import base64
import hashlib
import re
import json
import os
from pathlib import Path
import shutil
import time
import zipfile


MODEL_VERSION = '5.0.0'


def write(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    if not isinstance(value, str):
        value = json.dumps(value, ensure_ascii=False, indent=2)
    path.write_text(value.rstrip() + '\n', encoding='utf-8')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def local_page(public):
    """An opaque rawfile origin cannot reliably fetch a sibling ES module.
    Embed the generated entry points without changing any of their bytes.
    Separate documents, pictures and runtime attribution remain local files.
    """
    page = (public / 'index.html').read_text(encoding='utf-8')
    if 'rel="modulepreload"' in page:
        raise ValueError('offline HarmonyOS currently requires a single JS bundle')
    embedded = set()

    def inline(match):
        key = match['key']
        path = public / key
        if path.is_symlink() or not path.is_file() or path.resolve().parent != public.resolve() / 'assets':
            raise ValueError('expected a local Vite asset')
        mime = 'text/javascript' if key.endswith('.js') else 'text/css'
        data = base64.b64encode(path.read_bytes()).decode('ascii')
        embedded.add(key)
        return match['prefix'].replace(' crossorigin', '') + '="data:' + mime + ';base64,' + data + '"'

    page = re.sub(r'(?P<prefix><(?:script|link)\b[^>]*?\s(?:src|href))="\./(?P<key>assets/[a-zA-Z0-9_.-]+\.(?:css|js))"',
                  inline, page)
    if not any(key.endswith('.js') for key in embedded):
        raise ValueError('expected a local JavaScript entry in relative-asset mode')
    return page, embedded


def generate(root, app_id, name):
    app = root / 'AppScope'
    entry = root / 'entry'
    main = entry / 'src/main'
    base = main / 'resources/base'
    write(root / 'build-profile.json5', {
        'app': {'products': [{'name': 'default', 'compatibleSdkVersion': '5.0.0(12)',
                              'targetSdkVersion': '5.0.0(12)', 'runtimeOS': 'HarmonyOS'}],
                'buildModeSet': [{'name': 'debug'}, {'name': 'release'}]},
        'modules': [{'name': 'entry', 'srcPath': './entry',
                     'targets': [{'name': 'default', 'applyToProducts': ['default']}]}]})
    write(root / 'hvigor/hvigor-config.json5', {'modelVersion': MODEL_VERSION, 'dependencies': {}})
    for folder, task in ((root, 'appTasks'), (entry, 'hapTasks')):
        write(folder / 'hvigorfile.ts', "import { " + task + " } from '@ohos/hvigor-ohos-plugin';\n"
              "export default { system: " + task + ", plugins: [] };")
        package = {'name': 'entry' if folder == entry else 'nex-app', 'version': '1.0.0', 'dependencies': {}}
        if folder == root:
            package['modelVersion'] = MODEL_VERSION
        write(folder / 'oh-package.json5', package)
    write(entry / 'build-profile.json5', {'apiType': 'stageMode', 'targets': [{'name': 'default'}]})
    write(app / 'app.json5', {'app': {'bundleName': app_id, 'vendor': 'NEX',
        'versionCode': 1, 'versionName': '1.0.0', 'icon': '$media:app_icon', 'label': '$string:app_name'}})
    write(app / 'resources/base/element/string.json', {'string': [{'name': 'app_name', 'value': name}]})
    write(app / 'resources/base/media/app_icon.svg',
          '<svg width="108" height="108" xmlns="http://www.w3.org/2000/svg">'
          '<rect width="108" height="108" fill="#134a55"/>'
          '<path d="M28 82V26L80 82V26" fill="none" stroke="white" stroke-width="11"/></svg>')
    write(main / 'module.json5', {'module': {
        'name': 'entry', 'type': 'entry', 'mainElement': 'EntryAbility', 'deviceTypes': ['phone', 'tablet'],
        'deliveryWithInstall': True, 'installationFree': False, 'pages': '$profile:main_pages',
        'abilities': [{'name': 'EntryAbility', 'srcEntry': './ets/entryability/EntryAbility.ets',
                       'icon': '$media:app_icon', 'label': '$string:app_name',
                       'startWindowIcon': '$media:app_icon', 'startWindowBackground': '$color:start_window_background',
                       'exported': True, 'skills': [{'entities': ['entity.system.home'],
                                                    'actions': ['action.system.home']}]}]}})
    write(base / 'profile/main_pages.json', {'src': ['pages/Index']})
    write(base / 'element/color.json', {'color': [{'name': 'start_window_background', 'value': '#FFFFFF'}]})
    write(main / 'ets/entryability/EntryAbility.ets', """import { UIAbility } from '@kit.AbilityKit';
import { window } from '@kit.ArkUI';

export default class EntryAbility extends UIAbility {
  onWindowStageCreate(stage: window.WindowStage): void {
    try {
      stage.loadContent('pages/Index', (error) => {
        if (error.code) {
          console.error('Cannot load NEX page: ' + error.message);
        }
      });
    } catch (error) {
      console.error('Cannot open NEX window: ' + String(error));
    }
  }
}""")
    write(main / 'ets/pages/Index.ets', """import { webview } from '@kit.ArkWeb';

@Entry
@Component
struct Index {
  private controller: webview.WebviewController = new webview.WebviewController();

  build() {
    Column() {
      Web({ src: $rawfile('www/index.html'), controller: this.controller })
        .javaScriptAccess(true)
        .domStorageAccess(true)
        .fileAccess(false)
        .width('100%')
        .height('100%')
    }.width('100%').height('100%')
  }
}""")
    public = root.parent / 'www'
    assets = main / 'resources/rawfile/www'
    page, embedded = local_page(public)
    hashes = {}
    for source in sorted(public.rglob('*')):
        if source.is_symlink():
            raise ValueError('unexpected asset symlink')
        if not source.is_file():
            continue
        key = source.relative_to(public).as_posix()
        if key in embedded:
            continue
        if source.suffix.lower() in {'.nex', '.map', '.ts', '.tsx', '.ets'}:
            raise ValueError('development file in release output')
        destination = assets / key
        destination.parent.mkdir(parents=True, exist_ok=True)
        if key == 'index.html':
            destination.write_bytes(page.encode('utf-8'))
        else:
            shutil.copyfile(source, destination)
        hashes[key] = digest(destination)
        expected = hashlib.sha256(page.encode('utf-8')).hexdigest() if key == 'index.html' else digest(source)
        if hashes[key] != expected:
            raise ValueError('web asset changed during copy')
    if not {'index.html', 'THIRD_PARTY_NOTICES.txt'} <= hashes.keys():
        raise ValueError('missing index or runtime notices')
    return hashes


def build_tools(env):
    """Find the SDK and wrapper in a standalone CLI or DevEco Studio installation."""
    configured = env.get('DEVECO_SDK_HOME') or env.get('HARMONYOS_SDK_HOME')
    wrapper = shutil.which('hvigorw', path=env.get('PATH'))
    sdk = Path(configured or '/Applications/DevEco-Studio.app/Contents/sdk')
    if wrapper and not configured:
        # The standalone wrapper normally sets DEVECO_SDK_HOME itself. Resolve
        # it here as well so generation-only reports describe the same tools.
        adjacent = Path(wrapper).resolve().parents[1] / 'sdk'
        if adjacent.is_dir():
            sdk = adjacent
    sdk = sdk.resolve()
    filename = 'hvigorw.bat' if os.name == 'nt' else 'hvigorw'
    if configured or not wrapper:
        for folder in ('bin', 'tools/hvigor/bin'):
            sibling = sdk.parent / folder / filename
            if sibling.is_file():
                return sdk, str(sibling)
    return sdk, wrapper


def verify_hap(path, app_id, assets, permissions):
    """Check the final package, after Hvigor has processed the Stage project."""
    prefix = 'resources/rawfile/'
    with zipfile.ZipFile(path) as archive:
        names = [member.filename for member in archive.infolist() if not member.is_dir()]
        if len(names) != len(set(names)):
            raise ValueError('duplicate HAP entries')
        if 'module.json' not in names or 'ets/modules.abc' not in names or not archive.getinfo('ets/modules.abc').file_size:
            raise ValueError('missing module manifest or ArkTS bytecode')
        manifest = json.loads(archive.read('module.json'))
        app = manifest['app']
        module = manifest['module']
        if (app['bundleName'] != app_id or module['name'] != 'entry' or
                module['type'] != 'entry' or module['mainElement'] != 'EntryAbility'):
            raise ValueError('HAP does not match the requested application')
        requested = sorted(row['name'] for row in module.get('requestPermissions', []))
        if requested != sorted(permissions):
            raise ValueError('HAP permissions differ from the feature manifest')
        expected = {prefix + 'www/' + key: value for key, value in assets.items()}
        if {name for name in names if name.startswith(prefix)} != set(expected):
            raise ValueError('HAP raw files differ from the checked client')
        for name, checksum in expected.items():
            with archive.open(name) as stream:
                sha = hashlib.sha256()
                for chunk in iter(lambda: stream.read(1024 * 1024), b''):
                    sha.update(chunk)
            if sha.hexdigest() != checksum:
                raise ValueError('changed web asset in HAP: ' + name)
        return {'bundle_name': app_id, 'compile_sdk': app.get('compileSdkVersion'),
                'verified_web_assets': len(expected), 'permissions': requested}


def launch(output, sdk, args, report, env, run, failure):
    hdc = shutil.which('hdc', path=env.get('PATH'))
    if not hdc:
        binary = sdk / 'default/openharmony/toolchains' / ('hdc.exe' if os.name == 'nt' else 'hdc')
        if not binary.is_file():
            report['missing_tools'].append('hdc')
            raise failure('E_MOBILE_TOOL', 'missing hdc for --run-hap')
        hdc = str(binary)

    def command(label, *argv, timeout=30):
        run([hdc, *argv], output, output / 'logs', env, label, report['commands'], timeout=timeout)
        entry = report['commands'][-1]
        return '\n'.join(Path(entry[key]).read_text(encoding='utf-8', errors='replace')
                         for key in ('stdout', 'stderr'))

    # Never let hdc pick an arbitrary connected device. It can report a
    # transport or install error in its text even when its exit status is zero.
    if args.run_hap not in command('hdc-list', 'list', 'targets').splitlines():
        raise failure('E_MOBILE_TARGET', 'requested target is absent from hdc list targets')
    target = ['-t', args.run_hap]
    paths = list(report['hap'])
    signed = [name for name in paths if name.endswith('-signed.hap')]
    if len(signed or paths) != 1:
        raise failure('E_MOBILE_PROTOCOL', 'ambiguous entry HAP for installation')
    name = (signed or paths)[0]
    path = output / name
    if digest(path) != report['hap'][name]:
        raise failure('E_MOBILE_INTEGRITY', 'HAP changed before installation')
    installed = command('hdc-install', *target, 'install', str(path), timeout=120)
    if 'install bundle successfully' not in installed.lower():
        raise failure('E_MOBILE_TARGET', 'HDC did not confirm installation; check signing and the install log')
    report['installed_hap'] = name
    started = command('hdc-start', *target, 'shell', 'aa', 'start', '-b', args.app_id, '-a', 'EntryAbility')
    if 'start ability successfully' not in started.lower():
        raise failure('E_MOBILE_TARGET', 'EntryAbility launch was not confirmed')
    for attempt in range(6):
        if attempt:
            time.sleep(0.5)
        pids = command('hdc-process', *target, 'shell', 'pidof', args.app_id).strip()
        if re.fullmatch(r'[1-9][0-9]*(?:\s+[1-9][0-9]*)*', pids):
            report['target_executed'] = True
            return
    raise failure('E_MOBILE_TARGET', 'application process not found after launch')


def prepare(output, args, report, env, run, failure):
    project = output / 'harmonyos'
    assets = generate(project, args.app_id, args.name)
    permissions = []
    if getattr(args, 'mobile_features', None):
        import mobile_devices
        features = mobile_devices.load(args.mobile_features)
        if mobile_devices.actions(features) != report['devices']['actions']:
            raise failure('E_MOBILE_INPUT', 'mobile features changed during generation')
        host = mobile_devices.harmony(project, features)
        report['devices']['hosts']['harmonyos'] = host
        permissions = host['permissions']
    sdk, hvigor = build_tools(env)
    missing = []
    if not sdk.is_dir():
        missing.append('DevEco HarmonyOS SDK API 12+ (DEVECO_SDK_HOME)')
    if not hvigor:
        missing.append('hvigorw')
    report.update(platforms=['harmonyos'], project_files={'harmonyos': 'harmonyos'},
                  web_assets=assets, project_generated=True, capacitor_version=None, capacitor_cli_version=None,
                  missing_tools=missing, build_requested=args.build_hap, native_archive_target=False,
                  native_application_built=False, target_executed=False, requested_permissions=permissions)
    if args.build_hap:
        if missing:
            raise failure('E_MOBILE_TOOL', 'missing ' + ', '.join(missing))
        env['DEVECO_SDK_HOME'] = str(sdk.resolve())
        run([hvigor, 'assembleHap', '--mode', 'module', '-p', 'product=default',
             '-p', 'module=entry@default', '-p', 'buildMode=debug', '--no-daemon'], project,
            output / 'logs', env, 'assemble-hap', report['commands'])
        archives = {}
        checks = {}
        for path in sorted((project / 'entry/build/default/outputs/default').glob('*.hap')):
            name = path.relative_to(output).as_posix()
            if path.is_symlink() or not path.is_file():
                raise failure('E_MOBILE_PROTOCOL', 'expected a HAP file: ' + name)
            try:
                checks[name] = verify_hap(path, args.app_id, assets, permissions)
            except (OSError, ValueError, KeyError, TypeError, zipfile.BadZipFile) as error:
                raise failure('E_MOBILE_INTEGRITY', f'invalid {name}: {error}') from error
            archives[name] = digest(path)
        if not archives:
            raise failure('E_MOBILE_PROTOCOL', 'Hvigor produced no debug HAP')
        report.update(native_application_built=True, hap=archives, hap_checks=checks)
        if getattr(args, 'run_hap', None) is not None:
            launch(output, sdk, args, report, env, run, failure)
    report['ok'] = True
