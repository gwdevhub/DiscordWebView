// Reaction and embed checks: the rules, the decoders, and the memory bounds. Platform-neutral.
#include <string>

#include "Check.h"
#include "Decode.h"

// Footprint guard: every embed in a message's list holds this much inline, so the optional parts must stay shared, not inline.
static_assert(sizeof(discord::Embed) <= 320, "Embed grew: keep its optional parts behind Immutable<T>");

namespace {

using namespace discord;
using json = nlohmann::json;

json author() {
    return json{{"id", "10"}, {"username", "jon"}};
}

// A message object with the given fields added to the required ones.
json messageWith(const json& extra) {
    json message = json{{"id", "50"}, {"channel_id", "20"}, {"author", author()}};
    for (auto it = extra.begin(); it != extra.end(); ++it) {
        message[it.key()] = it.value();
    }
    return message;
}

ReactionEmoji unicodeEmoji(const std::string& name) {
    ReactionEmoji emoji;
    emoji.name = name;
    return emoji;
}

ReactionEmoji customEmoji(Snowflake id, const std::string& name) {
    ReactionEmoji emoji;
    emoji.id = id;
    emoji.name = name;
    return emoji;
}

void reactionEmojiNeedsIdOrName() {
    ReactionEmoji idOnly;
    idOnly.id = 7;
    CHECK(validReactionEmoji(idOnly));
    CHECK(validReactionEmoji(unicodeEmoji("wave")));
    CHECK(!validReactionEmoji(ReactionEmoji{}));
}

void reactionEmojiNameBounds() {
    CHECK(!validReactionEmoji(unicodeEmoji("")));
    CHECK(!validReactionEmoji(unicodeEmoji("a\nb")));
    CHECK(validReactionEmoji(unicodeEmoji(std::string(128, 'x'))));
    CHECK(!validReactionEmoji(unicodeEmoji(std::string(129, 'x'))));
}

void customEmojiMergesByIdAndUnicodeByName() {
    CHECK(sameEmoji(customEmoji(7, "a"), customEmoji(7, "renamed")));
    CHECK(!sameEmoji(customEmoji(7, "a"), customEmoji(8, "a")));
    CHECK(!sameEmoji(customEmoji(7, "a"), unicodeEmoji("a")));
    CHECK(sameEmoji(unicodeEmoji("wave"), unicodeEmoji("wave")));
    CHECK(!sameEmoji(unicodeEmoji("wave"), unicodeEmoji("smile")));
}

void reactionListRules() {
    const std::vector<Reaction> duplicate = {
        Reaction{unicodeEmoji("wave"), 1, false, false},
        Reaction{unicodeEmoji("wave"), 2, false, false},
    };
    CHECK(!validReactions(duplicate));
    const std::vector<Reaction> zeroCount = {Reaction{unicodeEmoji("wave"), 0, false, false}};
    CHECK(!validReactions(zeroCount));
    std::vector<Reaction> tooMany;
    for (std::size_t index = 0; index <= kMaxReactions; ++index) {
        tooMany.push_back(Reaction{unicodeEmoji("e" + std::to_string(index)), 1, false, false});
    }
    CHECK(!validReactions(tooMany));
    tooMany.pop_back();
    CHECK(validReactions(tooMany));
}

void emojiLabelsAsTheUiShowsThem() {
    CHECK(emojiLabel(customEmoji(7, "wave")) == ":wave:");
    ReactionEmoji deleted;
    deleted.id = 7;
    CHECK(emojiLabel(deleted) == "Deleted emoji");
    CHECK(emojiLabel(unicodeEmoji("smile")) == "smile");
}

void decodeReactionReadsCountAndMine() {
    const auto reaction = decodeReaction(json{{"emoji", json{{"id", nullptr}, {"name", "wave"}}}, {"count", 3}, {"me", true}, {"me_burst", true}});
    CHECK(reaction.has_value());
    if (!reaction) {
        return;
    }
    CHECK(reaction->count == 3);
    CHECK(reaction->me);
    CHECK(reaction->meBurst);
    CHECK(reaction->emoji.name == std::optional<std::string>("wave"));
    CHECK(!reaction->emoji.id.has_value());
}

void decodeReactionRefusesBadEntries() {
    CHECK(!decodeReaction(json{{"emoji", json{{"name", "wave"}}}, {"count", 0}}).has_value());
    CHECK(!decodeReaction(json{{"emoji", json{{"name", "wave"}}}}).has_value());
    CHECK(!decodeReaction(json{{"emoji", json{}}, {"count", 1}}).has_value());
    CHECK(!decodeReaction(json{{"emoji", json{{"name", std::string(129, 'x')}}}, {"count", 1}}).has_value());
    CHECK(!decodeReaction(json{{"emoji", "wave"}, {"count", 1}}).has_value());
}

void messageReactionsSkipBadAndRepeatedEntries() {
    const auto message = decodeMessage(messageWith(json{{"reactions", json::array({
        json{{"emoji", json{{"id", "7"}, {"name", "a"}}}, {"count", 2}},
        json{{"emoji", json{{"name", "bad"}}}, {"count", 0}},
        json{{"emoji", json{{"id", "7"}, {"name", "renamed"}}}, {"count", 5}},
        json{{"emoji", json{{"name", "wave"}}}, {"count", 1}},
    })}}));
    CHECK(message.has_value());
    CHECK(message && message->reactions.size() == 2);
    CHECK(message && message->reactions[0].count == 2);
    CHECK(message && message->reactions[1].emoji.name == std::optional<std::string>("wave"));
}

void messageReactionsStopAtTheBound() {
    json reactions = json::array();
    for (int index = 0; index < 70; ++index) {
        reactions.push_back(json{{"emoji", json{{"name", "e" + std::to_string(index)}}}, {"count", 1}});
    }
    const auto message = decodeMessage(messageWith(json{{"reactions", reactions}}));
    CHECK(message && message->reactions.size() == kMaxReactions);
    CHECK(message && validReactions(message->reactions));
}

void messageReadsSuppressEmbedsFlag() {
    const auto suppressed = decodeMessage(messageWith(json{{"flags", 4}}));
    CHECK(suppressed && suppressed->embedsSuppressed);
    const auto shown = decodeMessage(messageWith(json{{"flags", 0}}));
    CHECK(shown && !shown->embedsSuppressed);
}

void richEmbedDecodesEveryPart() {
    const auto embed = decodeEmbed(json{
        {"type", "rich"}, {"title", "A card"}, {"description", "**Native** card"}, {"url", "https://example.com/a"},
        {"color", 5793266}, {"timestamp", "2026-12-08T10:00:00+00:00"},
        {"author", json{{"name", "Writer"}, {"proxy_icon_url", "https://media.example/a.png"}}},
        {"footer", json{{"text", "footer"}, {"icon_url", "https://example.com/i.png"}}},
        {"fields", json::array({json{{"name", "Version"}, {"value", "1"}, {"inline", true}}})},
        {"image", json{{"url", "https://example.com/a.png"}, {"width", 400}, {"height", 200},
                       {"placeholder", "AQIDBAU="}, {"placeholder_version", 1}}},
    });
    CHECK(embed.has_value());
    if (!embed) {
        return;
    }
    CHECK(embed->kind == "rich");
    CHECK(embed->title == "A card");
    CHECK(embed->color == std::optional<std::uint32_t>(5793266));
    CHECK(embed->timestamp == "2026-12-08T10:00:00+00:00");
    CHECK(embed->author && embed->author->name == "Writer");
    CHECK(embed->author && embed->author->icon && embed->author->icon->width == 32);
    CHECK(embed->footer && embed->footer->text == "footer");
    CHECK(embed->fields.size() == 1 && embed->fields[0].inlineField);
    CHECK(embed->image && embed->image->width == 400);
    CHECK(embed->image && embed->image->placeholder == std::vector<std::uint8_t>({1, 2, 3, 4, 5}));
    CHECK(!embed->limited);
    CHECK(validEmbeds({*embed}));
}

void placeholderIsReadOnlyForVersionOne() {
    const auto version2 = decodeEmbed(json{{"image", json{{"url", "https://example.com/a.png"}, {"placeholder", "AQID"}, {"placeholder_version", 2}}}});
    CHECK(version2 && version2->image && version2->image->placeholder.empty());
    const auto malformed = decodeEmbed(json{{"image", json{{"placeholder", "@@"}, {"placeholder_version", 1}}}});
    CHECK(malformed && malformed->image && malformed->image->placeholder.empty());
    const auto oneSextet = decodeEmbed(json{{"image", json{{"placeholder", "A"}, {"placeholder_version", 1}}}});
    CHECK(oneSextet && oneSextet->image && oneSextet->image->placeholder.empty());
}

void textIsTrimmedByCodePointsAndMarksTheEmbedLimited() {
    const auto title = decodeEmbed(json{{"title", std::string(300, 'x')}});
    CHECK(title && title->title.size() == 256 && title->limited);
    // Two bytes per character, so the cut lands on 4096 characters, which is 8192 bytes.
    std::string accents;
    for (int index = 0; index < 5000; ++index) {
        accents += "\xC3\xA9";
    }
    const auto description = decodeEmbed(json{{"description", accents}});
    CHECK(description && description->description.size() == 8192 && description->limited);
}

void fieldsStopAtTwentyFive() {
    json fields = json::array();
    for (int index = 0; index < 30; ++index) {
        fields.push_back(json{{"name", "n"}, {"value", "v"}});
    }
    const auto embed = decodeEmbed(json{{"fields", fields}});
    CHECK(embed && embed->fields.size() == 25 && embed->limited);
}

void badEmbedPiecesAreDroppedNotTheWholeEmbed() {
    const auto embed = decodeEmbed(json{
        {"title", "kept"}, {"color", 0x1000000}, {"url", "https://example.com/\n"},
        {"timestamp", "not a date"}, {"author", "not an object"}});
    CHECK(embed.has_value());
    CHECK(embed && embed->title == "kept");
    CHECK(embed && !embed->color.has_value());
    CHECK(embed && embed->url.empty() && embed->limited);
    CHECK(embed && embed->timestamp.empty());
    CHECK(embed && !embed->author);
}

void timestampShapeIsChecked() {
    const auto good = decodeEmbed(json{{"timestamp", "2026-12-08T10:00:00.000Z"}});
    CHECK(good && good->timestamp == "2026-12-08T10:00:00.000Z");
    const auto bad = decodeEmbed(json{{"timestamp", "2026/12/08 10:00"}});
    CHECK(bad && bad->timestamp.empty());
}

void embedNeedsAnObject() {
    CHECK(!decodeEmbed(json("x")).has_value());
    CHECK(!decodeEmbed(json::array()).has_value());
}

void messageEmbedsStopAtTheCountBound() {
    json embeds = json::array();
    for (int index = 0; index < 12; ++index) {
        embeds.push_back(json{{"title", "card " + std::to_string(index)}});
    }
    const auto message = decodeMessage(messageWith(json{{"embeds", embeds}}));
    CHECK(message && message->embeds.size() == kMaxEmbeds);
    CHECK(message && message->embeds.back().limited);
    CHECK(message && validEmbeds(message->embeds));
}

void messageEmbedsStopAtTheByteBound() {
    // Each embed is 25 fields of 256 and 1024 characters, about 38 KiB, so a second one does not fit in 64 KiB.
    const std::string name(256, 'n');
    const std::string value(1024, 'v');
    json fields = json::array();
    for (int index = 0; index < 25; ++index) {
        fields.push_back(json{{"name", name}, {"value", value}});
    }
    json embeds = json::array({json{{"fields", fields}}, json{{"fields", fields}}, json{{"fields", fields}}});
    const auto message = decodeMessage(messageWith(json{{"embeds", embeds}}));
    CHECK(message.has_value());
    if (!message) {
        return;
    }
    CHECK(message->embeds.size() == 1);
    CHECK(message->embeds.back().limited);
    CHECK(embedsBytes(message->embeds) <= kMaxEmbedBytes);
    CHECK(validEmbeds(message->embeds));
}

void validEmbedsRefusesTooManyCards() {
    std::vector<Embed> embeds(kMaxEmbeds + 1);
    CHECK(!validEmbeds(embeds));
    embeds.pop_back();
    CHECK(validEmbeds(embeds));
}

}  // namespace

void runReactionsAndEmbedsTests() {
    reactionEmojiNeedsIdOrName();
    reactionEmojiNameBounds();
    customEmojiMergesByIdAndUnicodeByName();
    reactionListRules();
    emojiLabelsAsTheUiShowsThem();
    decodeReactionReadsCountAndMine();
    decodeReactionRefusesBadEntries();
    messageReactionsSkipBadAndRepeatedEntries();
    messageReactionsStopAtTheBound();
    messageReadsSuppressEmbedsFlag();
    richEmbedDecodesEveryPart();
    placeholderIsReadOnlyForVersionOne();
    textIsTrimmedByCodePointsAndMarksTheEmbedLimited();
    fieldsStopAtTwentyFive();
    badEmbedPiecesAreDroppedNotTheWholeEmbed();
    timestampShapeIsChecked();
    embedNeedsAnObject();
    messageEmbedsStopAtTheCountBound();
    messageEmbedsStopAtTheByteBound();
    validEmbedsRefusesTooManyCards();
}
