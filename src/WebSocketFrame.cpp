#include "WebSocketFrame.h"

#include "Gateway.h"

namespace websocket {

namespace {

std::uint8_t opcodeOf(Kind kind) {
    switch (kind) {
        case Kind::Text: return 0x1;
        case Kind::Binary: return 0x2;
        case Kind::Close: return 0x8;
        case Kind::Ping: return 0x9;
        case Kind::Pong: return 0xA;
    }
    return 0x1;
}

bool kindOf(std::uint8_t opcode, Kind& kind) {
    switch (opcode) {
        case 0x1: kind = Kind::Text; return true;
        case 0x2: kind = Kind::Binary; return true;
        case 0x8: kind = Kind::Close; return true;
        case 0x9: kind = Kind::Ping; return true;
        case 0xA: kind = Kind::Pong; return true;
        default: return false;
    }
}

bool isControl(Kind kind) {
    return kind == Kind::Close || kind == Kind::Ping || kind == Kind::Pong;
}

}  // namespace

std::string encodeClientFrame(Kind kind, std::string_view payload, const std::array<std::uint8_t, 4>& mask) {
    std::string out;
    out.push_back(static_cast<char>(0x80 | opcodeOf(kind)));
    const std::size_t size = payload.size();
    if (size < 126) {
        out.push_back(static_cast<char>(0x80 | size));
    } else if (size <= 0xFFFF) {
        out.push_back(static_cast<char>(0x80 | 126));
        out.push_back(static_cast<char>((size >> 8) & 0xFF));
        out.push_back(static_cast<char>(size & 0xFF));
    } else {
        out.push_back(static_cast<char>(0x80 | 127));
        for (int shift = 56; shift >= 0; shift -= 8) {
            out.push_back(static_cast<char>((static_cast<std::uint64_t>(size) >> shift) & 0xFF));
        }
    }
    for (const std::uint8_t byte : mask) out.push_back(static_cast<char>(byte));
    for (std::size_t i = 0; i < size; ++i) {
        out.push_back(static_cast<char>(static_cast<std::uint8_t>(payload[i]) ^ mask[i % 4]));
    }
    return out;
}

std::uint16_t closeCode(const Message& message) {
    if (message.kind != Kind::Close || message.payload.size() < 2) return 1005;
    return static_cast<std::uint16_t>((static_cast<std::uint8_t>(message.payload[0]) << 8) |
                                      static_cast<std::uint8_t>(message.payload[1]));
}

void FrameReader::feed(std::string_view bytes) {
    // Drop what has been read, so the buffer holds only what's still waiting.
    if (offset_ > 0) {
        buffer_.erase(0, offset_);
        offset_ = 0;
    }
    buffer_.append(bytes);
}

Parse FrameReader::next(Message& message, std::string& error) {
    for (;;) {
        const std::string_view rest = std::string_view(buffer_).substr(offset_);
        if (rest.size() < 2) return Parse::NeedMore;

        const auto first = static_cast<std::uint8_t>(rest[0]);
        const auto second = static_cast<std::uint8_t>(rest[1]);
        const bool fin = (first & 0x80) != 0;
        if ((first & 0x70) != 0) {
            error = "a reserved bit is set";
            return Parse::Invalid;
        }
        if ((second & 0x80) != 0) {
            error = "the server masked a frame";
            return Parse::Invalid;
        }

        std::size_t header = 2;
        std::uint64_t length = second & 0x7F;
        if (length == 126) {
            if (rest.size() < 4) return Parse::NeedMore;
            length = (static_cast<std::uint64_t>(static_cast<std::uint8_t>(rest[2])) << 8) | static_cast<std::uint8_t>(rest[3]);
            header = 4;
        } else if (length == 127) {
            if (rest.size() < 10) return Parse::NeedMore;
            length = 0;
            for (std::size_t i = 2; i < 10; ++i) length = (length << 8) | static_cast<std::uint8_t>(rest[i]);
            header = 10;
            if ((length >> 63) != 0) {
                error = "a frame length is out of range";
                return Parse::Invalid;
            }
        }
        if (length > discord::gateway::kMaxFrameBytes) {
            error = "a frame is too large";
            return Parse::Invalid;
        }
        if (rest.size() < header + length) return Parse::NeedMore;

        Kind kind = Kind::Text;
        if (!kindOf(first & 0x0F, kind) && (first & 0x0F) != 0x0) {
            error = "an unknown frame type";
            return Parse::Invalid;
        }
        const std::string_view payload = rest.substr(header, static_cast<std::size_t>(length));
        offset_ += header + static_cast<std::size_t>(length);

        if (isControl(kind)) {
            // A control message is never split, and it can arrive in the middle of a fragmented message.
            if (!fin || length > 125) {
                error = "a control frame is malformed";
                return Parse::Invalid;
            }
            message = Message{kind, std::string(payload)};
            return Parse::Ready;
        }

        if ((first & 0x0F) == 0x0) {
            if (!inFragment_) {
                error = "a continuation has nothing to continue";
                return Parse::Invalid;
            }
        } else {
            if (inFragment_) {
                error = "a new message started before the last one ended";
                return Parse::Invalid;
            }
            inFragment_ = !fin;
            fragmentKind_ = kind;
            fragments_.clear();
            if (fin) {
                message = Message{kind, std::string(payload)};
                return Parse::Ready;
            }
        }

        fragments_.append(payload);
        if (fragments_.size() > discord::gateway::kMaxFrameBytes) {
            error = "a message is too large";
            return Parse::Invalid;
        }
        if (fin) {
            inFragment_ = false;
            message = Message{fragmentKind_, std::move(fragments_)};
            fragments_.clear();
            return Parse::Ready;
        }
    }
}

}  // namespace websocket
