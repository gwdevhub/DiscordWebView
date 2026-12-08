// Shows Discord's web client in a WebViewWindow window. Nothing from Discord is bundled here: the page is loaded from
// discord.com at run time. The windows and what they share are in Application.h.

#include <cstring>
#include <exception>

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
        setApplicationName("Discord");
        setApplicationIcon(kAppIconPng);
        initializeWindowing();
        // An update leaves its old program beside the new one, and the new one removes it on its first start.
        if (const auto current = currentExecutable(); !current.empty()) {
            removeUpdateLeftovers(current);
        }
        // --ui opens the program's own React page instead of Discord's web client. Discord stays the default until the UI can do its work.
        bool useUi = false;
        for (int i = 1; i < argc; ++i) {
            useUi = useUi || std::strcmp(argv[i], "--ui") == 0;
        }
        Application app(useUi ? MainPage::Ui : MainPage::Discord);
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
