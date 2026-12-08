// The window the program starts with: the page that shows the program's content, which is the React UI or, with --discord, Discord's
// web client. It keeps its place between runs and minimises to the tray when the taskbar isn't wanted.
#pragma once

#include <optional>
#include <string>

#include "WebViewWindow.h"

class Application;

class MainWindow : public WebViewWindow {
public:
    // The window's position on the screen and its size without the UI scale, as the window saved them.
    struct SavedFrame {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;

        bool operator==(const SavedFrame& other) const {
            return x == other.x && y == other.y && width == other.width && height == other.height;
        }
    };

    MainWindow(Application& app, WindowOptions options);

    // Puts the window where it was last saved, at the size it had. Called once, after open.
    void restoreFrame();

    // Shows or hides the page's update notice.
    virtual void setUpdateAvailable(bool available) = 0;

protected:
    Application& app() { return app_; }

    void onPageReady() override;
    void onClosed() override;
    void onFrameChanged() override;

private:
    Application& app_;
    bool frameRestored_ = false;
    std::optional<SavedFrame> lastSaved_;
};
