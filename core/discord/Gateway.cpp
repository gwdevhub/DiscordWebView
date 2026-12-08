#include "Gateway.h"

namespace discord::gateway {

namespace {

std::optional<Opcode> opcodeFrom(std::int64_t value) {
    switch (value) {
        case 0: return Opcode::Dispatch;
        case 1: return Opcode::Heartbeat;
        case 7: return Opcode::Reconnect;
        case 9: return Opcode::InvalidSession;
        case 10: return Opcode::Hello;
        case 11: return Opcode::HeartbeatAck;
        default: return std::nullopt;
    }
}

}  // namespace

std::optional<Packet> parsePacket(std::string_view text) {
    if (text.size() > kMaxFrameBytes) {
        return std::nullopt;
    }
    const nlohmann::json root = nlohmann::json::parse(text, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return std::nullopt;
    }

    const auto op = root.find("op");
    if (op == root.end() || !op->is_number_integer()) {
        return std::nullopt;
    }
    const auto opcode = opcodeFrom(op->get<std::int64_t>());
    if (!opcode) {
        return std::nullopt;
    }

    Packet packet;
    packet.op = *opcode;

    const auto sequence = root.find("s");
    if (sequence != root.end() && !sequence->is_null()) {
        if (!sequence->is_number_integer() || sequence->get<std::int64_t>() < 0) {
            return std::nullopt;
        }
        packet.sequence = sequence->get<std::int64_t>();
    }

    const auto type = root.find("t");
    const bool hasType = type != root.end() && !type->is_null();
    if (hasType && (!type->is_string() || type->get<std::string>().empty())) {
        return std::nullopt;
    }
    if (packet.op == Opcode::Dispatch) {
        if (!hasType) {
            return std::nullopt;
        }
        packet.type = type->get<std::string>();
    } else if (hasType) {
        return std::nullopt;
    }

    const auto data = root.find("d");
    if (data != root.end()) {
        packet.data = *data;
    }
    return packet;
}

std::optional<std::int64_t> helloInterval(const Packet& packet) {
    if (packet.op != Opcode::Hello || !packet.data.is_object()) {
        return std::nullopt;
    }
    const auto interval = packet.data.find("heartbeat_interval");
    if (interval == packet.data.end() || !interval->is_number_integer() || interval->get<std::int64_t>() <= 0) {
        return std::nullopt;
    }
    return interval->get<std::int64_t>();
}

Reconnect closeAction(std::uint16_t code) {
    if ((code >= 4001 && code <= 4005) || code == 4008 || (code >= 4010 && code <= 4015) || code == 1008 || code == 1009) {
        return Reconnect::Stop;
    }
    if (code == 4007 || code == 4009) {
        return Reconnect::Identify;
    }
    return Reconnect::Resume;
}

}  // namespace discord::gateway
