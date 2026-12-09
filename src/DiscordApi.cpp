#include "DiscordApi.h"

#include <cctype>
#include <charconv>
#include <system_error>
#include <vector>

namespace discord {

namespace {

const char* const kBase = "https://discord.com/api/v9";
// Lists longer than this are cut short, so one huge response can't fill memory.
constexpr std::size_t kMaxItems = 200;

std::string text(const Json& object, const char* key) {
    if (!object.is_object()) return {};
    const auto found = object.find(key);
    return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

std::string textOrNull(const Json& object, const char* key) {
    return text(object, key);
}

int integer(const Json& object, const char* key, int fallback) {
    if (!object.is_object()) return fallback;
    const auto found = object.find(key);
    return found != object.end() && found->is_number_integer() ? found->get<int>() : fallback;
}

bool flag(const Json& object, const char* key) {
    if (!object.is_object()) return false;
    const auto found = object.find(key);
    return found != object.end() && found->is_boolean() && found->get<bool>();
}

// The items of a list response, up to kMaxItems. A non-list response has none.
std::vector<Json> items(const Json& response) {
    std::vector<Json> out;
    if (!response.is_array()) return out;
    for (const Json& item : response) {
        if (out.size() >= kMaxItems) break;
        if (item.is_object()) out.push_back(item);
    }
    return out;
}

// Custom emoji and sticker pictures are on Discord's image host, by ID. The ID must be digits, so it can't change the address.
bool isDigits(const std::string& value) {
    if (value.empty() || value.size() > 20) return false;
    for (const char c : value) {
        if (c < '0' || c > '9') return false;
    }
    return true;
}

// A display name for a user object: the global name, then the username.
std::string displayName(const Json& user) {
    std::string name = text(user, "global_name");
    return name.empty() ? text(user, "username") : name;
}

Json reactionEmoji(const Json& emoji) {
    const std::string id = text(emoji, "id");
    const std::string name = text(emoji, "name");
    if (isDigits(id)) {
        // A custom emoji: the picture comes from its ID, and the name is shown when a picture can't load.
        const bool animated = flag(emoji, "animated");
        const std::string url = std::string("https://cdn.discordapp.com/emojis/") + id + (animated ? ".gif" : ".webp") + "?size=48";
        return Json{{"emoji", name.empty() ? std::string("emoji") : name}, {"emojiUrl", url}};
    }
    return Json{{"emoji", name.empty() ? std::string("emoji") : name}, {"emojiUrl", std::string()}};
}

// An attachment's picture or file. Only Discord's attachment host is accepted, so the page is never pointed elsewhere.
Json attachment(const Json& raw) {
    const std::string url = text(raw, "url");
    if (!isAttachmentUrl(url)) return nullptr;
    return Json{
        {"filename", text(raw, "filename")},
        {"url", url},
        {"contentType", text(raw, "content_type")},
        {"size", integer(raw, "size", 0)},
        {"width", integer(raw, "width", 0)},
        {"height", integer(raw, "height", 0)},
    };
}

// A sticker's picture. Lottie stickers are vector animations the page doesn't draw, so they are left out.
Json sticker(const Json& raw) {
    const std::string id = text(raw, "id");
    const int format = integer(raw, "format_type", 0);
    if (!isDigits(id) || format == 3 || format == 0) return nullptr;
    const std::string extension = format == 4 ? ".gif" : ".png";
    return Json{{"name", text(raw, "name")}, {"url", std::string("https://cdn.discordapp.com/stickers/") + id + extension + "?size=160"}};
}

Json embed(const Json& raw) {
    const Json& image = raw.is_object() && raw.contains("image") ? raw["image"] : Json();
    const Json& footer = raw.is_object() && raw.contains("footer") ? raw["footer"] : Json();
    return Json{
        {"title", text(raw, "title")},
        {"description", text(raw, "description")},
        {"url", text(raw, "url")},
        {"color", raw.is_object() && raw.contains("color") && raw["color"].is_number_integer() ? Json(raw["color"].get<int>()) : Json(nullptr)},
        {"image", text(image, "url")},
        {"footer", text(footer, "text")},
    };
}

const char* const kCdn = "https://cdn.discordapp.com";
// Pictures are asked for at 64 pixels. The page draws them at 48 or less, which is enough on a 2x screen and keeps each download small.
const char* const kPictureSize = "?size=64";

// Picture hashes are letters, digits and underscores. Anything else is refused, so it can't change the address.
bool isHash(const std::string& value) {
    if (value.empty() || value.size() > 64) return false;
    for (const char c : value) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
        if (!ok) return false;
    }
    return true;
}

// Discord's picture for a user with none: one of six, chosen by the user's id.
std::string defaultAvatarUrl(const std::string& userId) {
    if (!isSnowflake(userId)) return {};
    unsigned long long id = 0;
    const char* end = userId.data() + userId.size();
    const auto parsed = std::from_chars(userId.data(), end, id);
    if (parsed.ec != std::errc() || parsed.ptr != end) return {};
    return std::string(kCdn) + "/embed/avatars/" + std::to_string((id >> 22) % 6) + ".png";
}

std::string userAvatarUrl(const std::string& userId, const std::string& hash) {
    if (!isSnowflake(userId)) return {};
    if (!isHash(hash)) return defaultAvatarUrl(userId);
    return std::string(kCdn) + "/avatars/" + userId + "/" + hash + ".webp" + kPictureSize;
}

std::string guildIconUrl(const std::string& guildId, const std::string& hash) {
    if (!isSnowflake(guildId) || !isHash(hash)) return {};
    return std::string(kCdn) + "/icons/" + guildId + "/" + hash + ".webp" + kPictureSize;
}

std::string channelIconUrl(const std::string& channelId, const std::string& hash) {
    if (!isSnowflake(channelId) || !isHash(hash)) return {};
    return std::string(kCdn) + "/channel-icons/" + channelId + "/" + hash + ".webp" + kPictureSize;
}

}  // namespace

bool isSnowflake(const std::string& value) {
    // Discord's ids are at most 20 digits, which is also the most a 64-bit number holds.
    if (value.empty() || value.size() > 20) return false;
    for (const char c : value) {
        if (c < '0' || c > '9') return false;
    }
    return true;
}

std::string apiUrl(const std::string& path) {
    return kBase + path;
}

std::string errorForStatus(int status) {
    switch (status) {
        case 401:
        case 403:
            return "Discord didn't accept the code. Sign out, then connect again with a new code.";
        case 429:
            return "Discord asked the program to slow down. Wait a minute, then try again.";
        default:
            return "Discord couldn't be reached right now (status " + std::to_string(status) + ").";
    }
}

Json guilds(const Json& response) {
    Json out = Json::array();
    for (const Json& guild : items(response)) {
        out.push_back(Json{
            {"id", text(guild, "id")},
            {"name", text(guild, "name")},
            {"iconUrl", guildIconUrl(text(guild, "id"), text(guild, "icon"))},
        });
    }
    return out;
}

Json channels(const Json& response) {
    Json out = Json::array();
    for (const Json& channel : items(response)) {
        const std::string parent = textOrNull(channel, "parent_id");
        out.push_back(Json{
            {"id", text(channel, "id")},
            {"name", text(channel, "name")},
            {"kind", integer(channel, "type", -1)},
            {"position", integer(channel, "position", 0)},
            {"parentId", parent.empty() ? Json(nullptr) : Json(parent)},
        });
    }
    return out;
}

Json threads(const Json& response) {
    const Json list = response.is_object() && response.contains("threads") ? response["threads"] : response;
    return channels(list);
}

Json upsertThread(const Json& list, const Json& thread) {
    Json out = Json::array();
    bool replaced = false;
    for (const Json& item : list) {
        if (item["id"] == thread["id"]) {
            out.push_back(thread);
            replaced = true;
        } else {
            out.push_back(item);
        }
    }
    if (!replaced) out.push_back(thread);
    return out;
}

Json removeThread(const Json& list, const std::string& id) {
    Json out = Json::array();
    for (const Json& item : list) {
        if (item["id"] != id) out.push_back(item);
    }
    return out;
}

bool threadArchived(const Json& thread) {
    return thread.contains("thread_metadata") && thread["thread_metadata"].is_object() &&
           thread["thread_metadata"].value("archived", false);
}

Json guildLayout(const Json& ready) {
    Json folders = Json::array();
    if (!ready.is_object() || !ready.contains("user_settings") || !ready["user_settings"].is_object()) return folders;
    const Json& settings = ready["user_settings"];
    if (!settings.contains("guild_folders") || !settings["guild_folders"].is_array()) return folders;
    for (const Json& folder : settings["guild_folders"]) {
        if (!folder.is_object() || !folder.contains("guild_ids") || !folder["guild_ids"].is_array()) continue;
        Json ids = Json::array();
        for (const Json& id : folder["guild_ids"]) {
            if (id.is_string() && isSnowflake(id.get<std::string>())) ids.push_back(id.get<std::string>());
        }
        if (ids.empty()) continue;
        const std::string folderId = folder.contains("id") && folder["id"].is_string() ? folder["id"].get<std::string>() : std::string();
        folders.push_back(Json{
            {"id", isSnowflake(folderId) ? Json(folderId) : Json(nullptr)},
            {"name", text(folder, "name")},
            {"color", folder.contains("color") && folder["color"].is_number_integer() ? Json(folder["color"].get<int>()) : Json(nullptr)},
            {"guildIds", ids},
        });
    }
    return folders;
}

Json directMessages(const Json& response) {
    Json out = Json::array();
    for (const Json& channel : items(response)) {
        const int kind = integer(channel, "type", -1);
        if (kind != 1 && kind != 3) continue;
        // A group with no name is named after its members, the way Discord shows it.
        std::string members;
        if (channel.contains("recipients") && channel["recipients"].is_array()) {
            for (const Json& user : channel["recipients"]) {
                std::string label = text(user, "global_name");
                if (label.empty()) label = text(user, "username");
                if (label.empty()) continue;
                members += (members.empty() ? std::string() : std::string(", ")) + label;
            }
        }
        // A direct message shows the other person's picture; a group shows its own icon, if it has one.
        std::string picture;
        if (kind == 1 && channel.contains("recipients") && channel["recipients"].is_array() && !channel["recipients"].empty()) {
            const Json& other = channel["recipients"][0];
            picture = userAvatarUrl(text(other, "id"), text(other, "avatar"));
        } else if (kind == 3) {
            picture = channelIconUrl(text(channel, "id"), text(channel, "icon"));
        }
        std::string name = text(channel, "name");
        if (name.empty()) name = members.empty() ? std::string("Conversation") : members;
        out.push_back(Json{{"id", text(channel, "id")}, {"name", name}, {"kind", kind}, {"iconUrl", picture}});
    }
    return out;
}

Json me(const Json& response) {
    std::string name = text(response, "global_name");
    if (name.empty()) name = text(response, "username");
    return Json{{"id", text(response, "id")}, {"name", name}, {"avatarUrl", userAvatarUrl(text(response, "id"), text(response, "avatar"))}};
}

Json reactionChange(const std::string& type, const Json& data, const std::string& selfId) {
    if (!data.is_object()) return nullptr;
    const std::string channel = text(data, "channel_id");
    const std::string message = text(data, "message_id");
    if (!isSnowflake(channel) || !isSnowflake(message)) return nullptr;

    const std::string prefix = "MESSAGE_REACTION_";
    if (type.rfind(prefix, 0) != 0) return nullptr;
    const std::string kind = type.substr(prefix.size());
    std::string op;
    if (kind == "ADD") op = "add";
    else if (kind == "REMOVE") op = "remove";
    else if (kind == "REMOVE_ALL") op = "clear";
    else if (kind == "REMOVE_EMOJI") op = "clearEmoji";
    else return nullptr;

    Json emoji = Json{{"emoji", std::string()}, {"emojiUrl", std::string()}};
    if (op == "add" || op == "remove" || op == "clearEmoji") {
        if (!data.contains("emoji") || !data["emoji"].is_object()) return nullptr;
        emoji = reactionEmoji(data["emoji"]);
    }
    const bool me = !selfId.empty() && text(data, "user_id") == selfId;
    return Json{{"op", op}, {"emoji", emoji["emoji"]}, {"emojiUrl", emoji["emojiUrl"]}, {"me", me}};
}

Json messages(const Json& response) {
    Json out = Json::array();
    // Discord sends the newest first. The page draws the oldest first.
    const auto list = items(response);
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const Json& message = *it;
        const Json& author = message.contains("author") ? message["author"] : Json();
        std::string name = text(author, "global_name");
        if (name.empty()) name = text(author, "username");

        Json reactions = Json::array();
        if (message.contains("reactions") && message["reactions"].is_array()) {
            for (const Json& reaction : message["reactions"]) {
                if (reactions.size() >= 64) break;
                Json item = reactionEmoji(reaction.contains("emoji") ? reaction["emoji"] : Json());
                item["count"] = integer(reaction, "count", 0);
                item["me"] = flag(reaction, "me");
                reactions.push_back(item);
            }
        }

        Json attachments = Json::array();
        if (message.contains("attachments") && message["attachments"].is_array()) {
            for (const Json& raw : message["attachments"]) {
                if (attachments.size() >= 10) break;
                Json item = attachment(raw);
                if (!item.is_null()) attachments.push_back(item);
            }
        }

        Json mentions = Json::array();
        if (message.contains("mentions") && message["mentions"].is_array()) {
            for (const Json& user : message["mentions"]) {
                if (mentions.size() >= 50) break;
                mentions.push_back(Json{{"id", text(user, "id")}, {"name", displayName(user)}});
            }
        }

        Json stickers = Json::array();
        if (message.contains("sticker_items") && message["sticker_items"].is_array()) {
            for (const Json& raw : message["sticker_items"]) {
                if (stickers.size() >= 3) break;
                Json item = sticker(raw);
                if (!item.is_null()) stickers.push_back(item);
            }
        }

        // The message this one replies to, as Discord sends it with the reply. Its text is cut short, as the page shows one line.
        Json reply;
        if (message.contains("referenced_message") && message["referenced_message"].is_object()) {
            const Json& original = message["referenced_message"];
            std::string snippet = text(original, "content");
            if (snippet.size() > 200) snippet = snippet.substr(0, 200);
            reply = Json{{"authorName", displayName(original.contains("author") ? original["author"] : Json())}, {"content", snippet}};
        }

        // The thread this message started, if any: shown as a card under the message.
        Json thread;
        if (message.contains("thread") && message["thread"].is_object()) {
            const Json& started = message["thread"];
            thread = Json{{"id", text(started, "id")}, {"name", text(started, "name")}, {"messageCount", integer(started, "message_count", 0)}};
        }

        Json embeds = Json::array();
        if (message.contains("embeds") && message["embeds"].is_array()) {
            for (const Json& raw : message["embeds"]) {
                if (embeds.size() >= 10) break;
                embeds.push_back(embed(raw));
            }
        }

        out.push_back(Json{
            {"id", text(message, "id")},
            {"authorId", text(author, "id")},
            {"authorName", name},
            {"authorAvatarUrl", userAvatarUrl(text(author, "id"), text(author, "avatar"))},
            {"content", text(message, "content")},
            {"timestamp", text(message, "timestamp")},
            {"edited", message.contains("edited_timestamp") && message["edited_timestamp"].is_string()},
            {"reactions", reactions},
            {"embeds", embeds},
            {"attachments", attachments},
            {"mentions", mentions},
            {"mentionEveryone", flag(message, "mention_everyone")},
            {"stickers", stickers},
            {"reply", reply},
            {"thread", thread},
        });
    }
    return out;
}

}  // namespace discord

