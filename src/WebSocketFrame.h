// The RFC 6455 frame format: how the client builds its frames, and how it reads the server's, including messages split into pieces.
// It only moves bytes; the connection itself is in the platform's WebSocket file.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace websocket {

enum class Kind { Text, Binary, Ping, Pong, Close };

struct Message {
    Kind kind = Kind::Text;
    // The whole payload. For a close, the first two bytes are the close code, when there are any.
    std::string payload;
};

// A frame the client sends. Client frames are always masked, so the mask is passed in (random in use, fixed in tests).
std::string encodeClientFrame(Kind kind, std::string_view payload, const std::array<std::uint8_t, 4>& mask);

// The close code in a close message, or 1005 (no status) when it has none.
std::uint16_t closeCode(const Message& message);

enum class Parse { NeedMore, Ready, Invalid };

// Reads server frames from the bytes the socket delivers, in any split. Server frames are not masked. A frame bigger than the gateway
// limit, a masked frame, or a reserved bit set makes the stream invalid, and the connection should be closed.
class FrameReader {
public:
    void feed(std::string_view bytes);

    // The next whole message, when there is one. Control messages can arrive between the pieces of a fragmented message.
    Parse next(Message& message, std::string& error);

private:
    std::string buffer_;
    std::size_t offset_ = 0;
    std::string fragments_;
    Kind fragmentKind_ = Kind::Text;
    bool inFragment_ = false;
};

}  // namespace websocket
