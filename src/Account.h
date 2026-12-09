// The Discord token the user pasted in, kept in the settings folder. The file holds only the token. On Linux only the user can read it;
// on Windows it sits in the user's own settings folder. The page never gets the token back, only a short hint.
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>

namespace account {

// A token is long and has no spaces or control characters. Anything longer than this is not one.
constexpr std::size_t kMaxTokenBytes = 256;

bool validToken(const std::string& token);

// The last four characters, which is enough for the user to tell which account is connected.
std::string tokenHint(const std::string& token);

// The token in the file, or nothing when there is no valid one.
std::optional<std::string> loadToken(const std::filesystem::path& file);

// Writes the token so only this user can read it. Returns false when it can't be written.
bool saveToken(const std::filesystem::path& file, const std::string& token);

void removeToken(const std::filesystem::path& file);

}  // namespace account
