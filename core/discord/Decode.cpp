#include "Decode.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace discord {

using json = nlohmann::json;

namespace {

// Safety bounds on what a payload may carry. A value over its bound is refused, so a hostile server can't make the client keep
// unbounded text or lists.
constexpr std::size_t kMaxNameBytes = 256;
constexpr std::size_t kMaxChannelNameBytes = 1024;
constexpr std::size_t kMaxFilenameBytes = 1024;
constexpr std::size_t kMaxUrlBytes = 2048;
constexpr std::size_t kMaxContentBytes = 64 * 1024;
constexpr std::size_t kMaxListItems = 100;
constexpr std::int64_t kMaxSlowmodeSeconds = 21600;
constexpr std::size_t kMaxBase64Chars = 128;
// Message flag 2: the sender suppressed the message's embeds.
constexpr std::uint64_t kSuppressEmbedsFlag = 1ull << 2;

// Embed text bounds, in code points (Serein's limits), and the embed timestamp's shape.
constexpr std::size_t kEmbedKindChars = 32;
constexpr std::size_t kEmbedTitleChars = 256;
constexpr std::size_t kEmbedDescriptionChars = 4096;
constexpr std::size_t kEmbedAuthorChars = 256;
constexpr std::size_t kEmbedFooterChars = 2048;
constexpr std::size_t kEmbedFieldNameChars = 256;
constexpr std::size_t kEmbedFieldValueChars = 1024;
constexpr std::size_t kEmbedTimestampBytes = 64;
constexpr std::size_t kEmbedIconSize = 32;
constexpr std::uint32_t kMaxColor = 0xFFFFFF;

// The field's value, or nullptr when it is missing or null.
const json* present(const json& object, const char* key) {
    const auto found = object.find(key);
    return found == object.end() || found->is_null() ? nullptr : &*found;
}

std::optional<std::string> textField(const json& object, const char* key, std::size_t maxBytes) {
    const json* value = present(object, key);
    if (!value || !value->is_string()) {
        return std::nullopt;
    }
    const std::string& text = value->get_ref<const std::string&>();
    if (text.size() > maxBytes) {
        return std::nullopt;
    }
    return text;
}

std::optional<std::int64_t> integerField(const json& object, const char* key) {
    const json* value = present(object, key);
    if (!value || !value->is_number_integer()) {
        return std::nullopt;
    }
    return value->get<std::int64_t>();
}

std::optional<Snowflake> snowflakeField(const json& object, const char* key) {
    const json* value = present(object, key);
    return value ? parseSnowflake(*value) : std::nullopt;
}

bool boolField(const json& object, const char* key) {
    const json* value = present(object, key);
    return value && value->is_boolean() && value->get<bool>();
}

// Visits the entries of a list field, up to the bound. A field that isn't a list is ignored.
template <typename Visit>
void forEachEntry(const json& object, const char* key, Visit visit) {
    const json* list = present(object, key);
    if (!list || !list->is_array()) {
        return;
    }
    std::size_t examined = 0;
    for (const json& item : *list) {
        if (examined++ == kMaxListItems) {
            break;
        }
        visit(item);
    }
}

std::optional<Attachment> decodeAttachment(const json& value) {
    if (!value.is_object()) {
        return std::nullopt;
    }
    const auto id = snowflakeField(value, "id");
    const auto filename = textField(value, "filename", kMaxFilenameBytes);
    const auto size = integerField(value, "size");
    const auto url = textField(value, "url", kMaxUrlBytes);
    if (!id || !filename || filename->empty() || !size || *size < 0 || !url || url->rfind("https://", 0) != 0) {
        return std::nullopt;
    }
    Attachment attachment;
    attachment.id = *id;
    attachment.filename = *filename;
    attachment.size = static_cast<std::uint64_t>(*size);
    attachment.url = *url;
    attachment.contentType = textField(value, "content_type", kMaxNameBytes);
    return attachment;
}

// Keeps at most `chars` code points, cutting on a code point boundary, and reports whether it cut.
std::string truncateChars(const std::string& text, std::size_t chars, bool& limited) {
    std::size_t count = 0;
    for (std::size_t index = 0; index < text.size(); ++index) {
        if ((static_cast<unsigned char>(text[index]) & 0xC0) != 0x80) {
            if (count == chars) {
                limited = true;
                return text.substr(0, index);
            }
            ++count;
        }
    }
    return text;
}

// Text for an embed field: the value when it is a string, trimmed to the bound. Empty when absent.
std::string embedText(const json& object, const char* key, std::size_t chars, bool& limited) {
    const json* value = present(object, key);
    if (!value || !value->is_string()) {
        return {};
    }
    return truncateChars(value->get_ref<const std::string&>(), chars, limited);
}

bool hasControl(const std::string& text) {
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x20 || byte == 0x7F) {
            return true;
        }
    }
    return false;
}