namespace discord {

std::string newMessageBody(const std::string& content, const std::string& replyTo) {
    Json body = {{"content", content}};
    if (!replyTo.empty()) body["message_reference"] = {{"message_id", replyTo}};
    return body.dump();
}

bool validUpload(std::size_t count, std::size_t totalBytes) {
    return count <= kMaxUploadFiles && totalBytes <= kMaxUploadBytes;
}

std::string safeFileName(const std::string& name) {
    std::string out;
    for (const unsigned char byte : name) {
        if (out.size() >= 100) break;
        out += (std::isalnum(byte) || byte == '.' || byte == '-' || byte == '_') ? static_cast<char>(byte) : '_';
    }
    while (!out.empty() && out.front() == '.') out.erase(out.begin());
    return out.empty() ? std::string("file") : out;
}

std::string safeContentType(const std::string& type) {
    if (type.empty() || type.size() > 100) return "application/octet-stream";
    for (const unsigned char byte : type) {
        if (!(std::isalnum(byte) || byte == '/' || byte == '+' || byte == '.' || byte == '-')) return "application/octet-stream";
    }
    return type;
}

std::string uploadPayload(const std::string& content, const std::string& replyTo, const std::vector<std::string>& names) {
    Json body = {{"content", content}};
    if (!replyTo.empty()) body["message_reference"] = {{"message_id", replyTo}};
    Json attachments = Json::array();
    for (std::size_t i = 0; i < names.size(); ++i) attachments.push_back({{"id", i}, {"filename", names[i]}});
    body["attachments"] = attachments;
    return body.dump();
}

bool isAttachmentUrl(const std::string& url) {
    return url.rfind("https://cdn.discordapp.com/attachments/", 0) == 0;
}

std::string completeCharacters(const std::string& bytes) {
    // Only the last four bytes can belong to a character that was cut short.
    for (std::size_t back = 1; back <= 4 && back <= bytes.size(); ++back) {
        const std::size_t at = bytes.size() - back;
        const unsigned char byte = static_cast<unsigned char>(bytes[at]);
        if ((byte & 0xC0) == 0x80) continue;
        const std::size_t length = byte < 0x80 ? 1 : byte >= 0xF0 ? 4 : byte >= 0xE0 ? 3 : byte >= 0xC0 ? 2 : 1;
        return length > back ? bytes.substr(0, at) : bytes;
    }
    return bytes;
}

bool isTextBytes(const std::string& bytes) {
    std::size_t i = 0;
    while (i < bytes.size()) {
        const unsigned char lead = static_cast<unsigned char>(bytes[i]);
        if (lead == 0) return false;
        if (lead < 0x80) {
            ++i;
            continue;
        }
        std::size_t length = 0;
        if (lead >= 0xC2 && lead <= 0xDF) {
            length = 2;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            length = 3;
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            length = 4;
        } else {
            return false;
        }
        if (i + length > bytes.size()) return false;
        for (std::size_t j = 1; j < length; ++j) {
            if ((static_cast<unsigned char>(bytes[i + j]) & 0xC0) != 0x80) return false;
        }
        i += length;
    }
    return true;
}

bool decodeBase64(const std::string& text, std::string& out) {
    static const std::string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (text.size() % 4 != 0) return false;
    out.clear();
    out.reserve(text.size() / 4 * 3);
    for (std::size_t i = 0; i < text.size(); i += 4) {
        unsigned value = 0;
        int padding = 0;
        for (std::size_t j = 0; j < 4; ++j) {
            const char c = text[i + j];
            value <<= 6;
            if (c == '=' && i + 4 == text.size() && j >= 2) {
                ++padding;
            } else if (padding == 0 && alphabet.find(c) != std::string::npos) {
                value |= static_cast<unsigned>(alphabet.find(c));
            } else {
                return false;
            }
        }
        out.push_back(static_cast<char>((value >> 16) & 0xFF));
        if (padding < 2) out.push_back(static_cast<char>((value >> 8) & 0xFF));
        if (padding < 1) out.push_back(static_cast<char>(value & 0xFF));
    }
    return true;
}

std::string editMessageBody(const std::string& content) {
    return Json{{"content", content}}.dump();
}

std::string messagePath(const std::string& channel, const std::string& message) {
    return "/channels/" + channel + "/messages/" + message;
}

std::string reactionPath(const std::string& channel, const std::string& message, const std::string& emoji) {
    static const char* hex = "0123456789ABCDEF";
    std::string encoded;
    for (const unsigned char byte : emoji) {
        if (std::isalnum(byte) || byte == '-' || byte == '_' || byte == '.' || byte == '~') {
            encoded += static_cast<char>(byte);
        } else {
            encoded += '%';
            encoded += hex[byte >> 4];
            encoded += hex[byte & 0xF];
        }
    }
    return "/channels/" + channel + "/messages/" + message + "/reactions/" + encoded + "/@me";
}

bool validReactionEmoji(const std::string& emoji) {
    if (emoji.empty() || emoji.size() > 64) return false;
    for (const unsigned char byte : emoji) {
        if (byte < 0x20 || byte == 0x7F) return false;
    }
    return true;
}

bool validMessageText(const std::string& text) {
    if (text.find_first_not_of(" \t\r\n") == std::string::npos) return false;
    // Characters, not bytes: every byte that isn't a UTF-8 continuation byte starts one.
    std::size_t characters = 0;
    for (const unsigned char byte : text) {
        if ((byte & 0xC0) != 0x80) ++characters;
    }
    return characters <= kMaxMessageCharacters;
}

}  // namespace discord

