// The gateway session rules: what to send after each packet, when to heartbeat, and whether to identify or resume. It doesn't own a
// socket, so it's checked without a network. The token is held here in memory only, and it's never put in an error or a log.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "Gateway.h"

namespace discord::gateway {

// What the connection should do after one packet.
struct Step {
    // Text frames to send, in order.
    std::vector<std::string> send;
    // A dispatch to deliver to the page, when the packet was one.
    std::optional<Packet> dispatch;
    // Close and reconnect this way, when the packet asks for it.
    std::optional<Reconnect> reconnect;
};

class Session {
public:
    explicit Session(std::string token);

    // The heartbeat interval from the server's Hello, in milliseconds. Missing until a Hello arrives.
    std::optional<std::int64_t> heartbeatInterval() const { return interval_; }

    // The address to reconnect to: the one READY gave, which is used for resuming.
    std::string resumeUrl() const { return resumeUrl_; }

    // Applies one packet from the server.
    Step handle(const Packet& packet);

    // A heartbeat is due. Returns the frame to send, or, when the last heartbeat was never acknowledged, asks for a resumable reconnect
    // since the connection is no longer answering.
    Step heartbeat();

    // Forgets the session, so the next connection identifies from scratch.
    void forget();

private:
    std::string identify() const;
    std::string resume() const;
    std::string beat() const;

    std::string token_;
    std::optional<std::int64_t> interval_;
    std::optional<std::int64_t> sequence_;
    std::string sessionId_;
    std::string resumeUrl_;
    bool awaitingAck_ = false;
};

}  // namespace discord::gateway
