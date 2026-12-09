// Unit tests for the stored token. Exits with 1 when a check fails, and prints each failure.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "Account.h"

namespace fs = std::filesystem;

namespace {

int failures = 0;

void expect(bool ok, const std::string& label) {
    if (!ok) {
        std::printf("FAIL: %s\n", label.c_str());
        ++failures;
    }
}

}  // namespace

int main() {
    // What counts as a token: non-empty, short enough, and no spaces or control characters.
    expect(!account::validToken(""), "an empty token is refused");
    expect(!account::validToken("has space"), "a token with a space is refused");
    expect(!account::validToken("has\nnewline"), "a token with a newline is refused");
    expect(!account::validToken(std::string(account::kMaxTokenBytes + 1, 'a')), "an over-long token is refused");
    expect(account::validToken("abc.def.ghi-jkl_123"), "a token of letters, digits, dots and dashes is accepted");

    // The hint is the last four characters, and a short token shows nothing of itself.
    expect(account::tokenHint("abcdefwxyz") == "wxyz", "the hint is the last four characters");
    expect(account::tokenHint("abc") == "***", "a short token is hidden");

    const fs::path folder = fs::temp_directory_path() / "discordwebview-account-test";
    fs::remove_all(folder);
    const fs::path file = folder / "account.json";

    // Nothing stored yet.
    expect(!account::loadToken(file).has_value(), "no token before one is saved");

    // A saved token comes back, and no temporary file is left behind.
    expect(account::saveToken(file, "tok.en-value_1234"), "a valid token is saved");
    expect(account::loadToken(file) == "tok.en-value_1234", "the saved token is read back");
    expect(!fs::exists(folder / "account.json.tmp"), "no temporary file is left after saving");

#ifndef _WIN32
    // Only the user can read it.
    expect((fs::status(file).permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none,
           "the token file is not readable by the group or others");
#endif

    // A file with an invalid token is not used.
    { std::ofstream(file) << R"({"token": "has space"})"; }
    expect(!account::loadToken(file).has_value(), "a stored token with a space is not used");

    // An invalid token is never saved.
    expect(!account::saveToken(file, "bad token"), "an invalid token is not saved");

    account::removeToken(file);
    expect(!fs::exists(file), "removing the token deletes the file");
    expect(!account::loadToken(file).has_value(), "no token after removing it");

    fs::remove_all(folder);
    if (failures == 0) {
        std::printf("account tests: all checks passed\n");
        return 0;
    }
    std::printf("account tests: %d failed\n", failures);
    return 1;
}
