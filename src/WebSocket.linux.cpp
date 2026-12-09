// The gateway's secure websocket on Linux: a TCP connection wrapped in TLS with OpenSSL, certificates checked against the system's
// trusted roots and the host name.
#include "WebSocket.h"

#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <random>
#include <string>

#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>

namespace websocket {

namespace {

constexpr const char* kGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
constexpr std::size_t kMaxHandshakeBytes = 16 * 1024;
constexpr int kTimeoutSeconds = 10;

bool parseUrl(const std::string& url, std::string& host, std::string& port, std::string& path, std::string& error) {
    const std::string prefix = "wss://";
    if (url.rfind(prefix, 0) != 0) {
        error = "Only secure addresses are used for Discord's gateway.";
        return false;
    }
    const std::string rest = url.substr(prefix.size());
    const auto slash = rest.find('/');
    const std::string authority = slash == std::string::npos ? rest : rest.substr(0, slash);
    path = slash == std::string::npos ? "/" : rest.substr(slash);
    host = authority;
    port = "443";
    const auto colon = authority.rfind(':');
    if (colon != std::string::npos) {
        host = authority.substr(0, colon);
        port = authority.substr(colon + 1);
    }
    if (host.empty() || port.empty() || port.size() > 5 || port.find_first_not_of("0123456789") != std::string::npos) {
        error = "The gateway address isn't valid.";
        return false;
    }
    return true;
}

std::string base64(const unsigned char* data, std::size_t size) {
    std::string out(4 * ((size + 2) / 3) + 1, '\0');
    const int written = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()), data, static_cast<int>(size));
    out.resize(written > 0 ? static_cast<std::size_t>(written) : 0);
    return out;
}

// The value the server must answer with: the key joined to the protocol's fixed id, hashed with SHA-1.
std::string acceptFor(const std::string& key) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int length = 0;
    const std::string joined = key + kGuid;
    EVP_Digest(joined.data(), joined.size(), digest, &length, EVP_sha1(), nullptr);
    return base64(digest, length);
}

std::string randomKey() {
    unsigned char bytes[16];
    RAND_bytes(bytes, sizeof bytes);
    return base64(bytes, sizeof bytes);
}

std::array<std::uint8_t, 4> randomMask() {
    std::array<std::uint8_t, 4> mask{};
    RAND_bytes(mask.data(), static_cast<int>(mask.size()));
    return mask;
}