// A URL is kept when it is short and has no control characters. Anything else is dropped and marks the embed limited.
std::string embedUrl(const json& object, const char* key, bool& limited) {
    const json* value = present(object, key);
    if (!value) {
        return {};
    }
    if (!value->is_string() || value->get_ref<const std::string&>().size() > kMaxUrlBytes ||
        hasControl(value->get_ref<const std::string&>())) {
        limited = true;
        return {};
    }
    return value->get<std::string>();
}

std::uint32_t unsignedField(const json& object, const char* key) {
    const auto value = integerField(object, key);
    return value && *value >= 0 && *value <= std::numeric_limits<std::uint32_t>::max() ? static_cast<std::uint32_t>(*value) : 0;
}

// Discord's ThumbHash placeholder, base64 with the standard alphabet and optional padding. Missing when it doesn't decode to at
// most kMaxPlaceholderBytes.
std::optional<std::vector<std::uint8_t>> decodeBase64(const std::string& text) {
    if (text.size() > kMaxBase64Chars) {
        return std::nullopt;
    }
    std::vector<std::uint8_t> bytes;
    std::uint32_t buffer = 0;
    int bits = 0;
    std::size_t data = 0;
    std::size_t padding = 0;
    for (const char c : text) {
        if (c == '=') {
            ++padding;
            continue;
        }
        if (padding != 0) {
            return std::nullopt;
        }
        int value = -1;
        if (c >= 'A' && c <= 'Z') {
            value = c - 'A';
        } else if (c >= 'a' && c <= 'z') {
            value = c - 'a' + 26;
        } else if (c >= '0' && c <= '9') {
            value = c - '0' + 52;
        } else if (c == '+') {
            value = 62;
        } else if (c == '/') {
            value = 63;
        }
        if (value < 0) {
            return std::nullopt;
        }
        buffer = ((buffer << 6) | static_cast<std::uint32_t>(value)) & 0xFFFFFF;
        bits += 6;
        ++data;
        if (bits >= 8) {
            bits -= 8;
            bytes.push_back(static_cast<std::uint8_t>((buffer >> bits) & 0xFF));
        }
    }
    // One leftover sextet can't encode a byte, and padding must complete a group of four.
    if (data % 4 == 1 || (padding != 0 && (data + padding) % 4 != 0) || padding > 2 || bytes.size() > kMaxPlaceholderBytes) {
        return std::nullopt;
    }
    return bytes;
}

// The media object of an embed. Its URLs are checked, and its placeholder is read only for version 1, as Discord defines it.
Immutable<EmbedMedia> decodeMedia(const json& value, bool& limited) {
    if (!value.is_object()) {
        return nullptr;
    }
    auto media = std::make_shared<EmbedMedia>();
    media->url = embedUrl(value, "url", limited);
    media->proxyUrl = embedUrl(value, "proxy_url", limited);
    media->width = unsignedField(value, "width");
    media->height = unsignedField(value, "height");
    if (integerField(value, "placeholder_version") == 1) {
        if (const auto text = textField(value, "placeholder", kMaxBase64Chars)) {
            if (const auto bytes = decodeBase64(*text)) {
                media->placeholder = *bytes;
            }
        }
    }
    return media;
}

