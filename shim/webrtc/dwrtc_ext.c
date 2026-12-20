// dwrtc_ext: a WebKitGTK web process extension that provides RTCPeerConnection to the page.
//
// The system WebKitGTK (Ubuntu 2.52.6) is built without WEB_RTC, so the page has no RTCPeerConnection. This extension
// defines one in the page's main world when the window object is cleared. The class is written in JavaScript (see
// POLYFILL below) and talks to native code through one bridge function, __dwrtcBridge(op, id, s1, s2, req). The native side
// runs GStreamer webrtcbin in the web process. Results and events come back to the page through __dwrtcDispatch(json).
//
// Scope of this first version: audio only, with a test tone standing in for the microphone. Not yet: getUserMedia tracks,
// ontrack with a real MediaStreamTrack, data channels, TURN, and stats beyond the received-buffer count.

#include <gst/gst.h>
#include <gst/sdp/sdp.h>
#include <gst/webrtc/webrtc.h>
#include <jsc/jsc.h>
#include <string.h>
#include <stdlib.h>
#include <webkit2/webkit-web-extension.h>

typedef struct _Peer {
    int id;
    GstElement *pipe;
    GstElement *webrtc;
    JSCContext *ctx; // owned: the page's context, used to deliver events
    gint rx;         // received buffers on the remote pads, counted from the streaming thread
} Peer;

typedef struct _Request {
    Peer *peer;
    int req;
    gboolean offer;
} Request;

typedef struct _Event {
    JSCContext *ctx; // owned
    char *json;      // owned
} Event;

static GHashTable *peers = NULL; // int id -> Peer*, only touched on the main thread
static int next_peer_id = 1;

