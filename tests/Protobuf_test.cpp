// Checks for the protobuf reader and base64 decoding. Exits with 1 when a check fails.
#include <cstdio>
#include <string>
#include <vector>

#include "Protobuf.h"

namespace {

int failures = 0;

void expect(bool ok, const char* label) {
    if (!ok) {
        std::printf("FAIL: %s\n", label);
        ++failures;
    }
}

}  // namespace

int main() {
    using namespace discord::proto;

    // Field 1 as a varint of 150, then field 2 as the string "hi".
    const std::string message("\x08\x96\x01\x12\x02hi", 7);
    std::vector<Field> fields;
    expect(parseMessage(message, fields), "a well-formed message parses");
    expect(fields.size() == 2, "both fields are read");
    expect(fields.size() == 2 && fields[0].number == 1 && fields[0].wire == 0 && fields[0].value == 150, "a varint field keeps its value");
    expect(fields.size() == 2 && fields[1].number == 2 && fields[1].wire == 2 && fields[1].bytes == "hi", "a length-delimited field keeps its bytes");

    // A length that runs past the end is refused, and so is a truncated varint.
    expect(!parseMessage(std::string("\x12\x05hi", 4), fields), "a length past the end is refused");
    expect(!parseMessage(std::string("\x08\x96", 2), fields), "a truncated varint is refused");

    // A fixed 64-bit field keeps its eight bytes, least significant first.
    expect(parseMessage(std::string("\x09\x01\x00\x00\x00\x00\x00\x00\x00", 9), fields) && fields.size() == 1 && fields[0].value == 1,
           "a 64-bit field reads little-endian");

    // Base64: standard text decodes, and anything else is refused.
    expect(base64Decode("Zm9v") == std::optional<std::string>("foo"), "base64 decodes");
    expect(base64Decode("Zm8=") == std::optional<std::string>("fo"), "base64 padding is accepted");
    expect(!base64Decode("Zm9v!").has_value(), "a character outside base64 is refused");

    if (failures == 0) {
        std::printf("protobuf tests: all checks passed\n");
        return 0;
    }
    std::printf("protobuf tests: %d failed\n", failures);
    return 1;
}
