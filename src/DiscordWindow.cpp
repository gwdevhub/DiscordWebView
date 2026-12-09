#include "DiscordWindow.h"

#include <exception>
#include <filesystem>

#include "Application.h"
#include "Downloads.h"
#include "Host.h"
#include "PagePermissions.h"
#include "PageScript.h"

namespace {

constexpr const char* kDiscordUrl = "https://discord.com/app";
constexpr int kMinWidth = 480;
constexpr int kMinHeight = 360;

}  // namespace

DiscordWindow::DiscordWindow(Application& app) : MainWindow(app, WindowOptions{
                                                     .title = "Discord",
                                                     .width = 1280,
                                                     .height = 800,
                                                     .minWidth = kMinWidth,
                                                     .minHeight = kMinHeight,
                                                     // The library draws the resize strips along the edges, so the page doesn't.
                                                     .resizeEdges = true,
                                                     // Discord's page is opaque, so there is nothing to see through.
                                                     .transparent = false,
                                                     .hardwareAcceleration = HardwareAcceleration::Always,
                                                     // Shares the cache and its context with the program's own page.
                                                     .webCacheFolder = webCacheFolder(),
                                                     .webCacheLimit = kWebCacheLimit,
                                                 }) {
    // Downloads are saved to the Downloads folder, under the name the page suggests, and never over a file already there.
    setDownloadChooser([](const std::string& name) -> std::optional<std::filesystem::path> {
        const std::filesystem::path folder = downloadsFolder();
        try {
            std::filesystem::create_directories(folder);
        } catch (const std::exception&) {
            // Without the folder the platform's default is used.
            return std::nullopt;
        }
        return uniqueDownloadPath(folder, name);
    });
}

std::string DiscordWindow::devUrl() const {
    return kDiscordUrl;
}

std::string DiscordWindow::title() const {
    return "Discord";
}

void DiscordWindow::setUpdateAvailable(bool available) {
    runScript(std::string("window.gwSetUpdateNotice && window.gwSetUpdateNotice(") + (available ? "true" : "false") + ");");
}

void DiscordWindow::onPageLoaded() {
    runScript(kPageScript);
    setUpdateAvailable(app().updateAvailable());
}

// Discord's own page gets the microphone, camera and notifications; see PagePermissions.
std::optional<bool> DiscordWindow::onPermissionRequest(PagePermission permission, const std::string& pageUrl) {
    return discordPermission(permission, pageUrl);
}