static const char *POLYFILL = R"JS(
(function () {
  if (window.RTCPeerConnection && window.RTCPeerConnection.__dwrtc) return;
  const bridge = window.__dwrtcBridge;
  let seq = 0;
  const pending = new Map();
  const pcs = new Map();

  window.__dwrtcDispatch = function (text) {
    const m = JSON.parse(text);
    if (m.ev === 'result') {
      const p = pending.get(m.req);
      if (!p) return;
      pending.delete(m.req);
      if (m.ok) p.resolve(m);
      else p.reject(new DOMException(m.error || 'WebRTC operation failed', 'OperationError'));
      return;
    }
    const pc = pcs.get(m.id);
    if (pc) pc.__onNative(m);
  };

  class RTCSessionDescription {
    constructor(init) { this.type = init.type; this.sdp = init.sdp || ''; }
    toJSON() { return { type: this.type, sdp: this.sdp }; }
  }

  class RTCIceCandidate {
    constructor(init) {
      init = init || {};
      this.candidate = init.candidate || '';
      this.sdpMid = init.sdpMid ?? null;
      this.sdpMLineIndex = init.sdpMLineIndex ?? null;
    }
    toJSON() { return { candidate: this.candidate, sdpMid: this.sdpMid, sdpMLineIndex: this.sdpMLineIndex }; }
  }

  class RTCPeerConnection extends EventTarget {
    constructor(config) {
      super();
      let stun = '';
      for (const s of ((config && config.iceServers) || [])) {
        for (const u of [].concat(s.urls || s.url || [])) {
          if (!stun && /^stun:/.test(u)) stun = u.replace(/^stun:/, 'stun://');
        }
      }
      this.__id = Number(bridge('create', 0, stun, '', 0));
      pcs.set(this.__id, this);
      this.connectionState = 'new';
      this.signalingState = 'stable';
      this.localDescription = null;
      this.remoteDescription = null;
      this.onicecandidate = null;
      this.onconnectionstatechange = null;
      this.onnegotiationneeded = null;
      this.ontrack = null;
    }

    __emit(type, props) {
      const ev = new Event(type);
      Object.assign(ev, props || {});
      this.dispatchEvent(ev);
      const h = this['on' + type];
      if (typeof h === 'function') h.call(this, ev);
    }

    __onNative(m) {
      if (m.ev === 'ice') {
        const c = m.candidate ? new RTCIceCandidate({ candidate: m.candidate, sdpMLineIndex: m.sdpMLineIndex }) : null;
        this.__emit('icecandidate', { candidate: c });
      } else if (m.ev === 'state') {
        this.connectionState = m.state;
        this.__emit('connectionstatechange');
      } else if (m.ev === 'negotiationneeded') {
        this.__emit('negotiationneeded');
      } else if (m.ev === 'track') {
        this.__emit('track', { track: null, streams: [], kind: m.kind });
      }
    }

    __request(op, a, b) {
      const req = ++seq;
      return new Promise((resolve, reject) => {
        pending.set(req, { resolve, reject });
        const r = bridge(op, this.__id, a || '', b || '', req);
        if (typeof r === 'string' && r.startsWith('error:')) {
          pending.delete(req);
          reject(new DOMException(r.slice(6).trim(), 'OperationError'));
        }
      });
    }

    addTransceiver(kind) {
      if (kind !== 'audio') throw new TypeError('only audio is supported for now');
      const r = bridge('addSender', this.__id, kind, '', 0);
      if (typeof r === 'string' && r.startsWith('error:')) throw new DOMException(r.slice(6).trim(), 'OperationError');
      return {};
    }

    createOffer() {
      return this.__request('createOffer', '', '').then((m) => ({ type: m.type, sdp: m.sdp }));
    }

    createAnswer() {
      return this.__request('createAnswer', '', '').then((m) => ({ type: m.type, sdp: m.sdp }));
    }

    setLocalDescription(d) {
      return this.__request('setLocal', d.type, d.sdp).then(() => {
        this.localDescription = new RTCSessionDescription(d);
        this.signalingState = d.type === 'offer' ? 'have-local-offer' : 'stable';
      });
    }

    setRemoteDescription(d) {
      return this.__request('setRemote', d.type, d.sdp).then(() => {
        this.remoteDescription = new RTCSessionDescription(d);
        this.signalingState = d.type === 'offer' ? 'have-remote-offer' : 'stable';
        const held = this.__pendingIce || [];
        this.__pendingIce = [];
        return Promise.all(held.map((c) => this.addIceCandidate(c)));
      });
    }

    addIceCandidate(c) {
      // Candidates can arrive before the remote description is set; webrtcbin drops them then, so hold them until it is.
      if (!this.remoteDescription) {
        this.__pendingIce = (this.__pendingIce || []).concat([c]);
        return Promise.resolve();
      }
      return this.__request('addIce', c.candidate, String(c.sdpMLineIndex ?? 0));
    }

    close() {
      bridge('close', this.__id, '', '', 0);
      this.connectionState = 'closed';
    }
  }

  window.RTCPeerConnection = RTCPeerConnection;
  window.webkitRTCPeerConnection = RTCPeerConnection;
  window.RTCSessionDescription = RTCSessionDescription;
  window.RTCIceCandidate = RTCIceCandidate;
  RTCPeerConnection.__dwrtc = true;
})();
)JS";

// ---- events to the page ----------------------------------------------------

static void json_append_escaped(GString *out, const char *s) {
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        switch (c) {
        case '"': g_string_append(out, "\\\""); break;
        case '\\': g_string_append(out, "\\\\"); break;
        case '\n': g_string_append(out, "\\n"); break;
        case '\r': g_string_append(out, "\\r"); break;
        case '\t': g_string_append(out, "\\t"); break;
        default:
            if (c < 0x20) g_string_append_printf(out, "\\u%04x", c);
            else g_string_append_c(out, (char)c);
        }
    }
}

static gboolean deliver_event(gpointer data) {
    Event *e = data;
    JSCValue *fn = jsc_context_get_value(e->ctx, "__dwrtcDispatch");
    if (fn && jsc_value_is_function(fn)) {
        JSCValue *arg = jsc_value_new_string(e->ctx, e->json);
        JSCValue *args[1] = { arg };
        JSCValue *r = jsc_value_function_callv(fn, 1, args);
        g_clear_object(&r);
        g_object_unref(arg);
    }
    g_clear_object(&fn);
    g_object_unref(e->ctx);
    g_free(e->json);
    g_free(e);
    return G_SOURCE_REMOVE;
}

