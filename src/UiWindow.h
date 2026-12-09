// The program's own UI window: the React page built from frontend/, in a frameless window. It talks to the host through the same bridge as
// the other windows, and has no Discord page in it.
#pragma once

#include <atomic>
#include <map>

#include "Members.h"
#include <memory>
#include <string>

#include <nlohmann/json.hpp>

#include "MainWindow.h"
#include "Store.h"
#include "Unread.h"

class Application;
class GatewayClient;

class UiWindow : public MainWindow {
public:
    explicit UiWindow(Application& app);
    ~UiWindow() override;

    std::string html() const override;
    std::string title() const override;
    // Sent as the "update" event, which the page listens for.
    void setUpdateAvailable(bool available) override;

private:
    // Starts the live connection with the saved code, or restarts it. Stopping it doesn't wait, unless wait is set.
    void startLive();
    void stopLive(bool wait);
    // Handles one gateway event on the window's thread, and sends the page what it shows.
    void gatewayEvent(const std::string& type, const nlohmann::json& data);
    // Applies a thread event to its server's active threads, and tells the page when they changed.
    void applyThreadEvent(const std::string& type, const nlohmann::json& data);
    // Sends the unread state to the page and shows the mention count on the launcher icon.
    void publishUnread();
    // Cleared when the window closes, so work still running in the background doesn't touch a window that has gone.
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
    // The live connection's own flag, so a restarted connection's older work is ignored.
    std::shared_ptr<std::atomic<bool>> liveAlive_;
    std::unique_ptr<GatewayClient> gateway_;
    // The local store holds everything shown from Discord. The window's thread is the only one that touches it, so it needs no lock.
    // Declared before the tracker, which reads from it.
    discord::Store store_;
    discord::unread::Tracker unread_;
    // The signed-in user's id, from READY. Reactions are matched against it to tell the user's own.
    std::string selfId_;
    // The active threads of each server, by server id, as the gateway sends them. Only the window's thread touches them.
    std::map<std::string, nlohmann::json> threads_;
    // Each server's roles, for the colours of its members. The member list of each channel, and how far down it has been asked for.
    std::map<std::string, discord::members::Roles> roles_;
    // Member lists are named by Discord's list id (for most channels, "everyone"). A channel is bound to the list its reply came with.
    std::map<std::string, discord::members::List> memberLists_;
    std::map<std::string, std::string> listByChannel_;
    // Per server, the channels whose list request has not been answered yet, oldest first.
    std::map<std::string, std::vector<std::string>> awaitingList_;
    std::map<std::string, int> memberRange_;
};
