// Unit tests for how Discord's replies are mapped to the page's shapes. Exits with 1 when a check fails, and prints each failure.
#include <cstdio>
#include <string>

#include "DiscordApi.h"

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
    using namespace discord;

    // Ids are digits only, and bounded in length.
    expect(isSnowflake("1234567890"), "a numeric id is accepted");
    expect(!isSnowflake(""), "an empty id is refused");
    expect(!isSnowflake("12/../x"), "an id with a path in it is refused");
    expect(!isSnowflake("12 34"), "an id with a space is refused");
    expect(!isSnowflake(std::string(26, '1')), "an over-long id is refused");

    // Status codes give a message the page can show.
    expect(errorForStatus(401).find("code") != std::string::npos, "an unauthorised reply asks for a new code");
    expect(errorForStatus(429).find("slow down") != std::string::npos, "a rate limit asks to wait");
    expect(errorForStatus(500).find("500") != std::string::npos, "other statuses show the number");

    // Servers keep only id and name.
    const Json guildList = guilds(Json::parse(R"([{"id":"1","name":"Alpha","icon":"x"},"junk",{"id":"2","name":"Beta"}])"));
    expect(guildList.size() == 2, "non-object entries are skipped");
    expect(guildList[0] == Json({{"id", "1"}, {"name", "Alpha"}, {"iconUrl", "https://cdn.discordapp.com/icons/1/x.webp?size=64"}}), "a server keeps only id, name and picture");

    // A response that isn't a list gives an empty list, not an error.
    expect(guilds(Json::parse(R"({"message":"nope"})")).empty(), "a non-list reply gives no servers");

    // Channels keep their parent as null when there is none.
    const Json channelList = channels(Json::parse(
        R"([{"id":"10","name":"general","type":0,"position":1,"parent_id":"20"},{"id":"20","name":"Text","type":4,"position":0}])"));
    expect(channelList[0]["parentId"] == "20", "a channel keeps its category id");
    expect(channelList[1]["parentId"].is_null(), "a category with no parent has a null parent");
    expect(channelList[0]["kind"] == 0 && channelList[1]["kind"] == 4, "channel kinds are kept");

    // Messages come oldest first, and the author uses the display name when there is one.
    const Json messageList = messages(Json::parse(R"([
        {"id":"2","content":"second","timestamp":"t2","edited_timestamp":"t3","author":{"username":"bob","global_name":"Bob B"}},
        {"id":"1","content":"first","timestamp":"t1","edited_timestamp":null,"author":{"username":"ann"}}
    ])"));
    expect(messageList.size() == 2 && messageList[0]["id"] == "1" && messageList[1]["id"] == "2", "messages are oldest first");
    expect(messageList[1]["authorName"] == "Bob B", "the display name is used when there is one");
    expect(messageList[0]["authorName"] == "ann", "the username is used when there is no display name");
    expect(messageList[1]["edited"] == true && messageList[0]["edited"] == false, "edited is set only when edited");
    expect(messageList[1]["authorId"] == "", "an author without an id has an empty id");
    const Json withId = messages(Json::parse(R"([{"id":"3","content":"x","author":{"id":"42","username":"me"}}])"));
    expect(withId[0]["authorId"] == "42", "the author's id is kept, so the page knows whose message it is");

    // Reactions keep the emoji name, count and whether the user reacted.
    const Json reacted = messages(Json::parse(
        R"([{"id":"3","content":"","author":{"username":"c"},"reactions":[{"emoji":{"name":"👍"},"count":4,"me":true}]}])"));
    expect(reacted[0]["reactions"].size() == 1 && reacted[0]["reactions"][0]["count"] == 4, "reactions keep their count");
    expect(reacted[0]["reactions"][0]["me"] == true, "reactions keep whether the user reacted");

    // Embeds keep only the parts the page draws, and at most ten of them.
    Json manyEmbeds = Json::array();
    for (int i = 0; i < 15; ++i) {
        manyEmbeds.push_back({{"title", "t"}, {"url", "https://example.com"}, {"image", {{"url", "https://example.com/i.png"}}}, {"hidden", "x"}});
    }
    const Json embedded = messages(Json::array({Json{{"id", "4"}, {"content", ""}, {"author", {{"username", "d"}}}, {"embeds", manyEmbeds}}}));
    expect(embedded[0]["embeds"].size() == 10, "at most ten embeds are kept");
    expect(embedded[0]["embeds"][0]["image"] == "https://example.com/i.png", "an embed image URL is kept");
    expect(!embedded[0]["embeds"][0].contains("hidden"), "other embed fields are dropped");

    // Direct and group conversations are kept, other channels are not, and a group with no name is named after its members.
    const Json dms = directMessages(Json::parse(R"([
        {"id":"1","type":1,"recipients":[{"username":"ann","global_name":"Ann A"}]},
        {"id":"2","type":0,"name":"general"},
        {"id":"3","type":3,"name":"","recipients":[{"username":"bob"},{"username":"cy"}]},
        {"id":"4","type":3,"name":"Trip planning","recipients":[]}
    ])"));
    expect(dms.size() == 3, "only direct and group conversations are kept");
    expect(dms[0]["name"] == "Ann A", "a direct message is named after the other person");
    expect(dms[1]["name"] == "bob, cy", "an unnamed group is named after its members");
    expect(dms[2]["name"] == "Trip planning", "a named group keeps its name");

    // The server list order comes from READY's folders. A single server has no folder id. Ids that aren't numbers are skipped.
    const Json layout = guildLayout(Json::parse(R"({"user_settings":{"guild_folders":[
        {"id":null,"name":null,"color":null,"guild_ids":["3"]},
        {"id":"77","name":"Games","color":12345,"guild_ids":["1","x","2"]},
        {"id":null,"guild_ids":[]}
    ]}})"));
    expect(layout.size() == 2, "folders with no servers are left out");
    expect(layout[0]["id"].is_null() && layout[0]["guildIds"] == Json::array({"3"}), "a single server is its own entry, in order");
    expect(layout[1]["id"] == "77" && layout[1]["name"] == "Games" && layout[1]["color"] == 12345,
           "a folder keeps its id, name and colour");
    expect(layout[1]["guildIds"] == Json::array({"1", "2"}), "a folder keeps its servers in order, skipping bad ids");
    expect(guildLayout(Json::parse(R"({"user_settings":{}})")).empty(), "no folders in the settings gives an empty layout");
    expect(guildLayout(Json::parse(R"({})")).empty(), "a READY with no settings gives an empty layout");

    // The signed-in user's name is the display name, or the username when there is none.
    expect(me(Json::parse(R"({"global_name":"Jon","username":"jon_r"})"))["name"] == "Jon", "the display name is used");
    expect(me(Json::parse(R"({"username":"jon_r"})"))["name"] == "jon_r", "the username is used when there is no display name");

    // Pictures come from Discord's image host, at 64 pixels. A missing or unsafe hash gets the default picture, or none.
    expect(guilds(Json::parse(R"([{"id":"7","name":"x","icon":"abc_1"}])"))[0]["iconUrl"] ==
               "https://cdn.discordapp.com/icons/7/abc_1.webp?size=64",
           "a server icon is its hashed picture at 64 pixels");
    expect(guilds(Json::parse(R"([{"id":"7","name":"x"}])"))[0]["iconUrl"] == "", "a server with no icon has no picture");
    expect(messages(Json::parse(R"([{"id":"9","content":"","author":{"id":"9","username":"z","avatar":"h1"}}])"))[0]["authorAvatarUrl"] ==
               "https://cdn.discordapp.com/avatars/9/h1.webp?size=64",
           "a user's picture is their avatar hash");
    expect(messages(Json::parse(R"([{"id":"9","content":"","author":{"id":"9","username":"z","avatar":"../x"}}])"))[0]["authorAvatarUrl"] ==
               "https://cdn.discordapp.com/embed/avatars/0.png",
           "an unsafe hash gets the default picture");
    expect(messages(Json::parse(R"([{"id":"9","content":"","author":{"id":"9","username":"z"}}])"))[0]["authorAvatarUrl"] ==
               "https://cdn.discordapp.com/embed/avatars/0.png",
           "a user with no picture gets the default one");
    // Attachments keep their picture size and only come from Discord's attachment host.
    const Json withFiles = messages(Json::parse(R"([{"id":"11","content":"","author":{"id":"9","username":"z"},
        "attachments":[{"url":"https://cdn.discordapp.com/attachments/1/2/a.png?ex=1","filename":"a.png","content_type":"image/png",
                        "size":2048,"width":640,"height":480},
                       {"url":"https://evil.example/x.png","filename":"x.png","content_type":"image/png","size":1,"width":1,"height":1}]}])"));
    expect(withFiles[0]["attachments"].size() == 1, "an attachment from another host is left out");
    expect(withFiles[0]["attachments"][0]["width"] == 640 && withFiles[0]["attachments"][0]["contentType"] == "image/png",
           "an attachment keeps its size and type");

    // Custom emoji have a picture by ID, and the reaction count and whether the user reacted are kept.
    const Json emojis = messages(Json::parse(R"([{"id":"12","content":"","author":{"id":"9","username":"z"},
        "reactions":[{"emoji":{"id":"555","name":"pepe","animated":true},"count":2,"me":false},
                     {"emoji":{"id":null,"name":"👍"},"count":1,"me":true},
                     {"emoji":{"id":"x/y","name":"bad"},"count":1,"me":false}]}])"));
    expect(emojis[0]["reactions"][0]["emojiUrl"] == "https://cdn.discordapp.com/emojis/555.gif?size=48", "an animated custom emoji is its gif");
    expect(emojis[0]["reactions"][1]["emojiUrl"] == "" && emojis[0]["reactions"][1]["emoji"] == "👍", "a unicode emoji has no picture");
    expect(emojis[0]["reactions"][2]["emojiUrl"] == "", "an emoji ID that isn't digits gets no picture");

    // Mentions carry the names to show, and a reply carries the original's author and a short snippet.
    const Json mentioned = messages(Json::parse(R"([{"id":"13","content":"hi <@5>","author":{"id":"9","username":"z"},
        "mentions":[{"id":"5","username":"ann","global_name":"Ann"}],
        "referenced_message":{"id":"4","content":"original","author":{"id":"8","username":"bob"}}}])"));
    expect(mentioned[0]["mentions"][0]["name"] == "Ann", "a mention shows the display name");
    expect(mentioned[0]["reply"]["authorName"] == "bob" && mentioned[0]["reply"]["content"] == "original", "a reply keeps its original");
    expect(messages(Json::parse(R"([{"id":"14","content":"","author":{"id":"9","username":"z"}}])"))[0]["reply"].is_null(),
           "a message that isn't a reply has no reply");

    // Stickers have a picture by ID; Lottie stickers are left out.
    const Json stickered = messages(Json::parse(R"([{"id":"15","content":"","author":{"id":"9","username":"z"},
        "sticker_items":[{"id":"70","name":"wave","format_type":1},{"id":"71","name":"anim","format_type":3}]}])"));
    expect(stickered[0]["stickers"].size() == 1 && stickered[0]["stickers"][0]["url"] == "https://cdn.discordapp.com/stickers/70.png?size=160",
           "a sticker is its picture, and a Lottie sticker is left out");

    // A reaction event becomes the change the page and the cache apply. Your own reaction is marked; someone else's is not.
    const Json own = reactionChange("MESSAGE_REACTION_ADD",
        Json::parse(R"({"channel_id":"11","message_id":"12","user_id":"99","emoji":{"id":null,"name":"👍"}})"), "99");
    expect(own["op"] == "add" && own["emoji"] == "👍" && own["me"] == true, "a reaction the user added is marked as theirs");
    const Json theirs = reactionChange("MESSAGE_REACTION_REMOVE",
        Json::parse(R"({"channel_id":"11","message_id":"12","user_id":"5","emoji":{"id":"555","name":"pepe"}})"), "99");
    expect(theirs["op"] == "remove" && theirs["me"] == false && theirs["emojiUrl"] == "https://cdn.discordapp.com/emojis/555.webp?size=48",
           "someone else's removal keeps its custom emoji's picture, and isn't marked as the user's");
    expect(reactionChange("MESSAGE_REACTION_REMOVE_ALL", Json::parse(R"({"channel_id":"11","message_id":"12"})"), "99")["op"] == "clear",
           "removing every reaction is a clear");
    expect(reactionChange("MESSAGE_REACTION_ADD", Json::parse(R"({"channel_id":"x","message_id":"12","emoji":{"name":"a"}})"), "99").is_null(),
           "a reaction with an unusable channel is refused");
    expect(reactionChange("MESSAGE_CREATE", Json::parse(R"({"channel_id":"11","message_id":"12"})"), "99").is_null(),
           "an event that isn't a reaction is not turned into a change");

    expect(directMessages(Json::parse(R"([{"id":"1","type":1,"recipients":[{"id":"5","username":"ann"}]}])"))[0]["iconUrl"] ==
               "https://cdn.discordapp.com/embed/avatars/0.png",
           "a direct message's picture is the other person's");
    expect(directMessages(Json::parse(R"([{"id":"3","type":3,"icon":"gi","recipients":[]}])"))[0]["iconUrl"] ==
               "https://cdn.discordapp.com/channel-icons/3/gi.webp?size=64",
           "a group's picture is its icon");
    expect(me(Json::parse(R"({"id":"42","username":"jon","avatar":"av"})"))["avatarUrl"] ==
               "https://cdn.discordapp.com/avatars/42/av.webp?size=64",
           "the signed-in user's picture is their avatar");

    // One huge reply is cut to the cap.
    Json huge = Json::array();
    for (int i = 0; i < 500; ++i) huge.push_back({{"id", std::to_string(i)}, {"name", "g"}});
    expect(guilds(huge).size() == 200, "a long list is cut to 200");

    // Message text: something other than whitespace, at most 2000 characters (not bytes).
    expect(validMessageText("hi"), "a short message is accepted");
    expect(!validMessageText(""), "an empty message is refused");
    expect(!validMessageText(" \t\n"), "a whitespace-only message is refused");
    expect(validMessageText(std::string(2000, 'a')), "a message of 2000 characters is accepted");
    expect(!validMessageText(std::string(2001, 'a')), "a message over 2000 characters is refused");
    std::string accented;
    for (int i = 0; i < 2000; ++i) accented += "\xc3\xa9";  // 2000 characters, 4000 bytes
    expect(validMessageText(accented), "2000 accented characters are accepted: the limit counts characters");

    // The body: content only, or with the reply reference.
    expect(Json::parse(newMessageBody("yo", "")) == Json({{"content", "yo"}}), "a plain message has only its content");
    expect(Json::parse(newMessageBody("yo", "55")) ==
               Json({{"content", "yo"}, {"message_reference", {{"message_id", "55"}}}}),
           "a reply refers to the message it answers");

    // Editing and deleting: the message's address, and the body of an edit.
    expect(messagePath("1", "2") == "/channels/1/messages/2", "a message is addressed by its channel and id");
    expect(Json::parse(editMessageBody("changed")) == Json({{"content", "changed"}}), "an edit's body is the new content only");

    // A reaction's address: the unicode emoji is percent-encoded, and the custom ones are refused.
    expect(reactionPath("1", "2", "\xf0\x9f\x91\x8d") == "/channels/1/messages/2/reactions/%F0%9F%91%8D/@me",
           "a thumbs-up is encoded in the reaction address");
    expect(reactionPath("1", "2", "a b") == "/channels/1/messages/2/reactions/a%20b/@me", "a space is encoded");
    expect(validReactionEmoji("\xf0\x9f\x91\x8d"), "a unicode emoji is accepted");
    expect(!validReactionEmoji(""), "an empty emoji is refused");
    expect(!validReactionEmoji(std::string(65, 'a')), "an over-long emoji is refused");

    // Active threads: the list inside the reply, each a channel with its parent.
    const Json activeThreads = Json::parse(R"({"threads":[{"id":"77","name":"night raid","type":11,"parent_id":"5"}],"members":[]})");
    const Json mappedThreads = threads(activeThreads);
    expect(mappedThreads.size() == 1 && mappedThreads[0]["id"] == "77" && mappedThreads[0]["kind"] == 11 &&
               mappedThreads[0]["parentId"] == "5",
           "an active thread is mapped as a channel with its parent");

    // Thread events: a new thread is added, a changed one replaces its entry, a deleted one leaves, and an archived one is not active.
    Json list = Json::array({Json{{"id", "1"}, {"name", "a"}}});
    list = upsertThread(list, Json{{"id", "2"}, {"name", "b"}});
    list = upsertThread(list, Json{{"id", "1"}, {"name", "a2"}});
    expect(list.size() == 2 && list[0]["name"] == "a2" && list[1]["id"] == "2", "a thread is added once, and a change replaces it in place");
    list = removeThread(list, "1");
    expect(list.size() == 1 && list[0]["id"] == "2", "a deleted thread leaves the list");
    expect(!threadArchived(Json{{"id", "3"}}), "a thread without archive data is active");
    expect(threadArchived(Json{{"id", "3"}, {"thread_metadata", {{"archived", true}}}}), "an archived thread is not active");
    expect(!threadArchived(Json{{"id", "3"}, {"thread_metadata", {{"archived", false}}}}), "an unarchived thread is active");

    // A message that started a thread carries the thread's summary; other messages carry none.
    const Json started = messages(Json::array({Json::parse(R"({"id":"9","channel_id":"1","content":"loot","author":{"id":"2","username":"a"},"timestamp":"2026-12-08T10:00:00Z","thread":{"id":"79","name":"loot talk","message_count":4}})")}));
    expect(started.size() == 1 && started[0]["thread"]["id"] == "79" && started[0]["thread"]["name"] == "loot talk" &&
               started[0]["thread"]["messageCount"] == 4,
           "a message that started a thread carries the thread's name and count");
    const Json plain = messages(Json::array({Json::parse(R"({"id":"10","channel_id":"1","content":"hi","author":{"id":"2","username":"a"},"timestamp":"2026-12-08T10:00:00Z"})")}));
    expect(plain.size() == 1 && plain[0]["thread"].is_null(), "a message without a thread has no thread");

    // Files with a message: the limits, the names and types that are safe to send, the payload, and the base64 of the file data.
    expect(validUpload(kMaxUploadFiles, kMaxUploadBytes), "a message may have the most files, at the most bytes");
    expect(!validUpload(kMaxUploadFiles + 1, 1), "more files than Discord takes are refused");
    expect(!validUpload(1, kMaxUploadBytes + 1), "more bytes than Discord takes are refused");
    expect(safeFileName("a b.png") == "a_b.png", "a space in a file name becomes an underscore");
    expect(safeFileName("../../evil name\".png").find_first_of("/\"; ") == std::string::npos, "path, quote and separator characters are removed from a file name");
    expect(safeFileName(".hidden") == "hidden", "a file name never starts with a dot");
    expect(safeFileName("") == "file", "an empty file name is given a name");
    expect(safeContentType("image/png") == "image/png", "a plain content type is kept");
    expect(safeContentType("text/plain; charset=x") == "application/octet-stream", "a content type with parameters is replaced");
    const Json payload = Json::parse(uploadPayload("hi", "55", {"a.png", "b.txt"}));
    expect(payload["content"] == "hi" && payload["message_reference"]["message_id"] == "55", "a reply with files refers to the message it answers");
    expect(payload["attachments"].size() == 2 && payload["attachments"][1]["id"] == 1 && payload["attachments"][1]["filename"] == "b.txt",
           "each file is listed by its index and name");
    expect(!Json::parse(uploadPayload("", "", {"a.png"})).contains("message_reference"), "a message without a reply has no reference");
    std::string decoded;
    expect(decodeBase64("aGVsbG8=", decoded) && decoded == "hello", "base64 with one padding character decodes");
    expect(decodeBase64("YQ==", decoded) && decoded == "a", "base64 with two padding characters decodes");
    expect(decodeBase64("/wA=", decoded) && decoded == std::string("\xff\x00", 2), "binary bytes decode unchanged");
    expect(!decodeBase64("aGVsbG8", decoded), "base64 without its padding is refused");
    expect(!decodeBase64("a!bc", decoded), "a character outside base64 is refused");
    expect(!decodeBase64("Y===", decoded), "padding in the wrong place is refused");
    expect(!decodeBase64("aGk= ", decoded), "whitespace is refused");

    // Previews: only attachment links are read, and only text is shown, with a character cut at the limit left out.
    expect(isAttachmentUrl("https://cdn.discordapp.com/attachments/1/2/a.txt"), "an attachment link is accepted");
    expect(!isAttachmentUrl("https://example.com/attachments/1/2/a.txt"), "a link to another site is refused");
    expect(!isAttachmentUrl("https://cdn.discordapp.com/avatars/1/a.png"), "a link outside the attachments path is refused");
    expect(isTextBytes("plain text\n"), "plain text is text");
    expect(isTextBytes("caf\xc3\xa9 \xe2\x82\xac \xf0\x9f\x98\x80"), "accented letters, euro signs and emoji are text");
    expect(!isTextBytes(std::string("a\0b", 3)), "a NUL byte means the file isn't text");
    expect(!isTextBytes("\xff\xfe"), "bytes that aren't UTF-8 aren't text");
    expect(!isTextBytes("ok \xe2\x82"), "a character cut short is not text as it stands");
    expect(completeCharacters("ab\xe2\x82") == "ab", "a character cut short at the end is left out");
    expect(completeCharacters("ab\xc3\xa9") == "ab\xc3\xa9", "a whole character at the end is kept");
    expect(completeCharacters("") == "", "an empty file stays empty");

    if (failures == 0) {
        std::printf("discord api tests: all checks passed\n");
        return 0;
    }
    std::printf("discord api tests: %d failed\n", failures);
    return 1;
}
