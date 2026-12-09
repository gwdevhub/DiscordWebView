#include "LinkPreview.h"

#include <cctype>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace {

std::string lowered(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

void appendUtf8(std::string& out, unsigned long code) {
    if (code < 0x80) {
        out += static_cast<char>(code);
    } else if (code < 0x800) {
        out += static_cast<char>(0xC0 | (code >> 6));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        out += static_cast<char>(0xE0 | (code >> 12));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (code >> 18));
        out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    }
}

// The code point a numeric character reference names ("#39" or "#x27"), or nothing when it isn't one.
std::optional<unsigned long> codePointOf(const std::string& name) {
    if (name.size() < 2 || name[0] != '#') return std::nullopt;
    const bool hex = name[1] == 'x' || name[1] == 'X';
    const std::string digits = name.substr(hex ? 2 : 1);
    if (digits.empty() || digits.size() > 8) return std::nullopt;
    unsigned long value = 0;
    for (const char c : digits) {
        int digit = 0;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (hex && c >= 'a' && c <= 'f') {
            digit = c - 'a' + 10;
        } else if (hex && c >= 'A' && c <= 'F') {
            digit = c - 'A' + 10;
        } else {
            return std::nullopt;
        }
        value = value * (hex ? 16 : 10) + static_cast<unsigned long>(digit);
    }
    if (value == 0 || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) return std::nullopt;
    return value;
}

// Character references in a tag's text: the common named ones, and numeric ones. Anything else is kept as it was written.
std::string decodeEntities(const std::string& text) {
    std::string out;
    std::size_t i = 0;
    while (i < text.size()) {
        if (text[i] == '&') {
            const std::size_t semi = text.find(';', i);
            if (semi != std::string::npos && semi - i <= 10) {
                const std::string name = text.substr(i + 1, semi - i - 1);
                if (name == "amp") {
                    out += '&';
                } else if (name == "lt") {
                    out += '<';
                } else if (name == "gt") {
                    out += '>';
                } else if (name == "quot") {
                    out += '"';
                } else if (name == "apos") {
                    out += '\'';
                } else if (name == "nbsp") {
                    out += ' ';
                } else if (const auto code = codePointOf(name)) {
                    appendUtf8(out, *code);
                } else {
                    out += text.substr(i, semi - i + 1);
                }
                i = semi + 1;
                continue;
            }
        }
        out += text[i++];
    }
    return out;
}

// Runs of white space become one space, and the ends are trimmed.
std::string tidy(const std::string& text) {
    std::string out;
    bool space = false;
    for (const char c : text) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            space = true;
            continue;
        }
        if (space && !out.empty()) out += ' ';
        space = false;
        out += c;
    }
    return out;
}

// At most `limit` bytes, cut back to a whole character.
std::string capped(const std::string& text, std::size_t limit) {
    if (text.size() <= limit) return text;
    std::size_t cut = limit;
    while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;
    return text.substr(0, cut);
}

// The attributes of a tag's text, by lower-case name. The first of a repeated name is kept.
std::map<std::string, std::string> attributesOf(const std::string& tag) {
    std::map<std::string, std::string> out;
    std::size_t i = 0;
    while (i < tag.size()) {
        while (i < tag.size() && !(std::isalnum(static_cast<unsigned char>(tag[i])) || tag[i] == ':' || tag[i] == '-' || tag[i] == '_')) ++i;
        const std::size_t start = i;
        while (i < tag.size() && (std::isalnum(static_cast<unsigned char>(tag[i])) || tag[i] == ':' || tag[i] == '-' || tag[i] == '_')) ++i;
        if (i == start) break;
        const std::string name = lowered(tag.substr(start, i - start));
        while (i < tag.size() && std::isspace(static_cast<unsigned char>(tag[i]))) ++i;
        if (i >= tag.size() || tag[i] != '=') continue;
        ++i;
        while (i < tag.size() && std::isspace(static_cast<unsigned char>(tag[i]))) ++i;
        std::string value;
        if (i < tag.size() && (tag[i] == '"' || tag[i] == '\'')) {
            const char quote = tag[i];
            const std::size_t end = tag.find(quote, i + 1);
            value = tag.substr(i + 1, end == std::string::npos ? std::string::npos : end - i - 1);
            i = end == std::string::npos ? tag.size() : end + 1;
        } else {
            const std::size_t start2 = i;
            while (i < tag.size() && !std::isspace(static_cast<unsigned char>(tag[i]))) ++i;
            value = tag.substr(start2, i - start2);
        }
        out.emplace(name, decodeEntities(value));
    }
    return out;
}

