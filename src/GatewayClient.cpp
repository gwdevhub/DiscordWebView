#include "GatewayClient.h"

#include <algorithm>
#include <chrono>
#include <optional>

namespace {

constexpr const char* kGatewayUrl = "wss://gateway.discord.gg/?v=9&encoding=json";
constexpr int kMinBackoffMs = 1000;
constexpr int kMaxBackoffMs = 60000;
// The longest the thread waits for a message before it checks for stop and heartbeat time.
constexpr int kPollMs = 500;

// Discord's resume address has no query, so the version and encoding are added to it.
std::string withQuery(const std::string& address) {
    return address.find('?') == std::string::npos ? address + "/?v=9&encoding=json" : address;
}

}  // namespace

using discord::gateway::Reconnect;

GatewayClient::GatewayClient(std::string token, Callbacks callbacks)
    : session_(std::move(token)), callbacks_(std::move(callbacks)) {}

GatewayClient::~GatewayClient() {
    stop();
}

void GatewayClient::start() {
    if (thread_.joinable()) return;
    {
        std::lock_guard lock(mutex_);
        stopping_ = false;
    }
    thread_ = std::thread([this] { run(); });
}

void GatewayClient::stop() {
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

bool GatewayClient::stopRequested() {
    std::lock_guard lock(mutex_);
    return stopping_;
}

bool GatewayClient::pause(int milliseconds) {
    std::unique_lock lock(mutex_);
    wake_.wait_for(lock, std::chrono::milliseconds(milliseconds), [this] { return stopping_; });
    return !stopping_;
}

void GatewayClient::send(std::string frame) {
    {
        std::lock_guard lock(mutex_);
        outbound_.push_back(std::move(frame));
    }
    wake_.notify_all();
}

void GatewayClient::report(const std::string& state) {
    if (callbacks_.state) callbacks_.state(state);
}

void GatewayClient::run() {
    std::string address = kGatewayUrl;
    int backoff = kMinBackoffMs;
    for (;;) {
        if (stopRequested()) break;
        report("connecting");
        std::string error;
        auto connection = websocket::Connection::open(address, error);
        Outcome outcome = Outcome::Resume;
        if (connection) {
            readyThisConnection_ = false;
            outcome = serve(*connection);
            connection->close();
            connection.reset();
            if (readyThisConnection_) backoff = kMinBackoffMs;
        }
        if (stopRequested() || outcome == Outcome::Stop) break;

        if (outcome == Outcome::Identify) session_.forget();
        address = session_.resumeUrl().empty() ? kGatewayUrl : withQuery(session_.resumeUrl());
        report("reconnecting");
        if (!pause(backoff)) break;
        backoff = std::min(backoff * 2, kMaxBackoffMs);
    }
    // A rejected code has already been reported, so the stop isn't reported over it.
    if (!rejected_) report("stopped");
}

GatewayClient::Outcome GatewayClient::serve(websocket::Connection& connection) {
    using clock = std::chrono::steady_clock;
    std::optional<clock::time_point> nextBeat;
    std::optional<std::int64_t> interval;

    for (;;) {
        if (stopRequested()) return Outcome::Stop;

        const auto now = clock::now();
        if (nextBeat && now >= *nextBeat) {
            const discord::gateway::Step beat = session_.heartbeat();
            if (beat.reconnect) return outcomeFor(*beat.reconnect);
            if (!sendAll(connection, beat)) return Outcome::Resume;
            nextBeat = now + std::chrono::milliseconds(*interval);
        }

        // Frames queued from other threads go out before the next wait for a packet.
        std::vector<std::string> queued;
        {
            std::lock_guard lock(mutex_);
            queued.swap(outbound_);
        }
        for (const std::string& frame : queued) {
            if (!connection.send(websocket::Kind::Text, frame)) return Outcome::Resume;
        }

        int wait = kPollMs;
        if (nextBeat) {
            const auto untilBeat = std::chrono::duration_cast<std::chrono::milliseconds>(*nextBeat - now).count();
            wait = static_cast<int>(std::clamp<long long>(untilBeat, 0, kPollMs));
        }

        websocket::Message message;
        std::string error;
        const websocket::Parse parsed = connection.receive(message, wait, error);
        if (parsed == websocket::Parse::NeedMore) continue;
        if (parsed == websocket::Parse::Invalid) return Outcome::Resume;

        if (message.kind == websocket::Kind::Close) return closed(websocket::closeCode(message));
        if (message.kind == websocket::Kind::Ping) {
            if (!connection.send(websocket::Kind::Pong, message.payload)) return Outcome::Resume;
            continue;
        }
        if (message.kind != websocket::Kind::Text) continue;

        const auto packet = discord::gateway::parsePacket(message.payload);
        if (!packet) continue;

        const discord::gateway::Step step = session_.handle(*packet);
        if (!sendAll(connection, step)) return Outcome::Resume;

        if (packet->op == discord::gateway::Opcode::Hello) {
            interval = session_.heartbeatInterval();
            if (!interval || *interval <= 0) return Outcome::Resume;
            // The first beat comes at a random point in the first interval, as Discord asks, so clients don't beat in step.
            std::uniform_real_distribution<double> jitter(0.0, 1.0);
            nextBeat = clock::now() + std::chrono::milliseconds(static_cast<long long>(jitter(random_) * double(*interval)));
        }
        if (packet->op == discord::gateway::Opcode::Dispatch && (packet->type == "READY" || packet->type == "RESUMED")) {
            readyThisConnection_ = true;
            report("online");
        }
        if (step.dispatch && callbacks_.dispatch) callbacks_.dispatch(step.dispatch->type, step.dispatch->data);
        if (step.reconnect) return outcomeFor(*step.reconnect);
    }
}

bool GatewayClient::sendAll(websocket::Connection& connection, const discord::gateway::Step& step) {
    for (const std::string& frame : step.send) {
        if (!connection.send(websocket::Kind::Text, frame)) return false;
    }
    return true;
}

GatewayClient::Outcome GatewayClient::outcomeFor(Reconnect reconnect) {
    switch (reconnect) {
        case Reconnect::Resume: return Outcome::Resume;
        case Reconnect::Identify: return Outcome::Identify;
        case Reconnect::Stop: return Outcome::Stop;
    }
    return Outcome::Stop;
}

GatewayClient::Outcome GatewayClient::closed(std::uint16_t code) {
    // 4004 means the code itself was refused. Retrying would only be refused again, so the page is told to ask for a new one.
    if (code == 4004) {
        rejected_ = true;
        report("rejected");
        return Outcome::Stop;
    }
    return outcomeFor(discord::gateway::closeAction(code));
}
