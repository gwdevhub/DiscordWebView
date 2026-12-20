#!/usr/bin/env python3
"""Builds the program with the host's toolchains into bin/<platform>/<preset>/. The bootstrap scripts install the toolchain.

    python3 scripts/build.py                              # relwithdebinfo: the Windows program, and on Linux the Linux one too
    python3 scripts/build.py --preset release
    python3 scripts/build.py --platform linux --test      # builds, then runs the core tests
    python3 scripts/build.py --clean                      # cleans the build folders built for this run
    python3 scripts/build.py --rebuild --target core_tests

The Windows program is cross-compiled with llvm-mingw and writes discord_webview.pdb. The Linux program is built with the host's
compiler. A Linux host builds the Linux core tests too; they run with --test. Builds in one folder take turns. Each run is logged
to logs/build-<timestamp>-<pid>.log.
"""

import require_python  # noqa: F401  (first: stops an old Python before anything else runs)

import argparse
import os
import re
import subprocess

import toolchain
from appimage import appimage_path, package_appimage
from frontend import build_frontend
from common import (BIN_DIR, COMPILER, IS_WINDOWS, LOG_DIR, PLATFORMS, PRESETS, PROGRAM, REPO_ROOT, DEFAULT_PRESET, Failure,
                    FolderLock, Log, build_dir, capture, cmake_cache_value, config_bin_dir, find_cmake, find_tool, main_guard,
                    preset_name, run, timestamp)

CLANG_DIAGNOSTIC = re.compile(r"^(.+?):(\d+):(\d+): (error|warning|note)")


def parse_arguments():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--preset", choices=list(PRESETS), default=DEFAULT_PRESET)
    parser.add_argument("--platform", choices=PLATFORMS + ("all",), default="all",
                        help="windows, linux, or all (the default on Linux; Windows only on Windows)")
    parser.add_argument("--target", help="CMake target to build (default: everything)")
    parser.add_argument("--jobs", type=int, help="parallel build jobs (default: CMake's)")
    parser.add_argument("--clean", action="store_true", help="clean the build folders instead of building")
    parser.add_argument("--rebuild", action="store_true", help="clean, then build")
    parser.add_argument("--test", action="store_true", help="run the core tests after building (Linux)")
    parser.add_argument("--package", action="store_true",
                        help="after building, make the Linux AppImage in bin/linux/<preset>/ (Linux; needs appimagetool, fetched once)")
    parser.add_argument("--msvc-diagnostics", action="store_true",
                        help='write clang\'s "file:line:col: error" as "file(line,col): error" for Visual Studio')
    return parser.parse_args()


def platforms_requested(arguments):
    if arguments.platform == "all":
        return ["windows"] if IS_WINDOWS else list(PLATFORMS)
    if arguments.platform == "linux" and IS_WINDOWS:
        raise Failure("the Linux program is built on Linux; on Windows build --platform windows")
    return [arguments.platform]


def check_not_running():
    # A running program locks its exe, and the build has to replace it.
    if IS_WINDOWS:
        output = capture(["tasklist", "/FI", "IMAGENAME eq %s.exe" % PROGRAM, "/NH"]) or ""
        running = PROGRAM + ".exe" in output
    else:
        running = subprocess.call(["pgrep", "-x", PROGRAM], stdout=subprocess.DEVNULL) == 0
    if running:
        raise Failure("close the running %s first: the build can't replace it" % PROGRAM)


def configure(log, cmake, name, build_number):
    log.step("configuring %s" % name)
    run(log, [cmake, "--preset", name, "-DDW_BUILD_NUMBER=" + build_number], "configure")