// May be called from any thread: the event is delivered on the main loop.
static void post_event(JSCContext *ctx, char *json_owned) {
    Event *e = g_new0(Event, 1);
    e->ctx = g_object_ref(ctx);
    e->json = json_owned;
    g_idle_add_full(G_PRIORITY_DEFAULT, deliver_event, e, NULL);
}

static void post_result(Peer *p, int req, gboolean ok, const char *type, const char *sdp, const char *error) {
    GString *s = g_string_new("{\"ev\":\"result\",\"req\":");
    g_string_append_printf(s, "%d,\"ok\":%s", req, ok ? "true" : "false");
    if (type) {
        g_string_append(s, ",\"type\":\"");
        json_append_escaped(s, type);
        g_string_append_c(s, '"');
    }
    if (sdp) {
        g_string_append(s, ",\"sdp\":\"");
        json_append_escaped(s, sdp);
        g_string_append_c(s, '"');
    }
    if (error) {
        g_string_append(s, ",\"error\":\"");
        json_append_escaped(s, error);
        g_string_append_c(s, '"');
    }
    g_string_append_c(s, '}');
    post_event(p->ctx, g_string_free(s, FALSE));
}

// ---- webrtcbin signals and bus -------------------------------------------------

static gboolean on_bus_message(GstBus *bus, GstMessage *msg, gpointer user) {
    (void)bus;
    (void)user;
    if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
        GError *err = NULL;
        gst_message_parse_error(msg, &err, NULL);
        g_printerr("dwrtc: gstreamer error from %s: %s\n", GST_OBJECT_NAME(GST_MESSAGE_SRC(msg)), err ? err->message : "?");
        g_clear_error(&err);
    }
    return TRUE;
}

static void on_ice_candidate(GstElement *webrtc, guint mline, gchar *candidate, gpointer user) {
    (void)webrtc;
    Peer *p = user;
    GString *s = g_string_new("");
    g_string_printf(s, "{\"ev\":\"ice\",\"id\":%d,\"candidate\":\"", p->id);
    json_append_escaped(s, candidate);
    g_string_append_printf(s, "\",\"sdpMLineIndex\":%u}", mline);
    post_event(p->ctx, g_string_free(s, FALSE));
}

static void on_negotiation_needed(GstElement *webrtc, gpointer user) {
    (void)webrtc;
    Peer *p = user;
    post_event(p->ctx, g_strdup_printf("{\"ev\":\"negotiationneeded\",\"id\":%d}", p->id));
}

static const char *connection_state_nick(GstElement *webrtc) {
    GstWebRTCPeerConnectionState st;
    g_object_get(webrtc, "connection-state", &st, NULL);
    GEnumClass *ec = g_type_class_ref(GST_TYPE_WEBRTC_PEER_CONNECTION_STATE);
    GEnumValue *v = g_enum_get_value(ec, st);
    const char *nick = v ? v->value_nick : "unknown";
    g_type_class_unref(ec);
    return nick;
}

static void on_connection_state(GObject *webrtc, GParamSpec *pspec, gpointer user) {
    (void)pspec;
    Peer *p = user;
    GString *s = g_string_new("");
    g_string_printf(s, "{\"ev\":\"state\",\"id\":%d,\"state\":\"", p->id);
    json_append_escaped(s, connection_state_nick(GST_ELEMENT(webrtc)));
    g_string_append(s, "\"}");
    post_event(p->ctx, g_string_free(s, FALSE));
}

static GstPadProbeReturn count_received(GstPad *pad, GstPadProbeInfo *info, gpointer user) {
    (void)pad;
    (void)info;
    Peer *p = user;
    g_atomic_int_inc(&p->rx);
    return GST_PAD_PROBE_OK;
}

