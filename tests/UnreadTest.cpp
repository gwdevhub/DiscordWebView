// Unread state checks: read positions from READY, live messages, your own messages, mentions, mute settings, and reading a channel.
// Platform-neutral.
#include <string>

#include <nlohmann/json.hpp>

#include "Check.h"
#include "Store.h"
#include "Unread.h"

namespace {

using discord::unread::Tracker;
using nlohmann::json;

// A fixed "now" for the checks: 2026-09-20, before the timed mutes that end in December and after the ones that ended in January.
constexpr std::int64_t kNow = 1790000000;

// Finds the entry for an id in a snapshot list, or null when it is not listed.
json entry(const json& list, const std::string& id) {
    for (const json& item : list) {
        if (item["id"] == id) return item;
    }
    return nullptr;
}

json readyPayload() {
    return json::parse(R"({
        "user": {"id": "99"},
        "guilds": [{"id": "5", "channels": [
            {"id": "10", "type": 0, "last_message_id": "300"},
            {"id": "11", "type": 0, "last_message_id": "200"},
            {"id": "12", "type": 0}
        ]}],
        "private_channels": [{"id": "20", "last_message_id": "400"}],
        "read_state": [
            {"id": "10", "last_message_id": "250", "mention_count": 2},
            {"id": "11", "last_message_id": "200", "mention_count": 0},
            {"id": "20", "last_message_id": "100", "mention_count": 0}
        ],
        "user_guild_settings": []
    })");
}

void newerCompareByLengthThenValue() {
    CHECK(discord::unread::newer("1000", "999"));
    CHECK(!discord::unread::newer("999", "1000"));
    CHECK(discord::unread::newer("200", "199"));
    CHECK(!discord::unread::newer("200", "200"));
}

void timestampsParseWithOffsets() {
    CHECK(discord::unread::parseTimestamp("1970-01-02T00:00:00Z") == std::optional<std::int64_t>(86400));
    CHECK(discord::unread::parseTimestamp("1970-01-01T01:00:00+01:00") == std::optional<std::int64_t>(0));
    CHECK(discord::unread::parseTimestamp("1970-01-01T00:00:01.123456+00:00") == std::optional<std::int64_t>(1));
    CHECK(!discord::unread::parseTimestamp("not a time").has_value());
    CHECK(!discord::unread::parseTimestamp("2026-13-01T00:00:00Z").has_value());
}

void readAheadOfPositionIsUnreadAndMentionsCount() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    tracker.loadReady(readyPayload());
    const json snap = tracker.snapshot(kNow);
    const json ten = entry(snap["channels"], "10");
    CHECK(ten.is_object() && ten["unread"] == true && ten["mentions"] == 2);
    // Channel 11 is read to its newest message, so it isn't listed.
    CHECK(entry(snap["channels"], "11").is_null());
    // A direct message read further back is unread, but it belongs to no server.
    CHECK(entry(snap["channels"], "20")["unread"] == true);
}

void serverIsUnreadWhenAnyChannelIs() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    tracker.loadReady(readyPayload());
    const json server = entry(tracker.snapshot(kNow)["guilds"], "5");
    CHECK(server.is_object() && server["unread"] == true && server["mentions"] == 2);
    CHECK(entry(tracker.snapshot(kNow)["guilds"], "").is_null());
}

void channelWithoutReadPositionIsRead() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    tracker.loadReady(readyPayload());
    CHECK(entry(tracker.snapshot(kNow)["channels"], "12").is_null());
}

void liveMessageMakesChannelUnreadAndMentionsCount() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    tracker.loadReady(readyPayload());
    tracker.messageCreated(json::parse(R"({"id":"500","channel_id":"11","author":{"id":"7"},"mentions":[{"id":"99"}]})"));
    const json channel = entry(tracker.snapshot(kNow)["channels"], "11");
    CHECK(channel.is_object() && channel["unread"] == true && channel["mentions"] == 1);
}

void ownMessageIsNotUnread() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    tracker.loadReady(readyPayload());
    tracker.messageCreated(json::parse(R"({"id":"500","channel_id":"11","author":{"id":"99"}})"));
    CHECK(entry(tracker.snapshot(kNow)["channels"], "11").is_null());
}

void markReadClearsChannelAndReportsWhatToSend() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    tracker.loadReady(readyPayload());
    tracker.messageCreated(json::parse(R"({"id":"500","channel_id":"10","author":{"id":"7"},"mentions":[{"id":"99"}]})"));
    CHECK(tracker.markRead("10") == std::optional<std::string>("500"));
    CHECK(!tracker.markRead("10").has_value());
    CHECK(entry(tracker.snapshot(kNow)["channels"], "10").is_null());
    CHECK(entry(tracker.snapshot(kNow)["guilds"], "5").is_null());
}