// The number at the start of a dotted address part, or nothing when it isn't one.
std::optional<int> octet(const std::string& part) {
    if (part.empty() || part.size() > 3) return std::nullopt;
    int value = 0;
    for (const char c : part) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return std::nullopt;
        value = value * 10 + (c - '0');
    }
    return value <= 255 ? std::optional<int>(value) : std::nullopt;
}

// The four numbers of a dotted IPv4 address, or nothing when the host isn't one.
std::optional<std::vector<int>> ipv4Parts(const std::string& host) {
    std::vector<int> parts;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= host.size(); ++i) {
        if (i == host.size() || host[i] == '.') {
            const auto value = octet(host.substr(start, i - start));
            if (!value) return std::nullopt;
            parts.push_back(*value);
            start = i + 1;
        }
    }
    if (parts.size() != 4) return std::nullopt;
    return parts;
}

bool privateIpv4(const std::vector<int>& parts) {
    const int a = parts[0];
    const int b = parts[1];
    return a == 0 || a == 10 || a == 127 || (a == 169 && b == 254) || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168) ||
           (a == 100 && b >= 64 && b <= 127);
}

}  // namespace

LinkCard parseLinkCard(const std::string& html) {
    const std::string lower = lowered(html);
    std::map<std::string, std::string> tags;
    std::size_t at = 0;
    while ((at = lower.find("<meta", at)) != std::string::npos) {
        const std::size_t end = lower.find('>', at);
        if (end == std::string::npos) break;
        const auto attributes = attributesOf(html.substr(at + 5, end - at - 5));
        const auto key = attributes.count("property") ? attributes.at("property") : attributes.count("name") ? attributes.at("name") : std::string();
        const auto content = attributes.count("content") ? attributes.at("content") : std::string();
        if (!key.empty()) tags.emplace(lowered(key), content);
        at = end;
    }

    std::string pageTitle;
    const std::size_t titleAt = lower.find("<title");
    if (titleAt != std::string::npos) {
        const std::size_t open = lower.find('>', titleAt);
        const std::size_t close = open == std::string::npos ? std::string::npos : lower.find("</title", open);
        if (close != std::string::npos) pageTitle = decodeEntities(html.substr(open + 1, close - open - 1));
    }

    const auto first = [&tags](std::initializer_list<const char*> keys) {
        for (const char* key : keys) {
            const auto found = tags.find(key);
            if (found != tags.end() && !tidy(found->second).empty()) return tidy(found->second);
        }
        return std::string();
    };

    LinkCard card;
    card.title = capped(first({"og:title", "twitter:title"}), 300);
    if (card.title.empty()) card.title = capped(tidy(pageTitle), 300);
    card.description = capped(first({"og:description", "twitter:description", "description"}), 600);
    card.site = capped(first({"og:site_name"}), 100);
    const std::string image = first({"og:image", "og:image:url", "twitter:image"});
    if (isPublicHttpUrl(image)) card.image = image;
    return card;
}

bool isPublicHttpUrl(const std::string& url) {
    const std::string lower = lowered(url);
    std::size_t rest;
    if (lower.rfind("https://", 0) == 0) {
        rest = 8;
    } else if (lower.rfind("http://", 0) == 0) {
        rest = 7;
    } else {
        return false;
    }
    std::size_t end = lower.find_first_of("/?#", rest);
    std::string authority = lower.substr(rest, end == std::string::npos ? std::string::npos : end - rest);
    if (const std::size_t at = authority.rfind('@'); at != std::string::npos) authority = authority.substr(at + 1);
    if (authority.empty()) return false;

    if (authority.front() == '[') {
        // An IPv6 address: loopback, unspecified, mapped IPv4, link-local and unique-local addresses are refused.
        const std::size_t close = authority.find(']');
        if (close == std::string::npos) return false;
        const std::string address = authority.substr(1, close - 1);
        return !(address.rfind("::", 0) == 0 || address.rfind("fe80", 0) == 0 || address.rfind("fc", 0) == 0 || address.rfind("fd", 0) == 0);
    }

    std::string host = authority;
    if (const std::size_t colon = host.rfind(':'); colon != std::string::npos) host = host.substr(0, colon);
    if (host.empty()) return false;
    if (host == "localhost" || (host.size() >= 10 && host.compare(host.size() - 10, 10, ".localhost") == 0)) return false;
    // A dotted address is checked by its range.
    if (const auto parts = ipv4Parts(host)) return !privateIpv4(*parts);
    const std::size_t dot = host.rfind('.');
    const std::string last = dot == std::string::npos ? host : host.substr(dot + 1);
    // A local or internal name is refused. So is a name of digits only: a number written as an address, such as 2130706433.
    if (last == "local" || last == "internal" || last == "lan" || last == "home" || last.empty()) return false;
    bool digits = true;
    for (const char c : last) digits = digits && std::isdigit(static_cast<unsigned char>(c));
    return !digits;
}
