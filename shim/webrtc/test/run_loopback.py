#!/usr/bin/env python3
"""Runs test/loopback.html in WebKitGTK with the dwrtc web extension loaded, and prints the page's report.

Usage: run_loopback.py [path/to/libdwrtc_ext.so]   (default: ../build/libdwrtc_ext.so)

The extension is loaded at run time through WebKitWebContext, so WebKitGTK itself is not rebuilt. Without the extension
the page reports that RTCPeerConnection is missing. Set DWRTC_NO_EXTENSION=1 to run without it as a control.
"""
import functools
import http.server
import json
import os
import sys
import threading

import gi

gi.require_version("Gtk", "3.0")
gi.require_version("WebKit2", "4.1")
from gi.repository import GLib, Gtk, WebKit2  # noqa: E402

here = os.path.dirname(os.path.abspath(__file__))
ext = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "..", "build", "libdwrtc_ext.so")
ext_dir = os.path.dirname(os.path.abspath(ext))

handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=os.path.join(here))
handler.log_message = lambda *a, **k: None  # keep the output to the page's report
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler)
threading.Thread(target=server.serve_forever, daemon=True).start()
url = f"http://localhost:{server.server_address[1]}/loopback.html"

if not os.environ.get("DWRTC_NO_EXTENSION"):
    context = WebKit2.WebContext.get_default()
    context.set_web_extensions_directory(ext_dir)
    context.set_web_extensions_initialization_user_data(GLib.Variant("s", "dwrtc"))

settings = WebKit2.Settings()
manager = WebKit2.UserContentManager()
manager.register_script_message_handler("host")
view = WebKit2.WebView(settings=settings, user_content_manager=manager)


def on_message(_manager, result):
    msg = json.loads(result.get_js_value().to_string())
    if msg.get("method") == "probe":
        print("probe " + msg["args"][0], flush=True)
        Gtk.main_quit()


manager.connect("script-message-received::host", on_message)
window = Gtk.Window(title="dwrtc loopback")
window.set_default_size(300, 200)
window.add(view)
window.connect("destroy", Gtk.main_quit)
window.show_all()
view.load_uri(url)


def timed_out():
    print("probe TIMEOUT", flush=True)
    Gtk.main_quit()
    return False


GLib.timeout_add_seconds(60, timed_out)
Gtk.main()
server.shutdown()
