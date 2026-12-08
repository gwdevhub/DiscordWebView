#include "Model.h"

namespace discord {

namespace {

// Serein's bounds for embed text, in code points, and for embed URLs, in bytes.
constexpr std::size_t kMaxEmbedKindChars = 32;
constexpr std::size_t kMaxEmbedTitleChars = 256;
constexpr std::size_t kMaxEmbedDescriptionChars = 4096;
constexpr std::size_t kMaxEmbedAuthorChars = 256;
constexpr std::size_t kMaxEmbedFooterChars = 2048;
constexpr std::size_t kMaxEmbedFieldNameChars = 256;
constexpr std::size_t kMaxEmbedFieldValueChars = 1024;
constexpr std::size_t kMaxEmbedUrlBytes = 2048;
constexpr std::size_t kMaxEmbedTimestampBytes = 64;

// Counts code points in UTF-8: every byte that isn't a continuation byte starts one.
std::size_t codePoints(const std::string& text) {
    std::size_t count = 0;
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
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

bool validUrl(const std::string& url) {
    return url.size() <= kMaxEmbedUrlBytes && !hasControl(url);
}

bool validMedia(const EmbedMedia& media) {
    return validUrl(media.url) && validUrl(media.proxyUrl) && media.placeholder.size() <= kMaxPlaceholderBytes;
}

bool validOptionalMedia(const Immutable<EmbedMedia>& media) {
    return !media || validMedia(*media);
}

std::size_t mediaBytes(const EmbedMedia& media) {
    return media.url.size() + media.proxyUrl.size() + media.placeholder.size();
}

std::size_t optionalMediaBytes(const Immutable<EmbedMedia>& media) {
    return media ? mediaBytes(*media) : 0;
}

std::size_t authorBytes(const EmbedAuthor& author) {
    return author.name.size() + author.url.size() + optionalMediaBytes(author.icon);
}

std::size_t measureEmbed(const Embed& embed) {
    std::size_t total = sizeof(Embed) + embed.kind.size() + embed.title.size() + embed.description.size() + embed.url.size() +
                        embed.timestamp.size() + optionalMediaBytes(embed.image) + optionalMediaBytes(embed.thumbnail) +
                        optionalMediaBytes(embed.video) + optionalMediaBytes(embed.audio);
    if (embed.author) {
        total += authorBytes(*embed.author);
    }
    if (embed.provider) {
        total += authorBytes(*embed.provider);
    }
    if (embed.footer) {
        total += embed.footer->text.size() + optionalMediaBytes(embed.footer->icon);
    }
    for (const EmbedField& field : embed.fields) {
        total += sizeof(EmbedField) + field.name.size() + field.value.size();
    }
    return total;
}

bool validAuthor(const EmbedAuthor& author) {
    return codePoints(author.name) <= kMaxEmbedAuthorChars && validUrl(author.url) && validOptionalMedia(author.icon);
}

bool validEmbed(const Embed& embed) {
    if (codePoints(embed.kind) > kMaxEmbedKindChars || codePoints(embed.title) > kMaxEmbedTitleChars ||
        codePoints(embed.description) > kMaxEmbedDescriptionChars || !validUrl(embed.url) ||
        embed.timestamp.size() > kMaxEmbedTimestampBytes || embed.fields.size() > kMaxEmbedFields) {
        return false;
    }
    for (const EmbedField& field : embed.fields) {
        if (codePoints(field.name) > kMaxEmbedFieldNameChars || codePoints(field.value) > kMaxEmbedFieldValueChars) {
            return false;
        }
    }
    if ((embed.author && !validAuthor(*embed.author)) || (embed.provider && !validAuthor(*embed.provider))) {
        return false;
    }
    if (embed.footer && (codePoints(embed.footer->text) > kMaxEmbedFooterChars || !validOptionalMedia(embed.footer->icon))) {
        return false;
    }
    return validOptionalMedia(embed.image) && validOptionalMedia(embed.thumbnail) && validOptionalMedia(embed.video) &&
           validOptionalMedia(embed.audio);
}

}  // namespace

bool validReactionEmoji(const ReactionEmoji& emoji) {
    if (!emoji.id && !emoji.name) {
        return false;
    }
    if (!emoji.name) {
        return true;
    }
    return !emoji.name->empty() && emoji.name->size() <= kMaxEmojiNameBytes && !hasControl(*emoji.name);
}

bool sameEmoji(const ReactionEmoji& a, const ReactionEmoji& b) {
    if (a.id || b.id) {
        return a.id == b.id;
    }
    return a.name == b.name;
}

bool validReactions(const std::vector<Reaction>& reactions) {
    if (reactions.size() > kMaxReactions) {
        return false;
    }
    for (std::size_t index = 0; index < reactions.size(); ++index) {
        const Reaction& reaction = reactions[index];
        if (!validReactionEmoji(reaction.emoji) || reaction.count == 0) {
            return false;
        }
        for (std::size_t earlier = 0; earlier < index; ++earlier) {
            if (sameEmoji(reaction.emoji, reactions[earlier].emoji)) {
                return false;
            }
        }
    }
    return true;
}

std::string emojiLabel(const ReactionEmoji& emoji) {
    if (emoji.id && emoji.name) {
        return ":" + *emoji.name + ":";
    }
    if (emoji.id) {
        return "Deleted emoji";
    }
    return emoji.name ? *emoji.name : "Emoji";
}

std::size_t embedBytes(const Embed& embed) {
    return measureEmbed(embed);
}

std::size_t embedsBytes(const std::vector<Embed>& embeds) {
    std::size_t total = 0;
    for (const Embed& embed : embeds) {
        total += measureEmbed(embed);
    }
    return total;
}

bool validEmbeds(const std::vector<Embed>& embeds) {
    if (embeds.size() > kMaxEmbeds || embedsBytes(embeds) > kMaxEmbedBytes) {
        return false;
    }
    for (const Embed& embed : embeds) {
        if (!validEmbed(embed)) {
            return false;
        }
    }
    return true;
}

}  // namespace discord
