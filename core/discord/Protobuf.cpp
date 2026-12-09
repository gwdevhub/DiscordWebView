#include "Protobuf.h"

#include <array>

namespace discord::proto {

namespace {

// Reads a base-128 varint. Returns false when it runs off the end or is longer than 64 bits.
bool readVarint(std::string_view data, std::size_t& at, std::uint64_t& value) {
    value = 0;
    for (int shift = 0; shift < 64; shift += 7) {
        if (at >= data.size()) return false;
        const auto byte = static_cast<std::uint8_t>(data[at++]);
        value |= static_cast<std::uint64_t>(byte & 0x7F) << shift;
        if ((byte & 0x80) == 0) return true;
    }
    return false;
}

int base64Value(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

}  // namespace

bool parseMessage(std::string_view data, std::vector<Field>& fields) {
    fields.clear();
    std::size_t at = 0;
    while (at < data.size()) {
        std::uint64_t key = 0;
        if (!readVarint(data, at, key)) return false;
        Field field;
        field.number = static_cast<std::uint32_t>(key >> 3);
        field.wire = static_cast<std::uint8_t>(key & 0x7);
        if (field.number == 0) return false;

        switch (field.wire) {
            case 0:
                if (!readVarint(data, at, field.value)) return false;
                break;
            case 1:
                if (at + 8 > data.size()) return false;
                for (int i = 7; i >= 0; --i) field.value = (field.value << 8) | static_cast<std::uint8_t>(data[at + i]);
                at += 8;
                break;
            case 2: {
                std::uint64_t length = 0;
                if (!readVarint(data, at, length) || length > data.size() - at) return false;
                field.bytes.assign(data.substr(at, static_cast<std::size_t>(length)));
                at += static_cast<std::size_t>(length);
                break;
            }
            case 5:
                if (at + 4 > data.size()) return false;
                for (int i = 3; i >= 0; --i) field.value = (field.value << 8) | static_cast<std::uint8_t>(data[at + i]);
                at += 4;
                break;
            default:
                return false;
        }
        fields.push_back(std::move(field));
    }
    return true;
}

std::optional<std::string> base64Decode(std::string_view text) {
    std::string out;
    std::uint32_t buffer = 0;
    int bits = 0;
    int used = 0;
    for (const char c : text) {
        if (c == '=') break;
        if (c == '\n' || c == '\r' || c == ' ') continue;
        const int value = base64Value(c);
        if (value < 0) return std::nullopt;
        buffer = (buffer << 6) | static_cast<std::uint32_t>(value);
        bits += 6;
        ++used;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<char>((buffer >> bits) & 0xFF));
        }
    }
    // A single leftover character can't make a byte.
    if (used % 4 == 1) return std::nullopt;
    return out;
}

}  // namespace discord::proto