static void on_pad_added(GstElement *webrtc, GstPad *pad, gpointer user) {
    Peer *p = user;
    if (GST_PAD_DIRECTION(pad) != GST_PAD_SRC)
        return;

    GstElement *sink = gst_element_factory_make("fakesink", NULL);
    if (!sink)
        return;
    g_object_set(sink, "sync", FALSE, "async", FALSE, NULL);
    gst_bin_add(GST_BIN(p->pipe), sink);
    gst_element_sync_state_with_parent(sink);
    GstPad *sinkpad = gst_element_get_static_pad(sink, "sink");
    gst_pad_link(pad, sinkpad);
    gst_object_unref(sinkpad);
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, count_received, p, NULL);

    const char *kind = "unknown";
    GstCaps *caps = gst_pad_get_current_caps(pad);
    if (caps) {
        const GstStructure *st = gst_caps_get_structure(caps, 0);
        const char *media = gst_structure_get_string(st, "media");
        if (media)
            kind = media;
        gst_caps_unref(caps);
    }
    GString *s = g_string_new("");
    g_string_printf(s, "{\"ev\":\"track\",\"id\":%d,\"kind\":\"", p->id);
    json_append_escaped(s, kind);
    g_string_append(s, "\"}");
    post_event(p->ctx, g_string_free(s, FALSE));
    (void)webrtc;
}

// ---- operations ------------------------------------------------------------------

static Peer *peer_lookup(int id) {
    return peers ? g_hash_table_lookup(peers, GINT_TO_POINTER(id)) : NULL;
}

static char *op_create(JSCContext *ctx, const char *stun) {
    Peer *p = g_new0(Peer, 1);
    p->id = next_peer_id++;
    p->ctx = g_object_ref(ctx);
    p->pipe = gst_pipeline_new(NULL);
    p->webrtc = gst_element_factory_make("webrtcbin", NULL);
    if (!p->pipe || !p->webrtc) {
        g_printerr("dwrtc: webrtcbin is not available\n");
        g_object_unref(p->ctx);
        if (p->pipe) gst_object_unref(p->pipe);
        g_free(p);
        return g_strdup("error: webrtcbin is not available");
    }
    g_object_set(p->webrtc, "bundle-policy", GST_WEBRTC_BUNDLE_POLICY_MAX_BUNDLE, NULL);
    if (stun && *stun)
        g_object_set(p->webrtc, "stun-server", stun, NULL);
    gst_bin_add(GST_BIN(p->pipe), p->webrtc);

    g_signal_connect(p->webrtc, "on-ice-candidate", G_CALLBACK(on_ice_candidate), p);
    g_signal_connect(p->webrtc, "on-negotiation-needed", G_CALLBACK(on_negotiation_needed), p);
    g_signal_connect(p->webrtc, "notify::connection-state", G_CALLBACK(on_connection_state), p);
    g_signal_connect(p->webrtc, "pad-added", G_CALLBACK(on_pad_added), p);

    GstBus *bus = gst_pipeline_get_bus(GST_PIPELINE(p->pipe));
    gst_bus_add_watch(bus, on_bus_message, p);
    gst_object_unref(bus);

    gst_element_set_state(p->pipe, GST_STATE_PLAYING);
    if (!peers)
        peers = g_hash_table_new(g_direct_hash, g_direct_equal);
    g_hash_table_insert(peers, GINT_TO_POINTER(p->id), p);
    return g_strdup_printf("%d", p->id);
}

