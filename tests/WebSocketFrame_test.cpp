// Frame checks: how client frames are built, and how server frames are read in any split, fragmented or not. Exits with 1 on failure.
#include <cstdio>
#include <string>

#include "WebSocketFrame.h"

namespace {

int failures = 0;

void expect(bool ok, const char* label) {
    if (!ok) {
        std::printf("FAIL: %s\n", label);
        ++failures;
    }
}

// A server frame: unmasked, with the length written the way the protocol asks for it.
std::string serverFrame(std::uint8_t first, const std::string& payload) {
    std::string out(1, static_cast<char>(first));
    const std::size_t size = payload.size();
    if (size < 126) {
        out.push_back(static_cast<char>(size));
    } else if (size <= 0xFFFF) {
        out.push_back(126);
        out.push_back(static_cast<char>(size >> 8));
        out.push_back(static_cast<char>(size & 0xFF));
    } else {
        out.push_back(127);
        for (int shift = 56; shift >= 0; shift -= 8) out.push_back(static_cast<char>((size >> shift) & 0xFF));
    }
    return out + payload;
}

void clientFrameIsMasked() {
    const std::string frame = websocket::encodeClientFrame(websocket::Kind::Text, "hi", {1, 2, 3, 4});
    expect(static_cast<std::uint8_t>(frame[0]) == 0x81, "a text frame has FIN and opcode 1");
    expect(static_cast<std::uint8_t>(frame[1]) == 0x82, "a client frame is masked, with length 2");
    expect(frame.substr(2, 4) == std::string("\x01\x02\x03\x04", 4), "the mask key follows the length");
    expect(static_cast<std::uint8_t>(frame[6]) == ('h' ^ 1) && static_cast<std::uint8_t>(frame[7]) == ('i' ^ 2),
           "the payload bytes are XORed with the mask");
}

void mediumAndLargeClientFramesUseLongerLengths() {
    const std::string medium = websocket::encodeClientFrame(websocket::Kind::Text, std::string(300, 'a'), {0, 0, 0, 0});
    expect(static_cast<std::uint8_t>(medium[1]) == (0x80 | 126), "a 300-byte payload uses the 16-bit length");
    const std::string large = websocket::encodeClientFrame(websocket::Kind::Text, std::string(70000, 'a'), {0, 0, 0, 0});
    expect(static_cast<std::uint8_t>(large[1]) == (0x80 | 127), "a 70000-byte payload uses the 64-bit length");
}

void readsSmallAndMediumServerFrames() {
    websocket::FrameReader reader;
    reader.feed(serverFrame(0x81, "hello"));
    websocket::Message message;
    std::string error;
    expect(reader.next(message, error) == websocket::Parse::Ready, "a small text frame is read");
    expect(message.kind == websocket::Kind::Text && message.payload == "hello", "the small text frame has its payload");

    const std::string big(200, 'x');
    reader.feed(serverFrame(0x81, big));
    expect(reader.next(message, error) == websocket::Parse::Ready && message.payload == big, "a 200-byte text frame is read");
}

void readsAFrameSplitAcrossReads() {
    const std::string frame = serverFrame(0x81, "split message");
    websocket::FrameReader reader;
    websocket::Message message;
    std::string error;
    for (std::size_t i = 0; i < frame.size(); ++i) {
        reader.feed(frame.substr(i, 1));
        if (i + 1 < frame.size()) {
            expect(reader.next(message, error) == websocket::Parse::NeedMore, "a partial frame needs more bytes");
        }
    }
    expect(reader.next(message, error) == websocket::Parse::Ready && message.payload == "split message",
           "a frame fed one byte at a time is read once it is whole");
}

void reassemblesFragmentsWithControlInBetween() {
    websocket::FrameReader reader;
    reader.feed(serverFrame(0x01, "one "));        // text, not final
    reader.feed(serverFrame(0x89, "ping"));        // a ping in the middle
    reader.feed(serverFrame(0x00, "two "));        // continuation, not final
    reader.feed(serverFrame(0x80, "three"));       // continuation, final
    websocket::Message message;
    std::string error;
    expect(reader.next(message, error) == websocket::Parse::Ready && message.kind == websocket::Kind::Ping && message.payload == "ping",
           "a ping between fragments is delivered first");
    expect(reader.next(message, error) == websocket::Parse::Ready && message.payload == "one two three",
           "the fragments join into one message");
}

void closeCarriesItsCode() {
    websocket::FrameReader reader;
    reader.feed(serverFrame(0x88, std::string("\x0f\xa0", 2) + "bye"));
    websocket::Message message;
    std::string error;
    expect(reader.next(message, error) == websocket::Parse::Ready, "a close is read");
    expect(websocket::closeCode(message) == 4000, "the close code is read from its first two bytes");
    websocket::Message none{websocket::Kind::Close, ""};
    expect(websocket::closeCode(none) == 1005, "a close with no code reads as 1005");
}

void invalidStreamsAreRefused() {
    websocket::Message message;
    std::string error;

    websocket::FrameReader masked;
    masked.feed(std::string("\x81\x85\x00\x00\x00\x00hello", 11));
    expect(masked.next(message, error) == websocket::Parse::Invalid, "a masked server frame is refused");

    websocket::FrameReader reserved;
    reserved.feed(std::string("\xc1\x00", 2));
    expect(reserved.next(message, error) == websocket::Parse::Invalid, "a reserved bit is refused");

    websocket::FrameReader orphan;
    orphan.feed(serverFrame(0x80, "x"));
    expect(orphan.next(message, error) == websocket::Parse::Invalid, "a continuation with nothing before it is refused");

    websocket::FrameReader huge;
    huge.feed(std::string("\x81\x7f\xff\xff\xff\xff\xff\xff\xff\xff", 10));
    expect(huge.next(message, error) == websocket::Parse::Invalid, "a frame longer than the limit is refused");
}

}  // namespace

int main() {
    clientFrameIsMasked();
    mediumAndLargeClientFramesUseLongerLengths();
    readsSmallAndMediumServerFrames();
    readsAFrameSplitAcrossReads();
    reassemblesFragmentsWithControlInBetween();
    closeCarriesItsCode();
    invalidStreamsAreRefused();
    if (failures == 0) {
        std::printf("websocket frame tests: all checks passed\n");
        return 0;
    }
    std::printf("websocket frame tests: %d failed\n", failures);
    return 1;
}
