"""Builds the React page the program embeds, from frontend/. The bootstrap and the build both run it, so the page is always built
before CMake embeds it."""

import os

from common import REPO_ROOT, Failure, find_tool, run

FRONTEND_DIR = os.path.join(REPO_ROOT, "frontend")


# Builds the React page the program embeds. The packages are installed once, from the lock file; the build itself runs each time, since
# it's quick and the page must match the sources.
def build_frontend(log):
    npm = find_tool("npm")
    if not npm:
        raise Failure("npm isn't on PATH; install Node.js (version 20 or newer) to build the UI page")
    if not os.path.isdir(os.path.join(FRONTEND_DIR, "node_modules")):
        log.step("installing the UI packages")
        run(log, [npm, "ci"], "npm ci", cwd=FRONTEND_DIR)
    log.step("building the UI page")
    run(log, [npm, "run", "build"], "npm run build", cwd=FRONTEND_DIR)
