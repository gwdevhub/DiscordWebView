#include "UiWindow.h"

#include "UiPage.h"

#ifndef DW_BUILD_NUMBER
#define DW_BUILD_NUMBER 0
#endif

namespace {

constexpr const char* kTitle = "Discord";
// The data calls answer with this until the account is connected, and the page shows it.
constexpr const char* kNotConnected = "Discord isn't connected yet, so there is nothing to show.";

}  // namespace

UiWindow::UiWindow(Application& app) : MainWindow(app, WindowOptions{
                                                    .title = kTitle,
                                                    .width = 1280,
                                                    .height = 800,
                                                    .minWidth = 480,
                                                    .minHeight = 360,
                                                    // The library draws the resize strips along the edges, so the page doesn't.
                                                    .resizeEdges = true,
                                                    // The page is opaque, so there is nothing to see through.
                                                    .transparent = false,
                                                    .hardwareAcceleration = HardwareAcceleration::Always,
                                                }) {
    auto& methods = handler();
    // The build number is what the update check compares, so the page can show the same version as the program.
    methods.on("version", [](WebViewWindow&, const Json&, const Reply& reply) {
        reply.result(std::to_string(DW_BUILD_NUMBER));
    });
    for (const char* name : {"guilds", "channels", "messages"}) {
        methods.on(name, [](WebViewWindow&, const Json&, const Reply& reply) {
            reply.error(kNotConnected);
        });
    }
}

std::string UiWindow::html() const {
    return uiPageHtml();
}

std::string UiWindow::title() const {
    return kTitle;
}

void UiWindow::setUpdateAvailable(bool available) {
    emit("update", Json{{"available", available}});
}
