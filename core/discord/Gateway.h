// Gateway packets: the envelope every packet arrives in, the Hello interval, and what a close code means for reconnecting.
// Ported from Serein's discord-gateway crate (ViceVerse-cz/Serein, MIT OR Apache-2.0). Only the parsing rules are here; the
// socket and the session state are not.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace discord::gateway {

// The opcodes the client receives. Serein's client also sends Identify (2) and Resume (6), which come with the transport.
enum class Opcode : int {
    Dispatch = 0,
    Heartbeat = 1,
    Reconnect = 7,
    InvalidSession = 9,
    Hello = 10,
    HeartbeatAck = 11,
};

struct Packet {
    Opcode op = Opcode::Dispatch;
    // The sequence number "s". Missing on packets that carry none.
    std::optional<std::int64_t> sequence;
    // The event name "t". Set only on dispatches.
    std::string type;
    // The payload "d". Null when the packet has none.
    nlohmann::json data;
};

// Frames larger than this are refused, as Serein does, so a hostile server can't make the client parse unbounded input.
inline constexpr std::size_t kMaxFrameBytes = 64u * 1024u * 1024u;

// The packet in one text frame. Missing when the frame is too large, isn't a JSON object, has an unknown opcode, a bad sequence
// number, a type on a non-dispatch, or no type on a dispatch. A frame that can't be read is not processed at all.
std::optional<Packet> parsePacket(std::string_view text);

// The heartbeat interval in milliseconds, from a Hello packet. Missing for any other packet, or when the interval isn't a positive
// integer.
std::optional<std::int64_t> helloInterval(const Packet& packet);

enum class Reconnect { Resume, Identify, Stop };

// What a close code means for the connection. Stops on malformed traffic and rate-limit closes even where Discord allows
// reconnecting, because replaying the same producer could repeat the violation. 4015 (too many user-account sessions, unofficial)
// also stops, since every identify adds a session.
Reconnect closeAction(std::uint16_t code);

}  // namespace discord::gateway
