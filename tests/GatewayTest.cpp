// Gateway packet and close-code checks. Platform-neutral: the same test runs on Windows and Linux.
#include <string>

#include "Check.h"
#include "Gateway.h"

namespace {

using namespace discord::gateway;

bool parses(const std::string& text) {
    return parsePacket(text).has_value();
}

void dispatchKeepsTypeSequenceAndData() {
    const auto packet = parsePacket(R"({"op":0,"s":42,"t":"MESSAGE_CREATE","d":{"id":"1"}})");
    CHECK(packet.has_value());
    if (!packet) {
        return;
    }
    CHECK(packet->op == Opcode::Dispatch);
    CHECK(packet->sequence == std::optional<std::int64_t>(42));
    CHECK(packet->type == "MESSAGE_CREATE");
    CHECK(packet->data["id"].get<std::string>() == "1");
}

void heartbeatAckWithoutSequenceParses() {
    const auto packet = parsePacket(R"({"op":11,"s":null,"t":null,"d":null})");
    CHECK(packet.has_value());
    CHECK(packet && packet->op == Opcode::HeartbeatAck);
    CHECK(packet && !packet->sequence.has_value());
    CHECK(packet && packet->type.empty());
}

void missingDataIsNullNotAnError() {
    const auto packet = parsePacket(R"({"op":9})");
    CHECK(packet.has_value());
    CHECK(packet && packet->op == Opcode::InvalidSession);
    CHECK(packet && packet->data.is_null());
}

void unknownOpcodeIsRejected() {
    CHECK(!parses(R"({"op":99,"d":null})"));
    CHECK(!parses(R"({"op":2,"d":{}})"));
    CHECK(!parses(R"({"d":{}})"));
}

void malformedFramesAreRejected() {
    CHECK(!parses(""));
    CHECK(!parses("{"));
    CHECK(!parses("[]"));
    CHECK(!parses("\"op\""));
}

void badSequenceIsRejected() {
    CHECK(!parses(R"({"op":11,"s":-1})"));
    CHECK(!parses(R"({"op":11,"s":"4"})"));
    CHECK(!parses(R"({"op":11,"s":1.5})"));
}

void dispatchNeedsAType() {
    CHECK(!parses(R"({"op":0,"s":1,"d":{}})"));
    CHECK(!parses(R"({"op":0,"s":1,"t":"","d":{}})"));
    CHECK(!parses(R"({"op":0,"s":1,"t":5,"d":{}})"));
}

void nonDispatchMustNotHaveAType() {
    CHECK(!parses(R"({"op":10,"t":"READY","d":{}})"));
}

void oversizedFrameIsRejectedBeforeParsing() {
    const std::string huge(kMaxFrameBytes + 1, ' ');
    CHECK(!parses(huge));
}

void helloIntervalIsReadFromHello() {
    const auto hello = parsePacket(R"({"op":10,"d":{"heartbeat_interval":41250}})");
    CHECK(hello.has_value());
    CHECK(hello && helloInterval(*hello) == std::optional<std::int64_t>(41250));
}

void helloIntervalMustBePositive() {
    const auto zero = parsePacket(R"({"op":10,"d":{"heartbeat_interval":0}})");
    CHECK(zero && !helloInterval(*zero).has_value());
    const auto text = parsePacket(R"({"op":10,"d":{"heartbeat_interval":"41250"}})");
    CHECK(text && !helloInterval(*text).has_value());
    const auto other = parsePacket(R"({"op":11,"d":{"heartbeat_interval":41250}})");
    CHECK(other && !helloInterval(*other).has_value());
}

void closeCodesStopOnMalformedAndRateLimitCloses() {
    for (std::uint16_t code : {4001, 4002, 4003, 4004, 4005, 4008, 4010, 4011, 4012, 4013, 4014, 4015, 1008, 1009}) {
        CHECK(closeAction(code) == Reconnect::Stop);
    }
}

void closeCodesIdentifyAfterSessionFailures() {
    CHECK(closeAction(4007) == Reconnect::Identify);
    CHECK(closeAction(4009) == Reconnect::Identify);
}

void otherCloseCodesResume() {
    CHECK(closeAction(1006) == Reconnect::Resume);
    CHECK(closeAction(1000) == Reconnect::Resume);
    CHECK(closeAction(4006) == Reconnect::Resume);
    CHECK(closeAction(4016) == Reconnect::Resume);
}

}  // namespace

void runGatewayTests() {
    dispatchKeepsTypeSequenceAndData();
    heartbeatAckWithoutSequenceParses();
    missingDataIsNullNotAnError();
    unknownOpcodeIsRejected();
    malformedFramesAreRejected();
    badSequenceIsRejected();
    dispatchNeedsAType();
    nonDispatchMustNotHaveAType();
    oversizedFrameIsRejectedBeforeParsing();
    helloIntervalIsReadFromHello();
    helloIntervalMustBePositive();
    closeCodesStopOnMalformedAndRateLimitCloses();
    closeCodesIdentifyAfterSessionFailures();
    otherCloseCodesResume();
}
