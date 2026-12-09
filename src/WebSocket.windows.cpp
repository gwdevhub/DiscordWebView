// The gateway's websocket on Windows is not written yet, so the live connection says so, rather than failing silently.
#include "WebSocket.h"

namespace websocket {

std::unique_ptr<Connection> Connection::open(const std::string& /*url*/, std::string& error) {
    error = "Live updates aren't available on Windows yet.";
    return nullptr;
}

}  // namespace websocket
