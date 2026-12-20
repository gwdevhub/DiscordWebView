#!/usr/bin/env bash
# Builds the web process extension into build/libdwrtc_ext.so. Needs the WebKitGTK web extension and GStreamer WebRTC
# development packages (see README.md). The extension is loaded at run time: nothing in WebKitGTK is rebuilt.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$here/build"
mkdir -p "$out"
gcc -std=gnu11 -Wall -Wextra -Wno-unused-parameter -DGST_USE_UNSTABLE_API -shared -fPIC \
    -o "$out/libdwrtc_ext.so" "$here/dwrtc_ext.c" \
    $(pkg-config --cflags --libs webkit2gtk-web-extension-4.1 javascriptcoregtk-4.1 gstreamer-1.0 gstreamer-webrtc-1.0 gstreamer-sdp-1.0)
echo "built $out/libdwrtc_ext.so"
