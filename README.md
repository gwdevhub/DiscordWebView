# DiscordWebView

Runs Discord's web client (`https://discord.com/app`) in a WebViewWindow window, instead of the Electron app. The repo
contains none of Discord's code: the page is loaded from discord.com at run time.

## Build

WebViewWindow is a git submodule in `WebViewWindow/`, so clone with `--recurse-submodules` (or run `git submodule update --init`
after cloning). No Docker: the build uses the same bootstrap as gwdevhub's launcher.

    bash bootstrap.sh                          # Linux: host packages, then llvm-mingw into .toolchain/ and the CMake presets
    python3 scripts/build.py                   # relwithdebinfo, Windows and Linux
    python3 scripts/build.py --preset release  # the release build
    python3 scripts/build.py --platform linux --target core_tests --test   # the core tests

On Windows, run `python scripts\bootstrap.py`, then `python scripts\build.py`. The results go to `bin/<platform>/<preset>/`
(for example `bin/linux/release/`). The Windows program is cross-compiled with llvm-mingw and is a single `.exe` with its `.pdb`.
The Windows build needs `WebView2Loader.dll` beside the `.exe`; the build embeds it, so the release is the `.exe` alone.

The core logic lives in `core/`, with its tests in `tests/`. Those tests build on Linux only for now.

The UI page lives in `frontend/` (React and Tailwind). Its browser tests drive the built page in WebKitGTK with
[PWNative](https://github.com/3vcloud/PWNative), a submodule in `tools/pwnative`. Set it up once, then run the tests:

    git submodule update --init
    (cd tools/pwnative && npm ci)
    (cd frontend && npm ci && npm run build && npm run test:ui)

CI (`.github/workflows/build.yml`) runs the bootstrap and `scripts/build.py --preset release --test` on every push to `main` and on
pull requests, and uploads `bin/` as an artifact.

## Known limitations

- The window is undecorated (WebViewWindow always creates frameless windows on Linux). The page draws its own title bar: move the
  window with its bar, and close it with its close button or Alt+F4.
- Links to other sites open in the default browser. Links to discord.com load in the window.
- Voice and video calls don't work yet. Discord's desktop voice engine isn't available here, and the page gets the microphone,
  camera and notifications only as a browser would. `docs/MISSING_FEATURES.md` lists what the desktop app has and this one lacks.
- Closing the window quits the program.