// Lower-cases ASCII, so header names can be matched without regard to case.
std::string lower(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

class TlsConnection : public Connection {
public:
    TlsConnection(int fd, SSL_CTX* ctx, SSL* ssl) : fd_(fd), ctx_(ctx), ssl_(ssl) {}

    ~TlsConnection() override {
        if (ssl_) SSL_free(ssl_);
        if (ctx_) SSL_CTX_free(ctx_);
        if (fd_ >= 0) ::close(fd_);
    }

    // Completes the websocket handshake over the TLS connection. Returns false, with the reason, when the server doesn't agree.
    bool handshake(const std::string& host, const std::string& path, std::string& error) {
        const std::string key = randomKey();
        const std::string request = "GET " + path + " HTTP/1.1\r\nHost: " + host +
                                    "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + key +
                                    "\r\nSec-WebSocket-Version: 13\r\nUser-Agent: DiscordWebView\r\n\r\n";
        if (!writeAll(request)) {
            error = "The gateway handshake couldn't be sent.";
            return false;
        }

        std::string response;
        for (;;) {
            const auto end = response.find("\r\n\r\n");
            if (end != std::string::npos) {
                const std::string headers = lower(response.substr(0, end));
                if (headers.rfind("http/1.1 101", 0) != 0) {
                    error = "Discord's gateway didn't accept the connection.";
                    return false;
                }
                const std::string acceptLine = "sec-websocket-accept: ";
                const auto at = headers.find(acceptLine);
                const auto lineEnd = at == std::string::npos ? std::string::npos : headers.find("\r\n", at);
                if (at == std::string::npos || lineEnd == std::string::npos) {
                    error = "Discord's gateway didn't answer the handshake.";
                    return false;
                }
                // The accept value is case-sensitive base64, so it's read from the original headers.
                const std::string original = response.substr(at, lineEnd - at);
                const std::string accept = original.substr(acceptLine.size());
                if (accept != acceptFor(key)) {
                    error = "Discord's gateway answered the handshake incorrectly.";
                    return false;
                }
                reader_.feed(response.substr(end + 4));
                return true;
            }
            if (response.size() > kMaxHandshakeBytes) {
                error = "Discord's gateway sent too much during the handshake.";
                return false;
            }
            char buffer[2048];
            const int got = SSL_read(ssl_, buffer, sizeof buffer);
            if (got <= 0) {
                error = "Discord's gateway closed the connection during the handshake.";
                return false;
            }
            response.append(buffer, static_cast<std::size_t>(got));
        }
    }

    bool send(Kind kind, std::string_view payload) override {
        return writeAll(encodeClientFrame(kind, payload, randomMask()));
    }

    Parse receive(Message& message, int timeoutMs, std::string& error) override {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        for (;;) {
            const Parse parsed = reader_.next(message, error);
            if (parsed != Parse::NeedMore) return parsed;

            if (SSL_pending(ssl_) == 0) {
                const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
                pollfd waiting{fd_, POLLIN, 0};
                const int ready = ::poll(&waiting, 1, static_cast<int>(left > 0 ? left : 0));
                if (ready == 0) return Parse::NeedMore;
                if (ready < 0) {
                    if (errno == EINTR) continue;
                    error = "The gateway connection failed.";
                    return Parse::Invalid;
                }
            }

            char buffer[16384];
            const int got = SSL_read(ssl_, buffer, sizeof buffer);
            if (got <= 0) {
                error = "The gateway closed the connection.";
                return Parse::Invalid;
            }
            reader_.feed(std::string_view(buffer, static_cast<std::size_t>(got)));
        }
    }

    void close() override {
        // 1000 is a normal close. Nothing is read back, since the connection is being dropped either way.
        send(Kind::Close, std::string("\x03\xe8", 2));
    }

private:
    bool writeAll(const std::string& bytes) {
        std::size_t done = 0;
        while (done < bytes.size()) {
            const int wrote = SSL_write(ssl_, bytes.data() + done, static_cast<int>(bytes.size() - done));
            if (wrote <= 0) return false;
            done += static_cast<std::size_t>(wrote);
        }
        return true;
    }

    int fd_ = -1;
    SSL_CTX* ctx_ = nullptr;
    SSL* ssl_ = nullptr;
    FrameReader reader_;
};

}  // namespace

std::unique_ptr<Connection> Connection::open(const std::string& url, std::string& error) {
    std::string host;
    std::string port;
    std::string path;
    if (!parseUrl(url, host, port, path, error)) return nullptr;

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    if (getaddrinfo(host.c_str(), port.c_str(), &hints, &found) != 0) {
        error = "Discord's gateway couldn't be found. Check your internet connection.";
        return nullptr;
    }
    int fd = -1;
    for (addrinfo* address = found; address && fd < 0; address = address->ai_next) {
        const int candidate = ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (candidate < 0) continue;
        timeval timeout{kTimeoutSeconds, 0};
        ::setsockopt(candidate, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
        ::setsockopt(candidate, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
        if (::connect(candidate, address->ai_addr, address->ai_addrlen) == 0) {
            fd = candidate;
        } else {
            ::close(candidate);
        }
    }
    freeaddrinfo(found);
    if (fd < 0) {
        error = "Discord's gateway couldn't be reached.";
        return nullptr;
    }

    SSL_CTX* ctx = SSL_CTX_new(TLS_client_method());
    if (!ctx) {
        ::close(fd);
        error = "The secure connection couldn't be prepared.";
        return nullptr;
    }
    SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
    SSL_CTX_set_default_verify_paths(ctx);
    SSL* ssl = SSL_new(ctx);
    if (!ssl) {
        SSL_CTX_free(ctx);
        ::close(fd);
        error = "The secure connection couldn't be prepared.";
        return nullptr;
    }
    // From here the connection owns the socket, the context and the session, and frees them when it goes away.
    auto connection = std::make_unique<TlsConnection>(fd, ctx, ssl);
    SSL_set_fd(ssl, fd);
    SSL_set_tlsext_host_name(ssl, host.c_str());
    SSL_set1_host(ssl, host.c_str());
    if (SSL_connect(ssl) != 1) {
        error = "The secure connection to Discord's gateway couldn't be checked. Check the date and time on this computer.";
        return nullptr;
    }
    if (!connection->handshake(host, path, error)) return nullptr;
    return connection;
}

}  // namespace websocket
