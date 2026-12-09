// A reader for the protobuf wire format, enough to walk a message without its schema. Discord's user settings come as a protobuf
// blob in the gateway's READY. Each field is returned as it is on the wire; what a field number means is up to the caller.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace discord::proto {

struct Field {
    std::uint32_t number = 0;
    // 0 = varint, 1 = 64-bit, 2 = length-delimited, 5 = 32-bit.
    std::uint8_t wire = 0;
    // The value of a varint, or the raw value of a 32- or 64-bit field.
    std::uint64_t value = 0;
    // The bytes of a length-delimited field.
    std::string bytes;
};

// Splits one message into its fields, in order. Returns false when the bytes aren't a well-formed message.
bool parseMessage(std::string_view data, std::vector<Field>& fields);

// The bytes of a base64 string, or nothing when it isn't valid base64.
std::optional<std::string> base64Decode(std::string_view text);

}  // namespace discord::proto
