// Shows Discord's web client in a WebViewWindow window. Nothing from Discord is bundled here: the page is loaded from
// discord.com at run time. The windows and what they share are in Application.h.

#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>

#include "AppIcon.h"
#include "Application.h"
#include "Host.h"
#include "UpdateCheck.h"
#include "WebViewWindow.h"

int main(int argc, char** argv) {
    try {
        // A copy that's already running is asked to show its window, and this start ends.
        if (forwardShowRequest()) {
            return 0;
        }
        // The program's own React page is the default. --discord opens Discord's web client instead.
        bool useDiscord = false;
        bool useWebRtcShim = false;
        for (int i = 1; i < argc; ++i) {
            useDiscord = useDiscord || std::strcmp(argv[i], "--discord") == 0;
            useWebRtcShim = useWebRtcShim || std::strcmp(argv[i], "--webrtc-shim") == 0;
        }
#ifndef _WIN32
        // The shim gives the pages an RTCPeerConnection, which the system's WebKitGTK lacks. It's opt-in until the shim sends the
        // microphone: until then a call would send a test tone.
        if (useWebRtcShim) {
            const auto folder = executableFolder() / "webprocess";
            if (std::filesystem::exists(folder / "libdwrtc_ext.so")) {
                setWebProcessExtensions(WebProcessExtensions{folder, "dwrtc"});
            } else {
                std::fprintf(stderr, "--webrtc-shim: the shim isn't installed beside the program, so calls stay unavailable.\n");
            }
        }
#endif
        setApplicationName("Discord");
        setApplicationIcon(kAppIconPng);
        initializeWindowing();
        // An update leaves its old program beside the new one, and the new one removes it on its first start.
        if (const auto current = currentExecutable(); !current.empty()) {
            removeUpdateLeftovers(current);
        }
        Application app(useDiscord ? MainPage::Discord : MainPage::Ui);
        // Listening starts before the window opens, so a start made while it's opening is handed over too. Each request is passed
        // to the window's thread.
        listenForShowRequests([&app] { runOnUiThread([&app] { app.showMain(); }); });
        app.run();
        stopListeningForShowRequests();
    } catch (const RuntimeMissingError&) {
        // The dialog has already said what's missing.
        return 1;
    } catch (const std::exception& error) {
        showError(error.what());
        return 1;
    }
    return 0;
}
