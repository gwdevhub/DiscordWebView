// The Discord data the core logic works on. Plain structs with no platform code, so the same header serves every platform.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace discord {

// A Discord ID. Zero is never a real ID.
using Snowflake = std::uint64_t;

struct Role {
    Snowflake id = 0;
    // The role's permission bits, as Discord sends them.
    std::uint64_t bits = 0;
    std::string name;
    std::int32_t position = 0;
    bool managed = false;
};

// A permission overwrite on a channel. Kind 0 targets a role (the guild's @everyone role has the guild's ID); kind 1 targets a member.
struct Overwrite {
    Snowflake id = 0;
    std::uint8_t kind = 0;
    std::uint64_t allow = 0;
    std::uint64_t deny = 0;
};

// The current user's membership in a guild.
struct Member {
    std::vector<Snowflake> roles;
    // UTC Unix seconds. Missing means no timeout.
    std::optional<std::int64_t> timeoutUntil;
};

// The guild data the permission calculation needs. Each optional part is missing when it wasn't received.
struct Guild {
    Snowflake id = 0;
    std::optional<Snowflake> owner;
    std::optional<std::vector<Role>> roles;
    std::optional<Member> member;
};

// A Discord user, as messages and channels show them.
struct User {
    Snowflake id = 0;
    std::string username;
    // The display name, when the account has one.
    std::optional<std::string> globalName;
    std::optional<std::string> avatar;
    bool bot = false;
};

// Channel types, numbered as Discord numbers them.
namespace channel_type {
inline constexpr std::uint8_t kGuildText = 0;
inline constexpr std::uint8_t kDirectMessage = 1;
inline constexpr std::uint8_t kGuildVoice = 2;
inline constexpr std::uint8_t kGroupDirectMessage = 3;
inline constexpr std::uint8_t kGuildCategory = 4;
inline constexpr std::uint8_t kGuildAnnouncement = 5;
inline constexpr std::uint8_t kAnnouncementThread = 10;
inline constexpr std::uint8_t kPublicThread = 11;
inline constexpr std::uint8_t kPrivateThread = 12;
inline constexpr std::uint8_t kGuildStageVoice = 13;
inline constexpr std::uint8_t kGuildForum = 15;
inline constexpr std::uint8_t kGuildMedia = 16;

// Whether a channel of this type holds messages. Voice channels are included, as Serein includes them for text in voice.
constexpr bool supportsText(std::uint8_t kind) {
    return kind <= kGroupDirectMessage || kind == kGuildAnnouncement ||
           (kind >= kAnnouncementThread && kind <= kGuildStageVoice);
}
}  // namespace channel_type

struct Channel {
    Snowflake id = 0;
    std::uint8_t kind = 0;
    // Missing for direct messages and group DMs.
    std::optional<Snowflake> guild;
    std::optional<Snowflake> parent;
    std::optional<Snowflake> lastMessage;
    std::string name;
    std::int32_t position = 0;
    // Only direct messages and group DMs have recipients.
    std::vector<User> recipients;
    // Seconds a member waits between messages here. Zero when slowmode is off.
    std::uint32_t slowmodeSeconds = 0;
    std::optional<std::string> icon;
};

// An emoji on a reaction. A custom emoji has an ID; a unicode emoji has only a name.
struct ReactionEmoji {
    std::optional<Snowflake> id;
    std::optional<std::string> name;
};

struct Reaction {
    ReactionEmoji emoji;
    std::uint32_t count = 0;
    // The current user reacted with this emoji.
    bool me = false;
    // The current user reacted with a super reaction.
    bool meBurst = false;
};

inline constexpr std::size_t kMaxReactions = 64;
inline constexpr std::size_t kMaxEmojiNameBytes = 128;

// A reaction list entry's emoji: it needs an ID or a name, and a name is 1 to 128 bytes with no control characters.
bool validReactionEmoji(const ReactionEmoji& emoji);
// Custom emoji are compared by ID, unicode emoji by name. The rule Serein uses to merge reactions.
bool sameEmoji(const ReactionEmoji& a, const ReactionEmoji& b);
// Whether a list has at most kMaxReactions entries, each valid, with a positive count, and no emoji twice.
bool validReactions(const std::vector<Reaction>& reactions);
// The emoji as the UI shows it: ":name:" for a custom emoji, the name for a unicode one.
std::string emojiLabel(const ReactionEmoji& emoji);

// A decoded part that is never changed after decoding, so it can be shared. An empty optional part costs one pointer, not its contents.
template <typename T>
using Immutable = std::shared_ptr<const T>;

// Image, thumbnail, video, audio and icon attachments in an embed. An empty string means absent.
struct EmbedMedia {
    std::string url;
    std::string proxyUrl;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    // A decoded ThumbHash, painted until the picture loads. Empty when absent.
    std::vector<std::uint8_t> placeholder;
};

struct EmbedAuthor {
    std::string name;
    std::string url;
    Immutable<EmbedMedia> icon;
};

struct EmbedFooter {
    std::string text;
    Immutable<EmbedMedia> icon;
};

struct EmbedField {
    std::string name;
    std::string value;
    bool inlineField = false;
};

// A rich embed. Text fields are empty when absent. `limited` is set when the decoder trimmed or dropped something to fit the bounds.
struct Embed {
    std::string kind;
    std::string title;
    std::string description;
    std::string url;
    std::string timestamp;
    std::optional<std::uint32_t> color;
    Immutable<EmbedAuthor> author;
    Immutable<EmbedAuthor> provider;
    Immutable<EmbedFooter> footer;
    std::vector<EmbedField> fields;
    Immutable<EmbedMedia> image;
    Immutable<EmbedMedia> thumbnail;
    Immutable<EmbedMedia> video;
    Immutable<EmbedMedia> audio;
    bool limited = false;
};

inline constexpr std::size_t kMaxEmbeds = 10;
inline constexpr std::size_t kMaxEmbedBytes = 64 * 1024;
inline constexpr std::size_t kMaxEmbedFields = 25;
inline constexpr std::size_t kMaxPlaceholderBytes = 64;

// The bytes one embed holds, counting its text and placeholders.
std::size_t embedBytes(const Embed& embed);
// The bytes an embed list holds: the budget that kMaxEmbedBytes bounds.
std::size_t embedsBytes(const std::vector<Embed>& embeds);
// Whether a list is within every count and length bound. The decoder only produces lists that pass.
bool validEmbeds(const std::vector<Embed>& embeds);

struct Attachment {
    Snowflake id = 0;
    std::string filename;
    std::uint64_t size = 0;
    // The download address. Always https.
    std::string url;
    std::optional<std::string> contentType;
};

struct Message {
    Snowflake id = 0;
    Snowflake channel = 0;
    User author;
    std::string content;
    // Discord's message type. 0 is an ordinary message.
    std::uint8_t kind = 0;
    bool edited = false;
    // The message this one replies to, when it is a reply.
    std::optional<Snowflake> replyTo;
    std::vector<User> mentions;
    std::vector<Snowflake> mentionRoles;
    bool mentionEveryone = false;
    std::vector<Attachment> attachments;
    // Empty when no reactions are on the message.
    std::vector<Reaction> reactions;
    std::vector<Embed> embeds;
    // The sender suppressed the message's embeds, so they are not shown.
    bool embedsSuppressed = false;
};

}  // namespace discord
