// The program's own UI window: the React page built from frontend/, in a frameless window. It talks to the host through the same bridge as
// the other windows, and has no Discord page in it.
#pragma once

#include <string>

#include "MainWindow.h"

class Application;

class UiWindow : public MainWindow {
public:
    explicit UiWindow(Application& app);

    std::string html() const override;
    std::string title() const override;
    // Sent as the "update" event, which the page listens for.
    void setUpdateAvailable(bool available) override;
};
