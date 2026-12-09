#include "Account.h"

#include <cstdio>
#include <fstream>
#include <system_error>

#include <nlohmann/json.hpp>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace account {

namespace {

// Writes the text to a new file that only the user can read, then moves it over the old one, so a failed write never loses the token.
bool writeOwnerOnly(const std::filesystem::path& file, const std::string& text) {
    std::filesystem::path temp = file;
    temp += ".tmp";
#ifndef _WIN32
    const int fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        return false;
    }
    const bool written = ::write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size());
    ::close(fd);
    if (!written) {
        std::filesystem::remove(temp);
        return false;
    }
#else
    {
        std::ofstream out(temp, std::ios::trunc | std::ios::binary);
        out << text;
        if (!out) {
            std::filesystem::remove(temp);
            return false;
        }
    }
#endif
    std::error_code error;
    std::filesystem::rename(temp, file, error);
    if (error) {
        std::filesystem::remove(temp);
        return false;
    }
    return true;
}

}  // namespace

bool validToken(const std::string& token) {
    if (token.empty() || token.size() > kMaxTokenBytes) {
        return false;
    }
    for (const unsigned char c : token) {
        if (c <= 0x20 || c == 0x7f) {
            return false;
        }
    }
    return true;
}

std::string tokenHint(const std::string& token) {
    constexpr std::size_t kShown = 4;
    return token.size() <= kShown ? std::string(token.size(), '*') : token.substr(token.size() - kShown);
}

std::optional<std::string> loadToken(const std::filesystem::path& file) {
    try {
        std::ifstream in(file);
        if (!in) {
            return std::nullopt;
        }
        const auto saved = nlohmann::json::parse(in);
        const std::string token = saved.at("token").get<std::string>();
        if (!validToken(token)) {
            return std::nullopt;
        }
        return token;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

bool saveToken(const std::filesystem::path& file, const std::string& token) {
    if (!validToken(token)) {
        return false;
    }
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    if (error) {
        return false;
    }
    return writeOwnerOnly(file, nlohmann::json{{"token", token}}.dump() + "\n");
}

void removeToken(const std::filesystem::path& file) {
    std::error_code error;
    std::filesystem::remove(file, error);
}

}  // namespace account
