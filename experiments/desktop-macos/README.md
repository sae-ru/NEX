# NEX desktop macOS host (experimental)

This AppKit `WKWebView` host renders a NEX browser build in a native macOS
window. CodeQL's Swift autobuild discovers `Package.swift` here and compiles
the host on macOS. To repeat that build from the repository root, run

```sh
swift build --package-path experiments/desktop-macos
```

To run the app with its web assets, build the bundle from the repository root.
The host loads the embedded files through `nex://app/`.

```sh
nex build path/to/main.nex --target web -o /tmp/nex-desktop-web --profile release --json
experiments/desktop-macos/build.sh /tmp/nex-desktop-web build/App.app
NEX_DESKTOP_SNAPSHOT=/tmp/desktop.png build/App.app/Contents/MacOS/NEXDesktop
```

The optional snapshot hook waits for WebView navigation and saves the rendered
UI. See [desktop status](../../docs/desktop.md) for packaging and signing limits.