void readStateAsObjectWithEntriesIsRead() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    json ready = readyPayload();
    ready["read_state"] = json{{"entries", ready["read_state"]}};
    tracker.loadReady(ready);
    CHECK(entry(tracker.snapshot(kNow)["channels"], "10")["mentions"] == 2);
}

void mutedServerIsLeftOut() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    json ready = readyPayload();
    ready["user_guild_settings"] = json::array({json{{"guild_id", "5"}, {"muted", true}, {"mute_config", nullptr}, {"channel_overrides", json::array()}}});
    tracker.loadReady(ready);
    const json snap = tracker.snapshot(kNow);
    CHECK(entry(snap["channels"], "10").is_null());
    CHECK(entry(snap["guilds"], "5").is_null());
    // Direct messages aren't part of the server, so they still show.
    CHECK(entry(snap["channels"], "20").is_object());
}

void channelOverrideShowsAChannelInAMutedServer() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    json ready = readyPayload();
    ready["user_guild_settings"] = json::array({json{{"guild_id", "5"}, {"muted", true}, {"mute_config", nullptr},
                                                    {"channel_overrides", json::array({json{{"channel_id", "10"}, {"muted", false}}})}}});
    tracker.loadReady(ready);
    const json snap = tracker.snapshot(kNow);
    CHECK(entry(snap["channels"], "10").is_object());
    CHECK(entry(snap["channels"], "11").is_null());
    CHECK(entry(snap["guilds"], "5").is_object());
}

void mutedChannelInAnOpenServerIsLeftOut() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    json ready = readyPayload();
    ready["user_guild_settings"] = json::array({json{{"guild_id", "5"}, {"muted", false}, {"mute_config", nullptr},
                                                    {"channel_overrides", json::array({json{{"channel_id", "10"}, {"muted", true}}})}}});
    tracker.loadReady(ready);
    const json snap = tracker.snapshot(kNow);
    CHECK(entry(snap["channels"], "10").is_null());
    CHECK(entry(snap["guilds"], "5").is_null());
}

void timedMuteEndsWhenItsTimeHasPassed() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    json ready = readyPayload();
    ready["user_guild_settings"] = json::array({json{{"guild_id", "5"}, {"muted", true},
                                                    {"mute_config", json{{"end_time", "2026-01-01T00:00:00+00:00"}}},
                                                    {"channel_overrides", json::array()}}});
    tracker.loadReady(ready);
    CHECK(entry(tracker.snapshot(kNow)["guilds"], "5").is_object());
}

void timedMuteStillRunningKeepsItsServerOut() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    json ready = readyPayload();
    ready["user_guild_settings"] = json::array({json{{"guild_id", "5"}, {"muted", true},
                                                    {"mute_config", json{{"end_time", "2026-12-09T00:00:00+00:00"}}},
                                                    {"channel_overrides", json::array()}}});
    tracker.loadReady(ready);
    CHECK(entry(tracker.snapshot(kNow)["guilds"], "5").is_null());
}

void channelChangesFollowTheGateway() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    tracker.loadReady(readyPayload());
    // A channel created after READY is listed once a message arrives in it, and a deleted one goes.
    tracker.channelChanged(json{{"id", "40"}, {"type", 0}, {"name", "new"}, {"position", 9}}, "5");
    tracker.messageCreated(json::parse(R"({"id":"960","channel_id":"40","guild_id":"5","author":{"id":"7"}})"));
    CHECK(entry(tracker.snapshot(kNow)["channels"], "40").is_object());
    tracker.channelDeleted("40");
    CHECK(entry(tracker.snapshot(kNow)["channels"], "40").is_null());
    // A change to a channel keeps its newest message, so it is still unread after the change.
    tracker.messageCreated(json::parse(R"({"id":"961","channel_id":"10","guild_id":"5","author":{"id":"7"}})"));
    tracker.channelChanged(json{{"id", "10"}, {"type", 0}, {"name", "renamed"}, {"position", 1}}, "5");
    CHECK(entry(tracker.snapshot(kNow)["channels"], "10").is_object());
}

void changedSettingsApplyAtOnce() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    tracker.loadReady(readyPayload());
    CHECK(entry(tracker.snapshot(kNow)["guilds"], "5").is_object());
    tracker.applySettings(json{{"guild_id", "5"}, {"muted", true}, {"mute_config", nullptr}, {"channel_overrides", json::array()}});
    CHECK(entry(tracker.snapshot(kNow)["guilds"], "5").is_null());
}

