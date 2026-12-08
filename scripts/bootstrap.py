#!/usr/bin/env python3
"""Sets this checkout up to build with llvm-mingw from the terminal. The native bootstrap.sh checks and installs the host
prerequisites, then runs this. It builds nothing; the last lines say how. Re-running is cheap: each step is skipped when its
output is current.

  1. Installs the pinned llvm-mingw into .toolchain/ (on Linux also the header links).
  2. Builds the UI page (frontend/), which CMake embeds, so it must exist before configuring.
  3. Configures the relwithdebinfo presets into build/<host>/ (no build).
"""

import require_python  # noqa: F401  (first: stops an old Python before anything else runs)

import argparse
import os

import toolchain
from frontend import build_frontend
from common import (CMAKE_HOST, DEFAULT_PRESET, IS_WINDOWS, LOG_DIR, PLATFORMS, REPO_ROOT, Failure, Log, find_cmake,
                    main_guard, preset_name, run, timestamp)


def configure(log):
    cmake = find_cmake()
    platforms = ["windows"] if IS_WINDOWS else list(PLATFORMS)
    for platform in platforms:
        name = preset_name(platform, DEFAULT_PRESET)
        log.step("configuring the %s preset into build/%s/%s (no build)" % (name, CMAKE_HOST, name))
        run(log, [cmake, "--preset", name], "cmake configure")


def open_log(path):
    if not path:
        path = os.path.join(LOG_DIR, "bootstrap-%s.log" % timestamp())
    log = Log(path)
    if not IS_WINDOWS:
        latest = os.path.join(LOG_DIR, "bootstrap-latest.log")
        if os.path.lexists(latest):
            os.remove(latest)
        os.symlink(path, latest)
    return log


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--log", help="append to this log file (the native bootstrap passes the one it started)")
    log = open_log(parser.parse_args().log)
    log.line("bootstrap log: " + log.path)

    toolchain.provision(log)
    build_frontend(log)
    configure(log)

    log.step("done. Nothing was built.")
    log.line()
    log.line("What to do next:")
    log.line("  1. Build: python3 scripts/build.py [--preset release]   (Windows: python scripts\\build.py)")
    log.line("  2. Test the core logic (Linux): python3 scripts/build.py --platform linux --test")
    log.line("Re-running this bootstrap is safe and quick; do it after pulling changes to the toolchain or presets.")


if __name__ == "__main__":
    main_guard(main)