// A test tone in place of the microphone: audiotestsrc -> opus -> rtp -> webrtcbin.
static char *op_add_sender(Peer *p) {
    GstElement *src = gst_element_factory_make("audiotestsrc", NULL);
    GstElement *conv = gst_element_factory_make("audioconvert", NULL);
    GstElement *res = gst_element_factory_make("audioresample", NULL);
    GstElement *enc = gst_element_factory_make("opusenc", NULL);
    GstElement *pay = gst_element_factory_make("rtpopuspay", NULL);
    if (!src || !conv || !res || !enc || !pay)
        return g_strdup("error: audio encoder elements are missing");
    g_object_set(src, "is-live", TRUE, NULL);
    gst_bin_add_many(GST_BIN(p->pipe), src, conv, res, enc, pay, NULL);
    if (!gst_element_link_many(src, conv, res, enc, pay, NULL))
        return g_strdup("error: could not link the audio chain");

    GstPad *sinkpad = gst_element_request_pad_simple(p->webrtc, "sink_%u");
    // A request pad makes a transceiver with no codecs, so the offer would have no m-line. Give the newest transceiver its codec.
    GArray *transceivers = NULL;
    g_signal_emit_by_name(p->webrtc, "get-transceivers", &transceivers);
    if (transceivers && transceivers->len > 0) {
        GstWebRTCRTPTransceiver *trans = g_array_index(transceivers, GstWebRTCRTPTransceiver *, transceivers->len - 1);
        GstCaps *caps = gst_caps_from_string("application/x-rtp,media=audio,encoding-name=OPUS,payload=96,clock-rate=48000");
        g_object_set(trans, "codec-preferences", caps, NULL);
        gst_caps_unref(caps);
    }
    if (transceivers)
        g_array_unref(transceivers);
    GstPad *srcpad = gst_element_get_static_pad(pay, "src");
    GstPadLinkReturn lr = gst_pad_link(srcpad, sinkpad);
    gst_object_unref(srcpad);
    gst_object_unref(sinkpad);
    if (lr != GST_PAD_LINK_OK)
        return g_strdup("error: could not attach the audio to webrtcbin");

    gst_element_sync_state_with_parent(src);
    gst_element_sync_state_with_parent(conv);
    gst_element_sync_state_with_parent(res);
    gst_element_sync_state_with_parent(enc);
    gst_element_sync_state_with_parent(pay);
    return g_strdup("ok");
}

static void on_description_created(GstPromise *promise, gpointer user) {
    Request *r = user;
    const GstStructure *reply = gst_promise_get_reply(promise);
    GstWebRTCSessionDescription *desc = NULL;
    const char *field = r->offer ? "offer" : "answer";
    if (reply && gst_structure_get(reply, field, GST_TYPE_WEBRTC_SESSION_DESCRIPTION, &desc, NULL) && desc) {
        char *sdp = gst_sdp_message_as_text(desc->sdp);
        post_result(r->peer, r->req, TRUE, field, sdp, NULL);
        g_free(sdp);
    } else {
        post_result(r->peer, r->req, FALSE, NULL, NULL, "could not create the description");
    }
    if (desc)
        gst_webrtc_session_description_free(desc);
    gst_promise_unref(promise);
    g_free(r);
}

static char *op_create_description(Peer *p, gboolean offer, int req) {
    Request *r = g_new0(Request, 1);
    r->peer = p;
    r->req = req;
    r->offer = offer;
    GstPromise *promise = gst_promise_new_with_change_func(on_description_created, r, NULL);
    g_signal_emit_by_name(p->webrtc, offer ? "create-offer" : "create-answer", NULL, promise);
    return g_strdup("");
}

static void on_description_set(GstPromise *promise, gpointer user) {
    Request *r = user;
    const GstStructure *reply = gst_promise_get_reply(promise);
    gboolean ok = !(reply && gst_structure_has_field(reply, "error"));
    post_result(r->peer, r->req, ok, NULL, NULL, ok ? NULL : "could not set the description");
    gst_promise_unref(promise);
    g_free(r);
}