// An author or footer icon, from its URL and proxy URL. Missing when neither is present.
Immutable<EmbedMedia> decodeIcon(const json& object, bool& limited) {
    auto icon = std::make_shared<EmbedMedia>();
    icon->url = embedUrl(object, "icon_url", limited);
    icon->proxyUrl = embedUrl(object, "proxy_icon_url", limited);
    if (icon->url.empty() && icon->proxyUrl.empty()) {
        return nullptr;
    }
    icon->width = kEmbedIconSize;
    icon->height = kEmbedIconSize;
    return icon;
}

Immutable<EmbedAuthor> decodeAuthor(const json& value, bool& limited) {
    if (!value.is_object()) {
        return nullptr;
    }
    auto author = std::make_shared<EmbedAuthor>();
    author->name = embedText(value, "name", kEmbedAuthorChars, limited);
    author->url = embedUrl(value, "url", limited);
    author->icon = decodeIcon(value, limited);
    return author;
}

std::optional<EmbedField> decodeField(const json& value, bool& limited) {
    if (!value.is_object()) {
        return std::nullopt;
    }
    EmbedField field;
    field.name = embedText(value, "name", kEmbedFieldNameChars, limited);
    field.value = embedText(value, "value", kEmbedFieldValueChars, limited);
    field.inlineField = boolField(value, "inline");
    return field;
}

// Discord's ISO-8601 timestamp, checked by shape only: YYYY-MM-DDTHH:MM:SS followed by anything within the length bound.
bool timestampShape(const std::string& text) {
    if (text.size() < 19 || text.size() > kEmbedTimestampBytes) {
        return false;
    }
    constexpr std::string_view kPattern = "dddd-dd-ddTdd:dd:dd";
    for (std::size_t index = 0; index < kPattern.size(); ++index) {
        const char expected = kPattern[index];
        const char actual = text[index];
        if (expected == 'd' ? (actual < '0' || actual > '9') : actual != expected) {
            return false;
        }
    }
    return true;
}

}  // namespace

std::optional<Snowflake> parseSnowflake(const json& value) {
    if (!value.is_string()) {
        return std::nullopt;
    }
    const std::string& text = value.get_ref<const std::string&>();
    if (text.empty() || text.size() > 20) {
        return std::nullopt;
    }
    Snowflake result = 0;
    for (char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        const auto digit = static_cast<Snowflake>(c - '0');
        // Refuse a value that would pass 2^64 - 1 with this digit.
        if (result > (std::numeric_limits<Snowflake>::max() - digit) / 10) {
            return std::nullopt;
        }
        result = result * 10 + digit;
    }
    return result == 0 ? std::nullopt : std::optional<Snowflake>(result);
}

std::optional<User> decodeUser(const json& value) {
    if (!value.is_object()) {
        return std::nullopt;
    }
    const auto id = snowflakeField(value, "id");
    const auto username = textField(value, "username", kMaxNameBytes);
    if (!id || !username || username->empty()) {
        return std::nullopt;
    }
    User user;
    user.id = *id;
    user.username = *username;
    user.globalName = textField(value, "global_name", kMaxNameBytes);
    if (user.globalName && user.globalName->empty()) {
        user.globalName.reset();
    }
    user.avatar = textField(value, "avatar", kMaxNameBytes);
    user.bot = boolField(value, "bot");
    return user;
}

std::optional<Channel> decodeChannel(const json& value) {
    if (!value.is_object()) {
        return std::nullopt;
    }
    const auto id = snowflakeField(value, "id");
    const auto type = integerField(value, "type");
    if (!id || !type || *type < 0 || *type > std::numeric_limits<std::uint8_t>::max()) {
        return std::nullopt;
    }
    Channel channel;
    channel.id = *id;
    channel.kind = static_cast<std::uint8_t>(*type);
    channel.guild = snowflakeField(value, "guild_id");
    channel.parent = snowflakeField(value, "parent_id");
    channel.lastMessage = snowflakeField(value, "last_message_id");
    if (const auto position = integerField(value, "position");
        position && *position >= std::numeric_limits<std::int32_t>::min() && *position <= std::numeric_limits<std::int32_t>::max()) {
        channel.position = static_cast<std::int32_t>(*position);
    }
    channel.name = textField(value, "name", kMaxChannelNameBytes).value_or("");
    channel.icon = textField(value, "icon", kMaxNameBytes);
    if (const auto slowmode = integerField(value, "rate_limit_per_user"); slowmode && *slowmode >= 0 && *slowmode <= kMaxSlowmodeSeconds) {
        channel.slowmodeSeconds = static_cast<std::uint32_t>(*slowmode);
    }
    forEachEntry(value, "recipients", [&](const json& item) {
        if (auto user = decodeUser(item)) {
            channel.recipients.push_back(std::move(*user));
        }
    });
    return channel;
}

