# Writes OUTPUT: a C++ source with a function FUNCTION that returns the bytes of INPUT as a string. Run by CMake at build time, so the
# program carries its page and needs no files beside it.
file(READ "${INPUT}" hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
file(WRITE "${OUTPUT}"
"// Generated from ${INPUT} by cmake/EmbedFile.cmake. Do not edit.
#include <string>

#include \"UiPage.h\"

std::string ${FUNCTION}() {
    static const unsigned char bytes[] = {${bytes}};
    return std::string(reinterpret_cast<const char*>(bytes), sizeof(bytes));
}
")
