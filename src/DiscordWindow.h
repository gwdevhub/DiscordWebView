// The window that shows Discord's web client. Discord loads in it directly, hidden until its page reports ready, so the loading window
// covers the wait without a second load.
#pragma once

#include <optional>
#include <string>

#include "MainWindow.h"

class Application;

class DiscordWindow : public MainWindow {
public:
    explicit DiscordWindow(Application& app);

    std::string devUrl() const override;
    std::string title() const override;
    void setUpdateAvailable(bool available) override;

protected:
    void onPageLoaded() override;
    std::optional<bool> onPermissionRequest(PagePermission permission, const std::string& pageUrl) override;
};
