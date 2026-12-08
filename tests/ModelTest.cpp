// Model decoding checks. Platform-neutral: the same test runs on Windows and Linux.
#include <string>

#include "Check.h"
#include "Decode.h"

namespace {

using namespace discord;
using json = nlohmann::json;

void snowflakesAreDecimalStrings() {
    CHECK(parseSnowflake(json("1")) == std::optional<Snowflake>(1));
    CHECK(parseSnowflake(json("18446744073709551615")) == std::optional<Snowflake>(18446744073709551615ull));
    CHECK(!parseSnowflake(json("")).has_value());
    CHECK(!parseSnowflake(json("0")).has_value());
    CHECK(!parseSnowflake(json("12a")).has_value());
    CHECK(!parseSnowflake(json("-1")).has_value());
    CHECK(!parseSnowflake(json("18446744073709551616")).has_value());
    // Wraps to a nonzero value without the overflow check.
    CHECK(!parseSnowflake(json("18446744073709551700")).has_value());
    CHECK(!parseSnowflake(json("100000000000000000000")).has_value());
    CHECK(!parseSnowflake(json(5)).has_value());
}

void userKeepsIdentityAndDropsEmptyDisplayName() {
    const auto user = decodeUser(json{{"id", "10"}, {"username", "jon"}, {"global_name", ""}, {"avatar", "abc"}, {"bot", true}});
    CHECK(user.has_value());
    if (!user) {
        return;
    }
    CHECK(user->id == 10);
    CHECK(user->username == "jon");
    CHECK(!user->globalName.has_value());
    CHECK(user->avatar == std::optional<std::string>("abc"));
    CHECK(user->bot);
}

void userNeedsIdAndUsername() {
    CHECK(!decodeUser(json{{"username", "jon"}}).has_value());
    CHECK(!decodeUser(json{{"id", "10"}}).has_value());
    CHECK(!decodeUser(json{{"id", "10"}, {"username", ""}}).has_value());
    // A display name that isn't text is dropped, and the user still decodes.
    CHECK(decodeUser(json{{"id", "10"}, {"username", "jon"}, {"global_name", json::array()}}).has_value());
}

void channelDecodesTextChannel() {
    const auto channel = decodeChannel(json{{"id", "20"}, {"type", 0}, {"guild_id", "30"}, {"parent_id", "40"},
                                            {"name", "general"}, {"position", 3}, {"rate_limit_per_user", 5}});
    CHECK(channel.has_value());
    if (!channel) {
        return;
    }
    CHECK(channel->id == 20);
    CHECK(channel->kind == channel_type::kGuildText);
    CHECK(channel->guild == std::optional<Snowflake>(30));
    CHECK(channel->parent == std::optional<Snowflake>(40));
    CHECK(channel->name == "general");
    CHECK(channel->position == 3);
    CHECK(channel->slowmodeSeconds == 5);
}

void channelNeedsIdAndType() {
    CHECK(!decodeChannel(json{{"type", 0}}).has_value());
    CHECK(!decodeChannel(json{{"id", "20"}}).has_value());
    CHECK(!decodeChannel(json{{"id", "20"}, {"type", 256}}).has_value());
    CHECK(!decodeChannel(json{{"id", "20"}, {"type", -1}}).has_value());
}

void channelDropsUnreadableOptionalValues() {
    const auto channel = decodeChannel(json{{"id", "20"}, {"type", 1}, {"guild_id", "bad"}, {"rate_limit_per_user", 99999},
                                            {"position", 5000000000ll}});
    CHECK(channel.has_value());
    if (!channel) {
        return;
    }
    CHECK(!channel->guild.has_value());
    CHECK(channel->slowmodeSeconds == 0);
    CHECK(channel->position == 0);
}

void groupRecipientsSkipAnUnreadableEntry() {
    const auto channel = decodeChannel(json{
        {"id", "20"}, {"type", 3},
        {"recipients", json::array({json{{"id", "1"}, {"username", "a"}}, json{{"username", "no id"}}, json{{"id", "2"}, {"username", "b"}}})}});
    CHECK(channel.has_value());
    CHECK(channel && channel->recipients.size() == 2);
}

void messageDecodesAuthorContentAndReply() {
    const auto message = decodeMessage(json{
        {"id", "50"}, {"channel_id", "20"}, {"content", "hello"},
        {"author", json{{"id", "10"}, {"username", "jon"}}},
        {"message_reference", json{{"message_id", "49"}}},
        {"edited_timestamp", "2026-12-08T10:00:00+00:00"}});
    CHECK(message.has_value());
    if (!message) {
        return;
    }
    CHECK(message->id == 50);
    CHECK(message->channel == 20);
    CHECK(message->author.username == "jon");
    CHECK(message->content == "hello");
    CHECK(message->kind == 0);
    CHECK(message->edited);
    CHECK(message->replyTo == std::optional<Snowflake>(49));
}

void messageNeedsIdChannelAndAuthor() {
    const json author = json{{"id", "10"}, {"username", "jon"}};
    CHECK(!decodeMessage(json{{"channel_id", "20"}, {"author", author}}).has_value());
    CHECK(!decodeMessage(json{{"id", "50"}, {"author", author}}).has_value());
    CHECK(!decodeMessage(json{{"id", "50"}, {"channel_id", "20"}}).has_value());
}

void messageRefusesBadContentOrType() {
    const json author = json{{"id", "10"}, {"username", "jon"}};
    CHECK(!decodeMessage(json{{"id", "50"}, {"channel_id", "20"}, {"author", author}, {"content", 5}}).has_value());
    CHECK(!decodeMessage(json{{"id", "50"}, {"channel_id", "20"}, {"author", author}, {"type", 300}}).has_value());
    const std::string tooLong(64 * 1024 + 1, 'x');
    CHECK(!decodeMessage(json{{"id", "50"}, {"channel_id", "20"}, {"author", author}, {"content", tooLong}}).has_value());
}

void attachmentOnlyMessageHasEmptyContent() {
    const auto message = decodeMessage(json{{"id", "50"}, {"channel_id", "20"}, {"author", json{{"id", "10"}, {"username", "jon"}}}});
    CHECK(message && message->content.empty());
    CHECK(message && !message->edited);
}

void messageKeepsGoodAttachmentsAndDropsBadOnes() {
    const auto message = decodeMessage(json{
        {"id", "50"}, {"channel_id", "20"}, {"author", json{{"id", "10"}, {"username", "jon"}}},
        {"attachments", json::array({
            json{{"id", "1"}, {"filename", "a.png"}, {"size", 12}, {"url", "https://cdn.example/a.png"}, {"content_type", "image/png"}},
            json{{"id", "2"}, {"filename", "b.png"}, {"size", 12}, {"url", "http://cdn.example/b.png"}},
            json{{"id", "3"}, {"filename", "c.png"}, {"size", -4}, {"url", "https://cdn.example/c.png"}},
        })}});
    CHECK(message.has_value());
    CHECK(message && message->attachments.size() == 1);
    if (!message || message->attachments.empty()) {
        return;
    }
    CHECK(message->attachments[0].filename == "a.png");
    CHECK(message->attachments[0].size == 12);
    CHECK(message->attachments[0].contentType == std::optional<std::string>("image/png"));
}

void mentionRolesAreDeduplicatedAndSkipBadIds() {
    const auto message = decodeMessage(json{
        {"id", "50"}, {"channel_id", "20"}, {"author", json{{"id", "10"}, {"username", "jon"}}},
        {"mention_roles", json::array({"7", "7", "bad", "8"})}, {"mention_everyone", true}});
    CHECK(message && message->mentionRoles == std::vector<Snowflake>({7, 8}));
    CHECK(message && message->mentionEveryone);
}

void mentionsStopAtTheListBound() {
    json mentions = json::array();
    for (int index = 0; index < 150; ++index) {
        mentions.push_back(json{{"id", std::to_string(index + 1)}, {"username", "u"}});
    }
    const auto message = decodeMessage(json{
        {"id", "50"}, {"channel_id", "20"}, {"author", json{{"id", "10"}, {"username", "jon"}}}, {"mentions", mentions}});
    CHECK(message && message->mentions.size() == 100);
}

void channelTypesSupportTextAsSereinDoes() {
    using namespace discord::channel_type;
    for (std::uint8_t kind : {0, 1, 2, 3, 5, 10, 11, 12, 13}) {
        CHECK(supportsText(kind));
    }
    for (std::uint8_t kind : {4, 6, 7, 8, 9, 14, 15, 16}) {
        CHECK(!supportsText(kind));
    }
}

}  // namespace

void runModelTests() {
    snowflakesAreDecimalStrings();
    userKeepsIdentityAndDropsEmptyDisplayName();
    userNeedsIdAndUsername();
    channelDecodesTextChannel();
    channelNeedsIdAndType();
    channelDropsUnreadableOptionalValues();
    groupRecipientsSkipAnUnreadableEntry();
    messageDecodesAuthorContentAndReply();
    messageNeedsIdChannelAndAuthor();
    messageRefusesBadContentOrType();
    attachmentOnlyMessageHasEmptyContent();
    messageKeepsGoodAttachmentsAndDropsBadOnes();
    mentionRolesAreDeduplicatedAndSkipBadIds();
    mentionsStopAtTheListBound();
    channelTypesSupportTextAsSereinDoes();
}
