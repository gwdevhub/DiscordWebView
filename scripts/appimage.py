"""Packages the Linux program as an AppImage, bin/linux/<preset>/DiscordWebView-<arch>.AppImage. build.py --package runs it.

The AppImage holds the program, its web process extension folder when one was built, and the icon. It doesn't hold GTK or
WebKitGTK: the program loads those from the host, as the bare program does, so the host needs GTK 3 and WebKitGTK 4.1.

appimagetool is pinned in appimagetool.version and downloaded into .toolchain/, checked against its SHA-256 before it runs.
"""

import require_python  # noqa: F401  (first: stops an old Python before anything else runs)

import os
import platform
import re
import shutil
import stat

import toolchain
from common import PROGRAM, REPO_ROOT, TOOLCHAIN_DIR, Failure, config_bin_dir, run

PIN = os.path.join(REPO_ROOT, "scripts", "appimagetool.version")
ICON = os.path.join(REPO_ROOT, "assets", "discord.png")
ARCHES = {"x86_64": "x86_64", "aarch64": "aarch64", "arm64": "aarch64"}

DESKTOP_ENTRY = """[Desktop Entry]
Type=Application
Name=Discord
Comment=Discord's web client in a window
Exec=discord_webview
Icon=discord-webview
Categories=Network;InstantMessaging;
Terminal=false
"""

APP_RUN = """#!/bin/sh
HERE="$(dirname "$(readlink -f "$0")")"
exec "$HERE/usr/bin/discord_webview" "$@"
"""


def read_pin():
    pin = {}
    with open(PIN, encoding="utf-8") as file:
        for line in file:
            match = re.match(r"^(\w+)=(.+)$", line.strip())
            if match:
                pin[match.group(1)] = match.group(2).strip()
    return pin


def appimage_arch():
    machine = platform.machine()
    if machine not in ARCHES:
        raise Failure("no AppImage for this machine (%s)" % machine)
    return ARCHES[machine]


def appimage_path(preset):
    return os.path.join(config_bin_dir("linux", preset), "DiscordWebView-%s.AppImage" % appimage_arch())


def fetch_pinned(log, what, url, path, expected):
    """Downloads url to path, unless path already has the expected SHA-256. A download with another digest is refused."""
    if os.path.isfile(path) and toolchain.sha256(path) == expected:
        return path
    log.step("downloading " + what)
    os.makedirs(TOOLCHAIN_DIR, exist_ok=True)
    toolchain.download(url, path)
    actual = toolchain.sha256(path)
    if actual != expected:
        os.remove(path)
        raise Failure("%s download has SHA-256 %s, expected %s; update scripts/appimagetool.version if upstream changed on purpose"
                      % (what, actual, expected))
    os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    return path


def ensure_tools(log, arch):
    """Returns the appimagetool and the runtime it packs the AppDir with, both pinned by SHA-256."""
    pin = read_pin()
    base = "https://github.com/AppImage/%s/releases/download/%s/%s"
    tool = fetch_pinned(log, "appimagetool " + pin["version"],
                        base % ("appimagetool", pin["version"], pin[arch + "_asset"]),
                        os.path.join(TOOLCHAIN_DIR, "appimagetool-%s-%s" % (pin["version"], arch)),
                        pin[arch + "_sha256"])
    # The runtime is the AppImage's launcher. appimagetool would otherwise fetch the newest one, which upstream moves.
    runtime = fetch_pinned(log, "the AppImage runtime",
                           base % ("type2-runtime", pin["runtime_tag"], "runtime-" + arch),
                           os.path.join(TOOLCHAIN_DIR, "runtime-%s-%s" % (pin["runtime_tag"], arch)),
                           pin["runtime_" + arch + "_sha256"])
    return tool, runtime


def package_appimage(log, preset):
    arch = appimage_arch()
    program = os.path.join(config_bin_dir("linux", preset), PROGRAM)
    if not os.path.isfile(program):
        raise Failure("the Linux program isn't built at %s" % os.path.relpath(program, REPO_ROOT))
    tool, runtime = ensure_tools(log, arch)
    output = appimage_path(preset)
    appdir = os.path.join(config_bin_dir("linux", preset), "AppDir")
    shutil.rmtree(appdir, ignore_errors=True)
    try:
        log.step("staging the AppDir")
        bin_dir = os.path.join(appdir, "usr", "bin")
        os.makedirs(bin_dir)
        shutil.copy2(program, os.path.join(bin_dir, PROGRAM))
        extensions = os.path.join(os.path.dirname(program), "webprocess")
        if os.path.isdir(extensions):
            shutil.copytree(extensions, os.path.join(bin_dir, "webprocess"))
        with open(os.path.join(appdir, "AppRun"), "w", encoding="utf-8", newline="\n") as file:
            file.write(APP_RUN)
        os.chmod(os.path.join(appdir, "AppRun"), 0o755)
        with open(os.path.join(appdir, "discord-webview.desktop"), "w", encoding="utf-8", newline="\n") as file:
            file.write(DESKTOP_ENTRY)
        shutil.copy2(ICON, os.path.join(appdir, "discord-webview.png"))
        os.symlink("discord-webview.png", os.path.join(appdir, ".DirIcon"))
        log.step("building %s" % os.path.relpath(output, REPO_ROOT))
        if os.path.exists(output):
            os.remove(output)
        # The tool runs without FUSE, which the CI runners lack.
        env = dict(os.environ, ARCH=arch, APPIMAGE_EXTRACT_AND_RUN="1")
        run(log, [tool, "--runtime-file", runtime, appdir, output], "appimagetool", env=env)
        os.chmod(output, 0o755)
    finally:
        shutil.rmtree(appdir, ignore_errors=True)

