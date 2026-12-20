# dwrtc: RTCPeerConnection for the system WebKitGTK

The Ubuntu WebKitGTK 2.52.6 is built without WebRTC, so the page has no `RTCPeerConnection`. This is a WebKit web process
extension, loaded at run time with `webkit_web_context_set_web_extensions_directory`. It defines `RTCPeerConnection`,
`RTCSessionDescription` and `RTCIceCandidate` in the page, and runs GStreamer `webrtcbin` inside the web process. WebKitGTK
itself is not rebuilt.

## Build and test

    ./build.sh                        # build/libdwrtc_ext.so
    python3 test/run_loopback.py      # two connections in one page, audio both ways; prints a JSON report
    DWRTC_NO_EXTENSION=1 python3 test/run_loopback.py   # control: RTCPeerConnection is missing

Needs the WebKitGTK web extension headers (libwebkit2gtk-4.1-dev) and the GStreamer WebRTC headers
(libgstreamer-plugins-bad1.0-dev, plus gstreamer1.0-nice at run time for ICE).

## Status

- Works in the loopback test: SDP and ICE exchange, both sides connect, audio arrives on both sides.
- Audio is a test tone (`audiotestsrc`), not the microphone. The page's getUserMedia tracks are not connected yet.
- Audio only. No data channels, no TURN, no real MediaStreamTrack for `ontrack`.
- `window.__dwrtcBridge` is visible to page scripts. Hide it before this runs against Discord.
- Connections are never freed (`op_close` keeps the Peer because GStreamer callbacks may still use it).

## Layout

- `dwrtc_ext.c`: the extension. The JavaScript class is in the `POLYFILL` string; native calls go through `__dwrtcBridge`,
  and events come back through `__dwrtcDispatch`.
- `test/loopback.html`, `test/run_loopback.py`: the loopback test.
