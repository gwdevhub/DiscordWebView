// Gateway session checks: identify and resume, heartbeats, and when to reconnect. Platform-neutral.
#include <string>

#include <nlohmann/json.hpp>

#include "Check.h"
#include "GatewaySession.h"

namespace {

using namespace discord::gateway;

Packet hello() {
    return Packet{Opcode::Hello, std::nullopt, "", nlohmann::json{{"heartbeat_interval", 41250}}};
}

Packet dispatch(std::int64_t sequence, const std::string& type, nlohmann::json data) {
    return Packet{Opcode::Dispatch, sequence, type, std::move(data)};
}

void helloSetsIntervalAndIdentifies() {
    Session session("secret-token");
    const Step step = session.handle(hello());
    CHECK(session.heartbeatInterval() == std::optional<std::int64_t>(41250));
    CHECK(step.send.size() == 1);
    const auto sent = nlohmann::json::parse(step.send.empty() ? "{}" : step.send[0]);
    CHECK(sent["op"] == 2);
    CHECK(sent["d"]["token"] == "secret-token");
    CHECK(sent["d"]["intents"].get<int>() != 0);
    CHECK(sent["d"]["properties"]["browser"] == "DiscordWebView");
}

void identifyNamesTheClientNotABrowser() {
    Session session("t");
    const auto sent = nlohmann::json::parse(session.handle(hello()).send[0]);
    CHECK(sent["d"]["properties"]["os"] == "linux");
}

void readyKeepsSessionForResume() {
    Session session("t");
    session.handle(hello());
    const Step step = session.handle(dispatch(7, "READY", nlohmann::json{{"session_id", "sess-1"},
                                                                          {"resume_gateway_url", "wss://resume.example"}}));
    CHECK(step.dispatch.has_value());
    CHECK(session.resumeUrl() == "wss://resume.example");

    // A new connection after a hello resumes with the session id and the last sequence number, not identifying again.
    const Step again = session.handle(hello());
    const auto sent = nlohmann::json::parse(again.send[0]);
    CHECK(sent["op"] == 6);
    CHECK(sent["d"]["session_id"] == "sess-1");
    CHECK(sent["d"]["seq"] == 7);
}

void heartbeatCarriesLastSequence() {
    Session session("t");
    session.handle(hello());
    session.handle(dispatch(12, "MESSAGE_CREATE", nlohmann::json::object()));
    const Step beat = session.heartbeat();
    CHECK(beat.send.size() == 1);
    const auto sent = nlohmann::json::parse(beat.send.empty() ? "{}" : beat.send[0]);
    CHECK(sent["op"] == 1);
    CHECK(sent["d"] == 12);
    CHECK(!beat.reconnect.has_value());
}

void unansweredHeartbeatAsksForResume() {
    Session session("t");
    session.handle(hello());
    session.heartbeat();
    // No acknowledgement arrived, so the next beat finds the connection dead.
    const Step next = session.heartbeat();
    CHECK(next.send.empty());
    CHECK(next.reconnect == std::optional<Reconnect>(Reconnect::Resume));
}

void acknowledgedHeartbeatKeepsGoing() {
    Session session("t");
    session.handle(hello());
    session.heartbeat();
    session.handle(Packet{Opcode::HeartbeatAck, std::nullopt, "", nullptr});
    const Step next = session.heartbeat();
    CHECK(!next.reconnect.has_value());
    CHECK(next.send.size() == 1);
}

void reconnectRequestResumes() {
    Session session("t");
    const Step step = session.handle(Packet{Opcode::Reconnect, std::nullopt, "", nullptr});
    CHECK(step.reconnect == std::optional<Reconnect>(Reconnect::Resume));
}

void invalidSessionDecidesBetweenResumeAndIdentify() {
    Session resumable("t");
    resumable.handle(hello());
    resumable.handle(dispatch(3, "READY", nlohmann::json{{"session_id", "s"}}));
    CHECK(resumable.handle(Packet{Opcode::InvalidSession, std::nullopt, "", true}).reconnect ==
          std::optional<Reconnect>(Reconnect::Resume));

    // A session that can't be resumed is forgotten, so the next hello identifies from scratch.
    CHECK(resumable.handle(Packet{Opcode::InvalidSession, std::nullopt, "", false}).reconnect ==
          std::optional<Reconnect>(Reconnect::Identify));
    const auto sent = nlohmann::json::parse(resumable.handle(hello()).send[0]);
    CHECK(sent["op"] == 2);
}

void serverHeartbeatRequestIsAnswered() {
    Session session("t");
    session.handle(hello());
    const Step step = session.handle(Packet{Opcode::Heartbeat, std::nullopt, "", nullptr});
    CHECK(step.send.size() == 1);
}

void forgetClearsSessionAndSequence() {
    Session session("t");
    session.handle(hello());
    session.handle(dispatch(9, "READY", nlohmann::json{{"session_id", "s"}, {"resume_gateway_url", "wss://x"}}));
    session.forget();
    CHECK(session.resumeUrl().empty());
    const auto sent = nlohmann::json::parse(session.handle(hello()).send[0]);
    CHECK(sent["op"] == 2);
}

}  // namespace

void runGatewaySessionTests() {
    helloSetsIntervalAndIdentifies();
    identifyNamesTheClientNotABrowser();
    readyKeepsSessionForResume();
    heartbeatCarriesLastSequence();
    unansweredHeartbeatAsksForResume();
    acknowledgedHeartbeatKeepsGoing();
    reconnectRequestResumes();
    invalidSessionDecidesBetweenResumeAndIdentify();
    serverHeartbeatRequestIsAnswered();
    forgetClearsSessionAndSequence();
}