def build_platform(log, cmake, platform, arguments, build_number):
    name = preset_name(platform, arguments.preset)
    folder = build_dir(platform, arguments.preset)
    lock = FolderLock(folder, log)
    try:
        if not os.path.isfile(os.path.join(folder, "build.ninja")):
            configure(log, cmake, name, build_number)
        # Configuring again is cheap and keeps the build number current; ninja then rebuilds only what changed.
        elif cmake_cache_value(folder, "DW_BUILD_NUMBER") != build_number:
            configure(log, cmake, name, build_number)
        jobs = ["-j", str(arguments.jobs)] if arguments.jobs else []
        target = ["--target", arguments.target] if arguments.target else []
        if arguments.clean or arguments.rebuild:
            log.step("cleaning " + name)
            run(log, [cmake, "--build", folder, "--target", "clean"], "clean")
        if arguments.clean and not arguments.rebuild:
            return
        log.step("building %s%s" % (name, " (" + arguments.target + ")" if arguments.target else ""))
        run(log, [cmake, "--build", folder] + target + jobs, "build")
    finally:
        lock.release()


def run_tests(log, arguments):
    folder = build_dir("linux", arguments.preset)
    if not os.path.isfile(os.path.join(folder, "CTestTestfile.cmake")):
        raise Failure("the core tests aren't configured in %s; they are built on Linux only" % os.path.relpath(folder, REPO_ROOT))
    ctest = find_tool("ctest")
    if not ctest:
        raise Failure("ctest isn't on PATH; run the bootstrap script")
    log.step("running the core tests")
    run(log, [ctest, "--test-dir", folder, "--output-on-failure"], "the core tests")


def report(log, arguments, platforms):
    expected = []
    if "windows" in platforms:
        expected += [(config_bin_dir("windows", arguments.preset), PROGRAM + ".exe"),
                     (config_bin_dir("windows", arguments.preset), PROGRAM + ".pdb")]
    if "linux" in platforms:
        expected += [(config_bin_dir("linux", arguments.preset), PROGRAM)]
        if arguments.package:
            expected += [(config_bin_dir("linux", arguments.preset), os.path.basename(appimage_path(arguments.preset)))]
    log.line("")
    log.line("Built:")
    for folder, name in expected:
        path = os.path.join(folder, name)
        if os.path.isfile(path):
            log.line("    %-40s %10d bytes" % (os.path.relpath(path, REPO_ROOT), os.path.getsize(path)))
        else:
            log.line("    %-40s not produced" % os.path.relpath(path, REPO_ROOT))


def main():
    arguments = parse_arguments()
    log = Log(os.path.join(LOG_DIR, "build-%s-%d.log" % (timestamp(), os.getpid())),
              (lambda line: CLANG_DIAGNOSTIC.sub(r"\1(\2,\3): \4", line)) if arguments.msvc_diagnostics else None)
    log.line("build log: " + log.path)
    platforms = platforms_requested(arguments)
    building = not (arguments.clean and not arguments.rebuild)
    try:
        if arguments.package and ("linux" not in platforms or not building):
            raise Failure("--package makes the Linux AppImage from a build: use --platform linux, without --clean")
        cmake = find_cmake()
        if not find_tool("ninja"):
            raise Failure("ninja isn't on PATH; run the bootstrap script")
        if "windows" in platforms and not os.path.isfile(COMPILER):
            raise Failure("llvm-mingw isn't in .toolchain/; run scripts/toolchain.py or the bootstrap script")
        if "linux" in platforms and not IS_WINDOWS:
            toolchain.link_headers()
        # Only a build that writes the program's exe needs it closed; the core tests don't touch it.
        if building and arguments.target in (None, PROGRAM):
            check_not_running()
        if building:
            build_frontend(log)
            os.makedirs(BIN_DIR, exist_ok=True)
        build_number = capture(["git", "-C", REPO_ROOT, "rev-list", "--count", "HEAD"]) or "0"
        for platform in platforms:
            build_platform(log, cmake, platform, arguments, build_number.strip())
        if arguments.test and building:
            if "linux" not in platforms:
                raise Failure("--test runs the core tests on Linux: build with --platform linux")
            run_tests(log, arguments)
        if arguments.package:
            package_appimage(log, arguments.preset)
    except Failure as error:
        log.line("FAILED: %s" % error)
        raise
    if building and arguments.target in (None, PROGRAM):
        report(log, arguments, platforms)
    log.step("done")


if __name__ == "__main__":
    main_guard(main)
