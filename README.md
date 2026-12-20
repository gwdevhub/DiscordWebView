# DiscordWebView

Runs Discord's web client (`https://discord.com/app`) in a WebViewWindow window, instead of the Electron app. The repo
contains none of Discord's code: the page is loaded from discord.com at run time.

## Linux builds

Download `discord-webview-linux` for x86-64 or `discord-webview-linux-aarch64` for ARM64, or the AppImage with the same
architecture name (`discord-webview-linux-x86_64.AppImage`, `discord-webview-linux-aarch64.AppImage`). Both use GTK 3 and
WebKitGTK 4.1, which the host must provide: the AppImage doesn't bundle them. The updater selects the matching architecture for
the bare programs; it doesn't update an AppImage.

`python3 scripts/build.py --platform linux --preset release --test --package` builds the program and its AppImage into
`bin/linux/release/`. appimagetool and its runtime are pinned by SHA-256 in `scripts/appimagetool.version`.

## Build

WebViewWindow is a git submodule in `WebViewWindow/`, so clone with `--recurse-submodules` (or run `git submodule update --init`
after cloning). No Docker: the build uses the same bootstrap as gwdevhub's launcher.

    bash bootstrap.sh                          # Linux: host packages, then llvm-mingw into .toolchain/ and the CMake presets
    python3 scripts/build.py                   # relwithdebinfo, Windows and Linux
    python3 scripts/build.py --preset release  # the release build
    python3 scripts/build.py --platform linux --target core_tests --test   # the core tests
    python3 scripts/build.py --platform linux --preset debug               # a debug build, with the DevTools endpoint (below)

On Windows, run `python scripts\bootstrap.py`, then `python scripts\build.py`. The results go to `bin/<platform>/<preset>/`
(for example `bin/linux/release/`). The Windows program is cross-compiled with llvm-mingw and is a single `.exe` with its `.pdb`.
The Windows build needs `WebView2Loader.dll` beside the `.exe`; the build embeds it, so the release is the `.exe` alone.

The core logic lives in `core/`, with its tests in `tests/`. Those tests build on Linux only for now.

The UI page lives in `frontend/` (React and Tailwind). Its browser tests drive the built page in WebKitGTK with
[PWNative](https://github.com/3vcloud/PWNative), a submodule in `tools/pwnative`. Set it up once, then run the tests:

    git submodule update --init
    (cd tools/pwnative && npm ci)
    (cd frontend && npm ci && npm run build && npm run test:ui)

## Testing the running app with pwnative

Use pwnative to drive the app, not xdotool: xdotool clicks at screen coordinates and can't tell which window it hits, and it can't
read the page. The debug build serves a Chrome DevTools Protocol endpoint for the UI page, and pwnative attaches to it with
`connectOverCDP`. The endpoint is compiled only into Debug builds (`_DEBUG`), so release builds don't contain it.

    python3 scripts/build.py --platform linux --preset debug
    DW_DEBUG_PORT=9333 bin/linux/debug/discord_webview --ui      # the endpoint listens on 127.0.0.1:9333
    (cd frontend && npm run test:attach)                          # attaches, runs the checks, and detaches

`npm run test:attach` checks the title, evaluation (including promises and errors), clicks, typing, fetch interception,
screenshots and viewport changes. It adds one probe element and removes it, and it restores the window size. It exits with 2 if
nothing is listening on the port. Set `PWNATIVE_DIR` if pwnative isn't the `tools/pwnative` submodule. The attach transport is in
pwnative's `src/transports/cdp.js` and needs a pwnative checkout that has `connectOverCDP`.

To drive the app from your own script, attach and use pwnative's usual API:

    const { webkit } = require('pwnative');
    const browser = await webkit.connectOverCDP('http://127.0.0.1:9333');
    const page = await browser.newPage();     // the window's existing page
    await page.evaluate('document.title');
    await browser.close();                    // disconnects; the app keeps running

What the endpoint supports: `/json/version` and `/json/list` for discovery; `Target.attachToTarget`; `Page.navigate` (answered
when the load finishes); `Page.addScriptToEvaluateOnNewDocument`; `Page.captureScreenshot` (the visible area only); `Runtime.evaluate`
with `awaitPromise`; `Input.dispatchMouseEvent` and `Input.dispatchKeyEvent`; `Fetch` for `fetch` calls; and
`Emulation.setDeviceMetricsOverride` (resizes the window). Input is dispatched as JavaScript events, so the page sees
`isTrusted: false`. Not yet: cookies, `Page.printToPDF`, downloads, `Target.createTarget`, XHR interception, and full-page
screenshots.

The endpoint runs JavaScript in the page for any local client, so it stays off unless `DW_DEBUG_PORT` is set in a Debug build.
It binds to 127.0.0.1 and refuses any request that carries an `Origin` header, so a web page can't reach it.

`npm run test:ui` is separate: it opens its own pwnative window on the built page and needs no endpoint.

CI (`.github/workflows/build.yml`) runs the bootstrap and `scripts/build.py --preset release --test` on every push to `main` and on
pull requests, and uploads `bin/` as an artifact. The native AArch64 runner builds and tests only Linux with
`python3 scripts/build.py --platform linux --preset release --test`, so it skips the Windows toolchain.

## Known limitations

- The window is undecorated (WebViewWindow always creates frameless windows on Linux). The page draws its own title bar: move the
  window with its bar, and close it with its close button or Alt+F4.
- Links to other sites open in the default browser. Links to discord.com load in the window.
- Voice and video calls don't work yet. Discord's desktop voice engine isn't available here, and the page gets the microphone,
  camera and notifications only as a browser would. `docs/MISSING_FEATURES.md` lists what the desktop app has and this one lacks.
- Linux only, behind `--webrtc-shim`: the system WebKitGTK has no `RTCPeerConnection`, so `shim/webrtc` supplies one from a web
  process extension. It sends a test tone instead of the microphone, so it stays opt-in until the microphone is connected.
- Closing the window quits the program.