std::optional<Reaction> decodeReaction(const json& value) {
    if (!value.is_object()) {
        return std::nullopt;
    }
    const json* emojiValue = present(value, "emoji");
    if (!emojiValue || !emojiValue->is_object()) {
        return std::nullopt;
    }
    Reaction reaction;
    reaction.emoji.id = snowflakeField(*emojiValue, "id");
    reaction.emoji.name = textField(*emojiValue, "name", kMaxEmojiNameBytes);
    // A name that is present but too long refuses the reaction, rather than leaving it to read as another emoji.
    if (present(*emojiValue, "name") && !reaction.emoji.name) {
        return std::nullopt;
    }
    if (!validReactionEmoji(reaction.emoji)) {
        return std::nullopt;
    }
    const auto count = integerField(value, "count");
    if (!count || *count <= 0 || *count > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    reaction.count = static_cast<std::uint32_t>(*count);
    reaction.me = boolField(value, "me");
    reaction.meBurst = boolField(value, "me_burst");
    return reaction;
}

std::optional<Embed> decodeEmbed(const json& value) {
    if (!value.is_object()) {
        return std::nullopt;
    }
    Embed embed;
    bool limited = false;
    embed.kind = embedText(value, "type", kEmbedKindChars, limited);
    if (!present(value, "type")) {
        embed.kind = "rich";
    }
    embed.title = embedText(value, "title", kEmbedTitleChars, limited);
    embed.description = embedText(value, "description", kEmbedDescriptionChars, limited);
    embed.url = embedUrl(value, "url", limited);
    if (const auto color = integerField(value, "color"); color && *color >= 0 && *color <= kMaxColor) {
        embed.color = static_cast<std::uint32_t>(*color);
    }
    if (const json* timestamp = present(value, "timestamp"); timestamp && timestamp->is_string()) {
        const std::string& text = timestamp->get_ref<const std::string&>();
        if (timestampShape(text)) {
            embed.timestamp = text;
        }
    }
    if (const json* author = present(value, "author")) {
        embed.author = decodeAuthor(*author, limited);
    }
    if (const json* provider = present(value, "provider")) {
        embed.provider = decodeAuthor(*provider, limited);
    }
    if (const json* footer = present(value, "footer"); footer && footer->is_object()) {
        auto parsed = std::make_shared<EmbedFooter>();
        parsed->text = embedText(*footer, "text", kEmbedFooterChars, limited);
        parsed->icon = decodeIcon(*footer, limited);
        embed.footer = std::move(parsed);
    }
    if (const json* fields = present(value, "fields"); fields && fields->is_array()) {
        limited = limited || fields->size() > kMaxEmbedFields;
        std::size_t examined = 0;
        for (const json& item : *fields) {
            if (examined++ == kMaxEmbedFields) {
                break;
            }
            if (auto field = decodeField(item, limited)) {
                embed.fields.push_back(std::move(*field));
            }
        }
    }
    if (const json* media = present(value, "image")) {
        embed.image = decodeMedia(*media, limited);
    }
    if (const json* media = present(value, "thumbnail")) {
        embed.thumbnail = decodeMedia(*media, limited);
    }
    if (const json* media = present(value, "video")) {
        embed.video = decodeMedia(*media, limited);
    }
    if (const json* media = present(value, "audio")) {
        embed.audio = decodeMedia(*media, limited);
    }
    // Over the byte budget, the last fields go first, as Serein drops them.
    while (embedBytes(embed) > kMaxEmbedBytes && !embed.fields.empty()) {
        embed.fields.pop_back();
        limited = true;
    }
    embed.limited = limited;
    return embed;
}

std::optional<Message> decodeMessage(const json& value) {
    if (!value.is_object()) {
        return std::nullopt;
    }
    const auto id = snowflakeField(value, "id");
    const auto channel = snowflakeField(value, "channel_id");
    const json* author = present(value, "author");
    const auto user = author ? decodeUser(*author) : std::nullopt;
    if (!id || !channel || !user) {
        return std::nullopt;
    }

    Message message;
    message.id = *id;
    message.channel = *channel;
    message.author = *user;

    // An absent content is an empty message (an attachment-only post). A present one that isn't text, or is too long, refuses the message.
    if (const json* content = present(value, "content")) {
        if (!content->is_string() || content->get_ref<const std::string&>().size() > kMaxContentBytes) {
            return std::nullopt;
        }
        message.content = content->get<std::string>();
    }

    if (const json* type = present(value, "type")) {
        const auto kind = type->is_number_integer() ? type->get<std::int64_t>() : -1;
        if (kind < 0 || kind > std::numeric_limits<std::uint8_t>::max()) {
            return std::nullopt;
        }
        message.kind = static_cast<std::uint8_t>(kind);
    }

    message.edited = present(value, "edited_timestamp") != nullptr;
    if (const json* reference = present(value, "message_reference"); reference && reference->is_object()) {
        message.replyTo = snowflakeField(*reference, "message_id");
    }

    forEachEntry(value, "mentions", [&](const json& item) {
        if (auto mention = decodeUser(item)) {
            message.mentions.push_back(std::move(*mention));
        }
    });
    forEachEntry(value, "mention_roles", [&](const json& item) {
        const auto role = parseSnowflake(item);
        if (role && std::find(message.mentionRoles.begin(), message.mentionRoles.end(), *role) == message.mentionRoles.end()) {
            message.mentionRoles.push_back(*role);
        }
    });
    message.mentionEveryone = boolField(value, "mention_everyone");
    forEachEntry(value, "attachments", [&](const json& item) {
        if (auto attachment = decodeAttachment(item)) {
            message.attachments.push_back(std::move(*attachment));
        }
    });

    // Reactions merge by emoji, so a repeated emoji is dropped rather than counted twice. The list keeps at most kMaxReactions.
    forEachEntry(value, "reactions", [&](const json& item) {
        if (message.reactions.size() >= kMaxReactions) {
            return;
        }
        auto reaction = decodeReaction(item);
        if (!reaction) {
            return;
        }
        const bool repeated = std::any_of(message.reactions.begin(), message.reactions.end(),
                                          [&](const Reaction& kept) { return sameEmoji(kept.emoji, reaction->emoji); });
        if (!repeated) {
            message.reactions.push_back(std::move(*reaction));
        }
    });

    if (const auto flags = integerField(value, "flags"); flags && *flags >= 0) {
        message.embedsSuppressed = (static_cast<std::uint64_t>(*flags) & kSuppressEmbedsFlag) != 0;
    }
    // Embeds are kept within the count and byte budgets. Anything past them marks the last kept embed limited, or an empty
    // limited embed when none fit, so the UI can say the card is partial.
    if (const json* embeds = present(value, "embeds"); embeds && embeds->is_array()) {
        std::size_t bytes = 0;
        bool limited = false;
        std::size_t examined = 0;
        for (const json& item : *embeds) {
            if (examined++ == kMaxEmbeds) {
                limited = true;
                break;
            }
            auto embed = decodeEmbed(item);
            if (!embed) {
                continue;
            }
            const std::size_t size = embedBytes(*embed);
            if (bytes + size > kMaxEmbedBytes) {
                limited = true;
                continue;
            }
            bytes += size;
            limited = limited || embed->limited;
            message.embeds.push_back(std::move(*embed));
        }
        if (limited) {
            if (message.embeds.empty()) {
                Embed placeholder;
                placeholder.limited = true;
                message.embeds.push_back(std::move(placeholder));
            } else {
                message.embeds.back().limited = true;
            }
        }
    }
    return message;
}

}  // namespace discord
