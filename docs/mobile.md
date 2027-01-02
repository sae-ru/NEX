# Mobile projects

The [SDK 2.9 starter](sdk29.md#offline-delivery-and-android) includes a durable
foreground queue for an Android WebView. The web API origin is part of the trusted build configuration.

## SDK 2.8 device APIs

Use [std/mobile.nex](../lib/mobile.nex) for typed command construction and
[the device example](../examples/mobile-device/main.nex) for a working NEX
screen. It computes a vector and a matrix product on startup. GPS, camera
and haptics wait for button presses. The [feature manifest](../examples/mobile-device/features.json)
is the application's list of allowed operations and permission purposes.
Without this option the generator adds no device bridge.

```sh
nex find "mobile GPS" --limit 1
nex find "mobile GPU matmul" --limit 1
nex describe --field mobile_project_generation.mobile_devices --json
nex test examples/mobile-device/main.nex --target web --json

python3 -B tools/mobile_project.py examples/mobile-device/main.nex \
  --nex build/nex --platform hyperos --directory build/phone \
  --app-id dev.nex.devices --name Devices --artifact-cache build/mobile-cache \
  --mobile-features examples/mobile-device/features.json
(cd build/phone/android && ./gradlew :app:assembleDebug)
```

Use a fresh output directory for each invocation. The `hyperos` profile
targets Android-compatible Xiaomi phones. It produces a Gradle project and
records `xiaomi-hyperos-android` in the report. `android`, `ios`, `both` and
`harmonyos` select other hosts. Xcode builds the generated iOS project.
Signing and a test on the manufacturer's device are separate steps.
No Xiaomi services, Xiaomi account or private system APIs are required to
run the example. Phone power management and permission settings can affect
delivery of background jobs. Test those on the intended firmware.

### Request and response

A call such as `phone::location("fix1")` creates a `net::Command`. Return it
from the app's `commands` function. In `update`, handle
`mobile:location.current` with `phone::reply<phone::Position>(e, phone::location("fix1"))`.
Use the same request ID for matching, and a fresh ID for the next operation.
The app receives `mobile:ready` when the bridge attaches. Constructing a command
alone never starts a sensor. The generated native hosts request access when an
operation needs it. OS decisions can produce `E_MOBILE_DENIED`,
`E_MOBILE_CANCELLED`, `E_MOBILE_UNAVAILABLE` or `E_MOBILE_TIMEOUT`.
Invalid inputs can produce `E_MOBILE_RANGE` or `E_MOBILE_FORMAT`.
Never put credentials or sensor values in request IDs.

Up to 16 commands can be pending. Serialize interactive operations. A host
may report `E_MOBILE_BUSY` while a dialog or sensor is active. Calling
`cancel(id)` stops delivery and requests cancellation. A system screen,
a submitted job or a peripheral write may already be running. Use the
separate Android inbox below for results that require explicit acknowledgement
after recreation. Ordinary device replies belong to the current WebView.

### Feature reference

The [API reference](stdlib-api.md#stdmobile) contains full signatures. The
third column is the type argument to `reply`. Prefix SDK types with your
mobile import alias. Permissions are requested for the selected groups only.
Use a short explanation for every group in the manifest, for example
`{"schema":"nex.mobile-features/1","features":{"location":"Show my position on the map."}}`.

| Feature | NEX commands | Reply and behavior |
|---|---|---|
| `device` | `device` | `Device` with model, OS, battery fraction (−1 when unknown) and network path state. It does not probe an external site. |
| `location` | `location`, `track` | `Position` in degrees with accuracy in metres. Tracking requests a foreground fix every 1–3600 seconds, specified in milliseconds. Stop with `cancel`. |
| `camera`, `gallery` | `photo`, `video`, `gallery` | `Media`. Android delegates capture to the system camera. iOS uses a native picker. |
| `barcode` | `scan` | `str`. Android decodes a captured frame with ZXing Core 3.5.3, iOS uses Vision. |
| `audio` | `record`, `play` | `Media` for 1–60 seconds of AAC recording, `bool` on playback completion. |
| `files`, `share` | `pick_file`, `read_chunk`, `release`, `share` | `Media`, Base64 `str`, `bool`, `bool`. Camera, gallery and audio also allow reading and releasing their handles. A share sheet does not prove delivery. |
| `notifications` | `notify` | `bool` on scheduling. Inexact delivery, delay in seconds. |
| `push` | `push_token`, `push_next` | `str` and `Notice`. Last received message only. See provider setup below. |
| `background` | `background`, `completed` | `bool`. Request a native wakeup, then query completion by the job ID. |
| `bluetooth`, `ble` | `bluetooth`, `ble_scan` | `list<Peripheral>`. Android lists paired devices. iOS lists connected Battery/Device Information services. A BLE scan lasts five seconds. Android scanning requires API 31+. |
| `gatt` | `ble_read`, `ble_write` | Base64 `str` or acknowledged `bool`. Supply the platform device ID and full service and characteristic UUIDs. Writes are limited to 20 bytes. |
| `usb`, `bulk` | `usb`, `usb_read`, `usb_write` | Android USB host only. List devices, read Base64 or obtain the actual `i64` written. Specify interface index and bulk endpoint address. Maximum 16 KiB, five-second transfer timeout. The system controls device permission. |
| `nfc` | `nfc_read` | Base64 `str` with the first NDEF payload. Requires NFC hardware, an NDEF tag and iOS signing capability on Apple devices. |
| `biometrics` | `authenticate` | `bool` after the OS biometric prompt. Requires enrolled biometrics, Android API 28+ or a supported Apple device. |
| `secure` | `secret_get`, `secret_put`, `secret_remove` | `str` or `bool`. Uses Keychain on iOS and an Android Keystore key with AES-GCM. Use short alphanumeric keys with optional dots, hyphens and underscores. |
| `sensors`, `haptics` | `acceleration`, `gyroscope`, `compass`, `vibrate` | `Vector` in m/s² or rad/s, heading in degrees or `bool` for haptic requests. |
| `contacts`, `calendar` | `contact`, `calendar` | `Contact` chosen by the user or `bool` for the calendar editor. Times use Unix milliseconds. Android confirms launching the editor. |
| `maps` | `map`, `route`, `geocode` | `bool` for opening a map or route and `Position` for an address. External apps and geocoding services may need connectivity. |
| `gpu` | `gpu_affine`, `gpu_matmul` | `Compute` includes backend, renderer and numeric output. |

Media handles are local to the current process. Send the handle between
operations and use `read_chunk` only when the client needs bytes. Read at most
65,536 bytes per call, advance by the number of decoded bytes, and stop at
an empty string. Release handles after use. A session holds at most 64.
Never assume the device has a particular sensor, camera or USB host.

### GPU execution

`gpu_affine` computes `x * scale + bias` on up to 16,384 values.
`gpu_matmul` multiplies two row-major matrices. Each dimension must be 1–96.
The command body may contain at most 512 KiB of UTF-8. The phone computes
in float32 and the bridge returns a list of f64. Expect rounding at float32
precision. The Android vector path uses a compute shader on ES 3.1 and
transform feedback on ES 3.0. Matrix multiplication uses transform feedback
with two float textures. iOS uses Metal compute pipelines. ArkWeb uses WebGL2.
A renderer may itself be an emulator or a software driver. This interface
serializes small arrays and does not offer resident tensors, arbitrary kernels,
zero-copy media or mobile neural network inference.

### Deployment requirements

- Use the purpose text in the [manifest](../examples/mobile-device/features.json)
  to explain each requested permission to users. The client and native host
  both check the action list. Keep generated capabilities minimal.
- Keep Xcode's local signing enabled for simulator tests of Keychain. On
  the iOS 27.1 simulator the unsigned probe could launch and run Metal, but
  Keychain writes returned false. Building with `CODE_SIGN_IDENTITY=-` for
  the simulator allowed the same test to store, read and delete a value.
  A physical iPhone needs its own provisioning and signing configuration.
- For a quick device check, the example expects the vector `[3, -3, 7]`
  and the flattened matrix `[22, 28, 7, 8]`. The Camera button reports
  the MIME type and releases its temporary media handle. GPS uses the
  foreground position. An emulator may use software graphics or simulated
  sensors. Recheck permissions, background delivery and GPU performance
  on a physical phone before deployment.
- Android barcode builds use a checksum-pinned [ZXing](https://github.com/zxing/zxing)
  archive. For offline use, first generate once with a populated artifact cache.
  The generator includes the Apache notice. The optional FCM dependency is
  resolved separately by Gradle.
- Android push requires your own `--android-firebase-config google-services.json`
  for the application ID. iOS needs APNs and a matching profile. Generated
  entitlements default to development. Both adapters expose a token and the
  latest received notice. The application backend sends notifications.
  Use the [Firebase guide](https://firebase.google.com/docs/cloud-messaging/android/get-started)
  and [Apple notification documentation](https://developer.apple.com/documentation/usernotifications).
- Background jobs use Android JobScheduler or iOS BGAppRefreshTask. Scheduling
  is best effort. The default job records a wakeup. For custom work, pass a
  trusted `--mobile-background DIR`. Provide a package-free `NexRefresh.java`
  with `static boolean run(android.content.Context app, String id)` and/or a
  `NexRefresh.swift` defining `enum NexRefresh` with
  `static func run(_ id: String) async -> Bool`. Return true for completed
  work, respect cancellation, and keep handlers short and idempotent. iOS
  accepts one pending refresh. The WebView does not run continuously.
- HarmonyOS is experimental. The generated ArkTS bridge covers device details,
  foreground location, camera and gallery pickers, scan, files, sensors and
  haptics. The host is offline. `devices.hosts.harmonyos.unsupported` lists
  other groups. Hvigor built the device example as a debug HAP. Its native
  device actions still need testing on hardware. The WebGL2 check ran in
  Chromium. The [offline counter check](#harmonyos-emulator-results) ran in
  ArkWeb on the Huawei emulator.

For the exact platform rules see [Android location permissions](https://developer.android.com/develop/sensors-and-location/location/permissions),
[USB host](https://developer.android.com/develop/connectivity/usb/host),
[Metal](https://developer.apple.com/documentation/metal/performing-calculations-on-a-gpu)
and [HarmonyOS permissions](https://developer.huawei.com/consumer/en/doc/harmonyos-guides-V5/request-user-authorization-V5/).


## Platform projects

Use the local web build of a language 0.30 application in a native container.
Android and iOS use Capacitor. HarmonyOS 5+ uses a separate ArkTS Stage project
with ArkWeb. The examples below run from the repository root. Use a built
`nex`, Node 22+, npm and an empty output path. When using an installation,
run the helper from its `share/nex/tools` directory and pass a full path to
the installed compiler.

### Android actions and redelivery

The [scanner example](../examples/mobile-scanner) declares one action in
[android.json](../examples/mobile-scanner/android.json). Its Java adapter returns
a test string asynchronously without using a camera. Use trusted native sources.
NEX never grants additional Android permissions from a module name.

```sh
python3 -B tools/mobile_android.py examples/mobile-scanner/android.json \
  --output examples/mobile-scanner/android_api.nex
python3 -B tools/mobile_project.py examples/mobile-scanner/main.nex \
  --nex build/nex --directory build/scanner --platform android \
  --app-id dev.nex.scanner --name Scanner --artifact-cache build/mobile-cache \
  --android-modules examples/mobile-scanner/android.json
(cd build/scanner/android && ./gradlew assembleDebug)
```

Declare each action as `module.operation` with an adapter class name and a
result of `string`, `bool` or `i32`. The class lives beside the manifest in a
same-named Java file. The generator supplies the package statement. Regenerate
the checked NEX API after changing the contract. Commit the manifest, the Java
adapter, the generated NEX declarations and the client sources together.
Regeneration of the Android project reads this manifest each time. Capabilities
are checked in both the browser transport and the generated Capacitor plugin.

1. Return `device::scanner_read("demo-1")` from the client's `commands`.
   Use a unique request ID for each independent operation.
2. Handle `android:scanner.read` in `update`. Decode with
   `device::scanner_read_reply(event)`. A valid reply contains the request ID,
   delivery number and typed result. The three failure codes are
   `E_ANDROID_DENIED`, `E_ANDROID_CANCELLED` and `E_ANDROID_UNAVAILABLE`.
3. Persist application changes idempotently, keyed by the request ID.
   Acknowledge the current delivery with `device::scanner_read_ack(reply)`.
   The example leaves the acknowledgement to **Confirm** so that a restart
   before confirmation can exercise redelivery. A transport failure before
   acceptance has delivery zero and needs no acknowledgement.

The private application inbox retains up to 64 unacknowledged requests.
Completed results survive WebView recreation and process restarts. A duplicate
unacknowledged ID for the same action does not start the adapter again. A new
view has a fresh session. A stale session or delivery cannot consume its reply.
If the process dies during a pending action, the next session receives
`unavailable`. The adapter never automatically repeats a user action.

A user-started Android service can pass a terminal event to the adapter via a
bound callback. Keep the completion in application scope and call
`done.finish("ok", value)` once. Bind and unbind in the host, supply the service
declaration, request permissions and manage the foreground notification there.
Use a separate request ID per event. The inbox holds one result per request.
A permanent event subscription and platform service lifecycle are outside
this API. See [Capacitor custom Android code](https://capacitorjs.com/docs/v8/android/custom-code).

### HarmonyOS 5+ offline project

```sh
python3 -B tools/mobile_project.py examples/mobile-counter/main.nex \
  --nex build/nex --directory build/counter --platform harmonyos \
  --app-id dev.nex.counter --name Counter --artifact-cache build/mobile-cache
```

Open `build/counter/harmonyos` in DevEco Studio. The generated Stage application
targets HarmonyOS API 12. The [counter](../examples/mobile-counter/main.nex)
starts at 0 and advances to 1 on **+**. It needs no network access or
permissions. Only the reachable release web output and notices go into
`entry/src/main/resources/rawfile/www`. The generator embeds the JS and CSS
entry bytes so the page works with an opaque local origin. The initial profile
requires a single JavaScript bundle and omits server access and native actions.
`--platform both` retains the existing Android and iOS meaning.

#### Build and verify a debug HAP

Use the generator in this checkout with the SDK 2.8.0 compiler or a later
compatible compiler. The original 2.8.0 archive predates the Hvigor project
metadata fix and the HDC launch option. With Huawei Command Line Tools on macOS,
set `CLI` to the extracted directory. The first build may need network access
to populate Hvigor's package cache. The counter itself works offline.

```sh
export CLI="/path/to/command-line-tools"
export PATH="$CLI/bin:$CLI/sdk/default/openharmony/toolchains:$PATH"
export DEVECO_SDK_HOME="$CLI/sdk"
python3 -B tools/mobile_project.py examples/mobile-counter/main.nex \
  --nex build/nex --directory build/counter-hap --platform harmonyos \
  --app-id dev.nex.counter --name Counter --artifact-cache build/mobile-cache \
  --build-hap
```

Each invocation needs a new output directory. The generator looks for
`hvigorw` in the standalone CLI, DevEco Studio and PATH. It checks the HAP's
bundle ID, entry point, ArkTS bytecode presence, exact permissions, asset list
and SHA-256 of each packaged web file. For the counter this includes the
runtime notices and excludes the server function and any device permissions.

#### Test on a device or emulator

Run `hdc list targets` and select the device explicitly. To install and start
the package, repeat the build with a fresh directory and add
`--run-hap HDC_TARGET` using that exact target key. Use a test device where
the app ID is available. The generator does not sign a package, uninstall a
previous version or grant permissions. A physical phone may require a debug
signature configured in DevEco Studio. Without `--run-hap` no install is
attempted.

Inspect `nex-mobile-project.json` in the output directory even if a later
step failed.

| Field | Evidence |
| --- | --- |
| `project_generated` | The Stage project and local resources were written. |
| `native_application_built` | Hvigor produced a verified HAP. See `hap` for paths and checksums and `hap_checks` for contents. |
| `target_executed` | HDC confirmed installation, started EntryAbility and reported an application process. |

Missing build tools return `E_MOBILE_TOOL`. If the requested target is
absent, the command returns `E_MOBILE_TARGET` and preserves the build.
To finish the UI check, disconnect the target from the network, cold-start
the counter and tap **+** once. Verify that **0** changes to **1** in ArkWeb.
Neither a running process nor a Chromium test proves this interaction.
See [ArkWeb local content](https://developer.huawei.com/consumer/cn/doc/HarmonyOS-references/arkts-basic-components-web/)
and [Huawei command-line builds](https://developer.huawei.com/consumer/cn/doc/harmonyos-guides-v5/ide-command-line-building-app-V5/).

#### HarmonyOS emulator results

At [`83f839ec`](https://github.com/sae-ru/NEX/commit/83f839ecc1859ad9f78ad49ac009a9a80ae87c06),
the counter passed twice in Huawei Emulator on HarmonyOS 5.0.5 (API 17, ARM64).
External IPv4 and IPv6 connections were blocked from emulator startup.
HDC remained available over loopback.

The first run installed a fresh debug HAP with `--build-hap --run-hap`.
The second stopped the app, installed the earlier HAP and cold-started it.
In both runs, HarmonyOS UITest read **0** in the ArkWeb component tree,
tapped **+** once and read **1**. Neither package requested any permissions.
Physical devices and store signing remain untested.

[Run details and checksums](evidence/mobile-harmonyos-2026-12-31.json) ·
[Before the tap](evidence/mobile-harmonyos-2026-12-31-before.png) ·
[After the tap](evidence/mobile-harmonyos-2026-12-31-after.png) ·
[Issue #26](https://github.com/sae-ru/NEX/issues/26#issuecomment-8243907904)

## Historical toolchain 0.243.0 receipts


The current receipts for 0.243.0 cover both mobile hosts. iOS:
[mobile iOS](evidence/mobile-ios-0.243.0-2026-11-13.json) generated a Capacitor
project, built it with Xcode for the iOS 27.1 simulator, installed/launched
`dev.nex.mobile243` and captured the actual NEX Tasks UI. Android:
[mobile Android](evidence/mobile-android-0.243.0-2026-11-13.json) generated the
Android project, built `app-debug.apk` with JDK21/API36 and launched
`dev.nex.mobile243/.MainActivity` on an arm64 Android 16 emulator with the actual
NEX Tasks UI. An additional
[Android interaction receipt](evidence/mobile-android-interaction-0.243.0-2026-11-13.json)
uses adb input to add `ShipNEX` (2 active) and mark it complete (1 active, struck
through with Mark active), proving the typed update path in the living app. The
[iOS interaction receipt](evidence/mobile-ios-interaction-0.244.0-2026-11-13.json)
drives the same input/Add path in the simulator (`iOSNEX`, 1→2 active).
A [Release-configuration iOS receipt](evidence/mobile-ios-release-0.244.0-2026-11-13.json)
builds with Xcode Release for the simulator, installs/launches and captures the
actual UI. Device signing and store delivery remain separate pending steps. A local
[signed release APK receipt](evidence/mobile-android-release-signed-0.244.0-2026-11-13.json)
builds `assembleRelease`, zipaligns/apksigns with an ephemeral self-signed
release key, verifies the certificate, installs and launches the actual UI,
and adds `SignedNEX` through the live UI (1→2 active). Play Store upload and
account provisioning are not performed.

## Historical toolchain0.63 receipt

`tools/mobile_project.py` generates iOS and Android projects from the existing
checked NEX web application contract. Business state, transitions and views stay
in NEX; TypeScript/React output runs in the native host's WebView. Capacitor8.5.3
provides the native platform host. The separate native iOS archive target uses
MLIR/LLVM and is not automatically linked into this UI path.

Generation, native compilation, signing, installation and actual UI execution
are separate steps. The0.63 simulator/emulator application checks are recorded
in [development evidence](evidence/toolchain-0.63.0.json). The earlier local-origin
rejection and failed input automation attempts are retained with the corrected
UI checks. A generated project alone does not establish a running application.

## Generate

Use Node22.18+, npm and a built/installed matching NEX compiler. Declare the same
pure initial/update/view/title contract described in `docs/web.md`.

The generator uses Capacitor CLI 8.6.3 and pins the Capacitor core, Android and
iOS runtime packages to 8.5.3. The generation report records both versions.

```sh
python3 /actual/sdk/share/nex/tools/mobile_project.py /actual/project/main.nex \
  --nex /actual/sdk/bin/nex --directory /new/mobile-project \
  --platform both --app-id dev.example.app --name 'My NEX App' \
  --artifact-cache /actual/dependency-cache
```

The output parent must exist, while the output itself must be new. An existing
directory or symlink is refused. The app ID uses2..8 lowercase ASCII dot-separated
identifiers without Java keywords; the label allows1..80 Unicode scalars and at
most256 UTF-8 bytes without controls. `--platform ios` or `android` generates
one native project. `--profile debug|release` selects the browser build profile.
It does not select the native platform's build configuration.

The generator builds only reachable client/shared code through the checked web
backend, copies its assets and notices, installs exact locked Capacitor packages
with lifecycle scripts disabled, and writes native project files. iOS framework
archives are SHA-256 pinned to the matching upstream Swift package and unpacked
under bounded file/size/path rules. The generated Swift package references local
frameworks, so Xcode does not resolve a second remote binary dependency.

Add `--offline` when npm's cache and both checked native archives are already
available. `NEX_NPM_CACHE`, `NEX_NODE` and `NEX_NPM` select development tools/cache.
The artifact cache stores `<sha256>.zip`; absent or changed offline content is
rejected. Downloads never install a simulator or platform SDK and do not accept
new platform license agreements. The generator's output includes
`nex-mobile-project.json`, exact web asset hashes, dependency pins, logs and
explicit `native_application_built:false` / `target_executed:false`. A failure
retains the new project and logs for inspection. It does not overwrite input code.

## Native build and run

For iOS, use macOS and a compatible Xcode. The generated project is
`ios/App/App.xcodeproj`, scheme `App`. A local simulator build can use:

```sh
xcodebuild -project ios/App/App.xcodeproj -scheme App -sdk iphonesimulator \
  -destination 'generic/platform=iOS Simulator' -configuration Debug \
  -derivedDataPath /new/derived-data -disableAutomaticPackageResolution \
  CODE_SIGNING_ALLOWED=NO build
```

Use an available matching Simulator runtime, create/select the intended test
device, install the reported `.app` with `simctl install`, then launch its actual
bundle ID. Check the living app and actual UI, including input, navigation and
narrow/alternate displays. On a multi-display simulator explicitly select its
primary display; the default screenshot can capture an inactive secondary panel.
Device deployment, provisioning/signing and App Store delivery need their own
platform workflow and account. They are not performed by this generator.

For Android, install a compatible ARM64/x86-64 JDK21, Android API36 and build-tools
through the platform's own tooling. Set `JAVA_HOME` and `ANDROID_HOME` to their
actual paths, then run `android/gradlew :app:assembleDebug` from `android/`.
The generator removes an inferred `local.properties` so it cannot silently pin
an unrelated build-machine SDK. Select the SDK explicitly at build time.
A debug APK must be installed/launched on an explicit owned emulator/device and
its UI checked. Release signing and store delivery remain separate.

## Boundaries

Mobile host dependencies are pinned in `mobile/package-lock.json` and
`mobile/ios-artifacts.json`; browser dependencies and their notices retain their
existing separate lock. The generated assets include mobile runtime/source MIT
licenses and Apache/Cordova notices. Platform build dependencies and application
plugins require their own matching inventories/notices. Custom Android actions require an explicit Android module manifest. Built-in device actions use the separate feature manifest and platform permission prompts.

Relative routes/assets are allowed only on the exact local iOS
`capacitor://localhost` origin with no credentials/port. Explicit custom-scheme
URLs, authority-relative paths and unrelated opaque origins are rejected.
Ordinary HTTP(S)/mail/tel link rules remain. Without an explicit API override,
network commands require an HTTP(S) application origin. The operator can select
one HTTPS API origin as described below. Persistent service management, general third-party iOS plugin bindings, store deployment and a stable native Swift/JNI ABI remain pending. An embedded WebView does not establish native UI rendering or a general
performance advantage. General source async/GPU support is unchanged.

## Remote API

Pass `--api-origin https://api.example.test` to configure one HTTPS API origin.
The generated app remains bundled locally; the host only changes the request
destination. Runtime credentials, exact server CORS origins, TLS trust,
asset provenance and current validation scope are described in
[mobile API configuration](mobile-api.md). Offline state-only apps omit this
option. Actual HTTPS API operation is verified on an ARM64 iOS27.1 Simulator and an
ARM64 Android16/API36 emulator, with runtime credentials and an owned test CA.
The iOS XCTest uses native keyboard paste for long credentials; earlier bulk
`typeText` and menu attempts are retained. Physical devices, production PKI and
release signing require separate validation.

## Signed distribution profiles

Run the [Signed NEX application workflow](../.github/workflows/signed-app.yml)
on `main` after configuring its signing environment and trusted runner.
It builds the chosen NEX entry, verifies the signed artifact and produces a
SHA-256 receipt. The same platform steps can run locally with
`python3 tools/nex_signed_delivery.py PLATFORM --help`.

- **macOS** uses a Developer ID Application certificate and a configured
  notarytool keychain profile. The workflow verifies the signature,
  submits the app, staples the accepted ticket and returns the signed ZIP.
  [Apple notarization](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution/)
- **iOS** uses the configured Xcode signing identity, provisioning,
  `NEX_IOS_TEAM` and the export options file. The workflow archives, exports the IPA and verifies
  the app signature.
- **Android** builds a Release AAB and signs it with the configured Play
  upload key. The workflow verifies the JAR signature and compares the upload
  certificate fingerprint. Store enrollment and the release track live in
  Play Console. [Android App Signing](https://developer.android.com/studio/publish/app-signing)

Use the runner label `nex-apple-signing` on macOS or `nex-android-signing`
on the Android host. Set `NEX_SDK_ROOT` and the platform variables in the
corresponding GitHub environment. Keep keys, passwords and provisioning
credentials in the environment or runner keychain. Submit the verified
artifacts to the intended distribution channel with the owner's account.