static char *op_set_description(Peer *p, const char *type, const char *sdp, gboolean local, int req) {
    GstWebRTCSDPType t;
    if (strcmp(type, "offer") == 0)
        t = GST_WEBRTC_SDP_TYPE_OFFER;
    else if (strcmp(type, "answer") == 0)
        t = GST_WEBRTC_SDP_TYPE_ANSWER;
    else
        return g_strdup("error: unsupported description type");

    GstSDPMessage *msg = NULL;
    gst_sdp_message_new(&msg);
    if (gst_sdp_message_parse_buffer((const guint8 *)sdp, (guint)strlen(sdp), msg) != GST_SDP_OK) {
        gst_sdp_message_free(msg);
        return g_strdup("error: the description is not valid SDP");
    }
    GstWebRTCSessionDescription *desc = gst_webrtc_session_description_new(t, msg); // takes msg
    Request *r = g_new0(Request, 1);
    r->peer = p;
    r->req = req;
    GstPromise *promise = gst_promise_new_with_change_func(on_description_set, r, NULL);
    g_signal_emit_by_name(p->webrtc, local ? "set-local-description" : "set-remote-description", desc, promise);
    gst_webrtc_session_description_free(desc);
    return g_strdup("");
}

static char *op_add_ice(Peer *p, const char *candidate, const char *mline, int req) {
    g_signal_emit_by_name(p->webrtc, "add-ice-candidate", (guint)atoi(mline), candidate);
    post_result(p, req, TRUE, NULL, NULL, NULL);
    return g_strdup("");
}

static void op_close(Peer *p) {
    gst_element_set_state(p->pipe, GST_STATE_NULL);
    g_hash_table_remove(peers, GINT_TO_POINTER(p->id));
    // The Peer is kept, not freed: GStreamer callbacks may still hold it. A later version can free it safely.
}

// ---- the bridge the page calls ------------------------------------------------------

static gchar *js_bridge(const char *op, gint id, const char *s1, const char *s2, gint req, gpointer user) {
    JSCContext *ctx = user;
    s1 = s1 ? s1 : "";
    s2 = s2 ? s2 : "";
    if (strcmp(op, "create") == 0)
        return op_create(ctx, s1);

    Peer *p = peer_lookup(id);
    if (!p)
        return g_strdup("error: no such connection");

    if (strcmp(op, "addSender") == 0)
        return op_add_sender(p);
    if (strcmp(op, "createOffer") == 0)
        return op_create_description(p, TRUE, req);
    if (strcmp(op, "createAnswer") == 0)
        return op_create_description(p, FALSE, req);
    if (strcmp(op, "setLocal") == 0)
        return op_set_description(p, s1, s2, TRUE, req);
    if (strcmp(op, "setRemote") == 0)
        return op_set_description(p, s1, s2, FALSE, req);
    if (strcmp(op, "addIce") == 0)
        return op_add_ice(p, s1, s2, req);
    if (strcmp(op, "close") == 0) {
        op_close(p);
        return g_strdup("ok");
    }
    if (strcmp(op, "stats") == 0)
        return g_strdup_printf("{\"rx\":%d,\"state\":\"%s\"}", g_atomic_int_get(&p->rx), connection_state_nick(p->webrtc));
    return g_strdup_printf("error: unknown operation %s", op);
}

// ---- hooking the page -----------------------------------------------------------------

static void on_window_object_cleared(WebKitScriptWorld *world, WebKitWebPage *page, WebKitFrame *frame, gpointer user) {
    (void)page;
    (void)user;
    JSCContext *ctx = webkit_frame_get_js_context_for_script_world(frame, world);
    if (!ctx)
        return;
    JSCValue *global = jsc_context_get_global_object(ctx);
    JSCValue *bridge = jsc_value_new_function(ctx, "__dwrtcBridge", G_CALLBACK(js_bridge), g_object_ref(ctx),
                                              g_object_unref, G_TYPE_STRING, 5,
                                              G_TYPE_STRING, G_TYPE_INT, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT);
    jsc_value_object_set_property(global, "__dwrtcBridge", bridge);
    JSCValue *r = jsc_context_evaluate(ctx, POLYFILL, -1);
    g_clear_object(&r);
    g_object_unref(bridge);
    g_object_unref(global);
}

G_MODULE_EXPORT void webkit_web_extension_initialize_with_user_data(WebKitWebExtension *extension, const GVariant *user_data) {
    (void)extension;
    (void)user_data;
    gst_init(NULL, NULL);
    g_signal_connect(webkit_script_world_get_default(), "window-object-cleared", G_CALLBACK(on_window_object_cleared), NULL);
}
