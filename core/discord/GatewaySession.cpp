#include "GatewaySession.h"

namespace discord::gateway {

namespace {

constexpr int kOpHeartbeat = 1;
constexpr int kOpIdentify = 2;
constexpr int kOpResume = 6;

// GUILDS, GUILD_MESSAGES, GUILD_MESSAGE_REACTIONS, DIRECT_MESSAGES, DIRECT_MESSAGE_REACTIONS and MESSAGE_CONTENT.
constexpr std::int64_t kIntents = (1 << 0) | (1 << 9) | (1 << 10) | (1 << 12) | (1 << 13) | (1 << 15);

// The client says what it is, and nothing about a browser it isn't.
nlohmann::json properties() {
    return {{"os", "linux"}, {"browser", "DiscordWebView"}, {"device", "DiscordWebView"}};
}

}  // namespace

Session::Session(std::string token) : token_(std::move(token)) {}

std::string Session::identify() const {
    return nlohmann::json{{"op", kOpIdentify},
                          {"d", {{"token", token_}, {"properties", properties()}, {"intents", kIntents}}}}
        .dump();
}

std::string Session::resume() const {
    return nlohmann::json{{"op", kOpResume},
                          {"d", {{"token", token_}, {"session_id", sessionId_}, {"seq", sequence_ ? nlohmann::json(*sequence_) : nlohmann::json(nullptr)}}}}
        .dump();
}

std::string Session::beat() const {
    return nlohmann::json{{"op", kOpHeartbeat}, {"d", sequence_ ? nlohmann::json(*sequence_) : nlohmann::json(nullptr)}}.dump();
}

Step Session::handle(const Packet& packet) {
    Step step;
    switch (packet.op) {
        case Opcode::Hello:
            interval_ = helloInterval(packet);
            // A resumable session picks up where it left off. Otherwise the client identifies again.
            step.send.push_back(sessionId_.empty() ? identify() : resume());
            awaitingAck_ = false;
            break;
        case Opcode::HeartbeatAck:
            awaitingAck_ = false;
            break;
        case Opcode::Heartbeat:
            // The server asked for a beat now.
            step.send.push_back(beat());
            awaitingAck_ = true;
            break;
        case Opcode::Reconnect:
            step.reconnect = Reconnect::Resume;
            break;
        case Opcode::InvalidSession: {
            // "true" means the session can still be resumed. "false" means it can't, so the client identifies again.
            const bool resumable = packet.data.is_boolean() && packet.data.get<bool>();
            if (!resumable) forget();
            step.reconnect = resumable ? Reconnect::Resume : Reconnect::Identify;
            break;
        }
        case Opcode::Dispatch:
            if (packet.sequence) sequence_ = *packet.sequence;
            if (packet.type == "READY" && packet.data.is_object()) {
                const auto id = packet.data.find("session_id");
                if (id != packet.data.end() && id->is_string()) sessionId_ = id->get<std::string>();
                const auto url = packet.data.find("resume_gateway_url");
                if (url != packet.data.end() && url->is_string()) resumeUrl_ = url->get<std::string>();
            }
            step.dispatch = packet;
            break;
    }
    return step;
}

Step Session::heartbeat() {
    Step step;
    if (awaitingAck_) {
        // The last beat was never answered, so the connection is dead. Resume on a new one.
        step.reconnect = Reconnect::Resume;
        return step;
    }
    awaitingAck_ = true;
    step.send.push_back(beat());
    return step;
}

void Session::forget() {
    sessionId_.clear();
    resumeUrl_.clear();
    sequence_.reset();
}

}  // namespace discord::gateway
