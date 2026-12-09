// A secure websocket to Discord's gateway. The socket and TLS are per platform (WebSocket.linux.cpp, WebSocket.windows.cpp); the frames
// are in WebSocketFrame.h. A connection is used from one thread at a time.
#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "WebSocketFrame.h"

namespace websocket {

class Connection {
public:
    // Opens a wss:// address and completes the handshake. Returns null and says why in error when that fails.
    static std::unique_ptr<Connection> open(const std::string& url, std::string& error);

    virtual ~Connection() = default;

    // Sends one message. Returns false when the connection is no longer usable.
    virtual bool send(Kind kind, std::string_view payload) = 0;

    // Waits up to timeoutMs for a message. Returns NeedMore when the time passes with nothing whole, Ready with a message, or Invalid when
    // the connection has closed or the server broke the protocol, with the reason in error.
    virtual Parse receive(Message& message, int timeoutMs, std::string& error) = 0;

    // Asks the server to close, politely. The socket itself is released when the connection is destroyed.
    virtual void close() = 0;
};

}  // namespace websocket
