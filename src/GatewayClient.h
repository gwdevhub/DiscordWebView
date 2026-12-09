// Keeps a live connection to Discord's gateway on its own thread: it identifies or resumes, heartbeats, reconnects with backoff, and
// hands each dispatch to the callback. The callback runs on the gateway thread, so the caller must hand off to its own thread.
#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "Gateway.h"
#include "GatewaySession.h"
#include "WebSocket.h"

class GatewayClient {
public:
    struct Callbacks {
        // An event from the gateway: its name (for example "MESSAGE_CREATE") and its data.
        std::function<void(const std::string& type, const nlohmann::json& data)> dispatch;
        // The connection's state: "connecting", "online", "reconnecting", "rejected" (the code was refused) or "stopped".
        std::function<void(const std::string& state)> state;
    };

    GatewayClient(std::string token, Callbacks callbacks);
    ~GatewayClient();

    GatewayClient(const GatewayClient&) = delete;
    GatewayClient& operator=(const GatewayClient&) = delete;

    void start();
    // Stops the thread and waits for it. It returns within a second or two, even when a connection is open.
    void stop();
    // Queues a text frame to send on the connection, such as a request for part of the member list. Callers may use any thread.
    void send(std::string frame);

private:
    enum class Outcome { Resume, Identify, Stop };

    void run();
    Outcome serve(websocket::Connection& connection);
    bool sendAll(websocket::Connection& connection, const discord::gateway::Step& step);
    Outcome outcomeFor(discord::gateway::Reconnect reconnect);
    Outcome closed(std::uint16_t code);
    bool stopRequested();
    // Waits for the time, or until stop is asked. Returns false when stop was asked.
    bool pause(int milliseconds);
    void report(const std::string& state);

    discord::gateway::Session session_;
    Callbacks callbacks_;
    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stopping_ = false;
    // Frames queued by send, sent by the gateway thread in order.
    std::vector<std::string> outbound_;
    bool readyThisConnection_ = false;
    bool rejected_ = false;
    std::mt19937 random_{std::random_device{}()};
};