void voiceAndCategoryChannelsAreNotTracked() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    json ready = readyPayload();
    ready["guilds"] = json::parse(R"([{"id": "5", "channels": [
        {"id": "30", "type": 2, "last_message_id": "900"},
        {"id": "31", "type": 4, "last_message_id": "900"},
        {"id": "32", "type": 5, "last_message_id": "900"}
    ]}])");
    ready["read_state"] = json::array({json{{"id", "30"}, {"last_message_id", "100"}, {"mention_count", 0}},
                                       json{{"id", "31"}, {"last_message_id", "100"}, {"mention_count", 0}},
                                       json{{"id", "32"}, {"last_message_id", "100"}, {"mention_count", 0}}});
    tracker.loadReady(ready);
    const json snap = tracker.snapshot(kNow);
    CHECK(entry(snap["channels"], "30").is_null());
    CHECK(entry(snap["channels"], "31").is_null());
    // An announcement channel is a text channel, so it is tracked.
    CHECK(entry(snap["channels"], "32").is_object());
    // A message in a voice channel is not tracked either.
    tracker.messageCreated(json::parse(R"({"id":"950","channel_id":"30","guild_id":"5","author":{"id":"7"}})"));
    CHECK(entry(tracker.snapshot(kNow)["channels"], "30").is_null());
}

// A server whose @everyone role can't view channel 10, with the user holding no roles.
json hiddenChannelReady(const std::string& owner) {
    json ready = readyPayload();
    ready["guilds"] = json::parse(R"([{"id": "5", "owner_id": "77",
        "roles": [{"id": "5", "permissions": "1088"}],
        "members": [{"user": {"id": "99"}, "roles": []}],
        "channels": [
            {"id": "10", "type": 0, "last_message_id": "300", "permission_overwrites": [{"id": "5", "type": 0, "allow": "0", "deny": "1024"}]},
            {"id": "11", "type": 0, "last_message_id": "200", "permission_overwrites": []}
        ]}])");
    ready["guilds"][0]["owner_id"] = owner;
    ready["read_state"] = json::array({json{{"id", "10"}, {"last_message_id", "250"}, {"mention_count", 2}},
                                       json{{"id", "11"}, {"last_message_id", "100"}, {"mention_count", 0}}});
    return ready;
}

void channelUserCannotViewIsLeftOut() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    tracker.loadReady(hiddenChannelReady("77"));
    const json snap = tracker.snapshot(kNow);
    CHECK(entry(snap["channels"], "10").is_null());
    CHECK(entry(snap["channels"], "11").is_object());
    CHECK(entry(snap["guilds"], "5").is_object());
}

void ownerSeesEveryChannel() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    tracker.loadReady(hiddenChannelReady("99"));
    CHECK(entry(tracker.snapshot(kNow)["channels"], "10").is_object());
}

void missingPermissionDataKeepsChannelVisible() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    json ready = hiddenChannelReady("77");
    ready["guilds"][0].erase("members");
    tracker.loadReady(ready);
    CHECK(entry(tracker.snapshot(kNow)["channels"], "10").is_object());
}

void mutedDirectMessageIsLeftOut() {
    discord::Store store(":memory:");
    Tracker tracker(store);
    tracker.loadReady(readyPayload());
    tracker.applySettings(json{{"guild_id", nullptr}, {"muted", false}, {"mute_config", nullptr},
                               {"channel_overrides", json::array({json{{"channel_id", "20"}, {"muted", true}}})}});
    CHECK(entry(tracker.snapshot(kNow)["channels"], "20").is_null());
}

}  // namespace

void runUnreadTests() {
    newerCompareByLengthThenValue();
    timestampsParseWithOffsets();
    readAheadOfPositionIsUnreadAndMentionsCount();
    serverIsUnreadWhenAnyChannelIs();
    channelWithoutReadPositionIsRead();
    liveMessageMakesChannelUnreadAndMentionsCount();
    ownMessageIsNotUnread();
    markReadClearsChannelAndReportsWhatToSend();
    readStateAsObjectWithEntriesIsRead();
    mutedServerIsLeftOut();
    channelOverrideShowsAChannelInAMutedServer();
    mutedChannelInAnOpenServerIsLeftOut();
    timedMuteEndsWhenItsTimeHasPassed();
    timedMuteStillRunningKeepsItsServerOut();
    channelChangesFollowTheGateway();
    changedSettingsApplyAtOnce();
    mutedDirectMessageIsLeftOut();
    voiceAndCategoryChannelsAreNotTracked();
    channelUserCannotViewIsLeftOut();
    ownerSeesEveryChannel();
    missingPermissionDataKeepsChannelVisible();
}
