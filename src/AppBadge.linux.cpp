// The launcher count on Linux, as KDE Plasma and the Ubuntu dock read it: a session bus signal naming the desktop entry and carrying the
// count. GIO is opened when first needed, so the program still starts on a system without it.
#include "AppBadge.h"

#include <dlfcn.h>

#include <string>

namespace {

// The desktop entry the launcher matches the app to.
constexpr const char* kAppUri = "application://discord-webview.desktop";
constexpr int kSessionBus = 2;  // G_BUS_TYPE_SESSION

struct GioApi {
    void* (*bus_get_sync)(int, void*, void**) = nullptr;
    int (*emit_signal)(void*, const char*, const char*, const char*, const char*, void*, void**) = nullptr;
    void* (*variant_new_parsed)(const char*, ...) = nullptr;
    void (*error_free)(void*) = nullptr;
    void* bus = nullptr;
};

// The session bus connection, made on the first call. Null when there is no session bus, so nothing is shown.
GioApi& api() {
    static GioApi loaded = [] {
        GioApi gio;
        void* library = dlopen("libgio-2.0.so.0", RTLD_LAZY | RTLD_LOCAL);
        if (!library) return gio;
        gio.bus_get_sync = reinterpret_cast<decltype(gio.bus_get_sync)>(dlsym(library, "g_bus_get_sync"));
        gio.emit_signal = reinterpret_cast<decltype(gio.emit_signal)>(dlsym(library, "g_dbus_connection_emit_signal"));
        gio.variant_new_parsed = reinterpret_cast<decltype(gio.variant_new_parsed)>(dlsym(library, "g_variant_new_parsed"));
        gio.error_free = reinterpret_cast<decltype(gio.error_free)>(dlsym(library, "g_error_free"));
        if (gio.bus_get_sync && gio.emit_signal && gio.variant_new_parsed && gio.error_free) {
            void* error = nullptr;
            gio.bus = gio.bus_get_sync(kSessionBus, nullptr, &error);
            if (error) gio.error_free(error);
        }
        return gio;
    }();
    return loaded;
}

}  // namespace

void setAppBadge(int count) {
    GioApi& gio = api();
    if (!gio.bus) return;
    const int shown = count > 0 ? count : 0;
    // The parameters are "(application uri, {properties})", written as GVariant text.
    const std::string text = std::string("('") + kAppUri + "', {'count': <int64 " + std::to_string(shown) + ">, 'count-visible': <" +
                             (shown > 0 ? "true" : "false") + ">})";
    void* parameters = gio.variant_new_parsed(text.c_str());
    void* error = nullptr;
    gio.emit_signal(gio.bus, nullptr, "/", "com.canonical.Unity.LauncherEntry", "Update", parameters, &error);
    if (error) gio.error_free(error);
}
