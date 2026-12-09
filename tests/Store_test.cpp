// Checks for the local store: messages and their windows, the completeness rule, records, settings, and the schema. Uses a file in the
// temporary folder, which is removed at the end, so the checks cover the database as it's kept on disk.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "Store.h"

namespace {

using nlohmann::json;
using discord::Store;

int failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAILED: %s\n", what);
    }
}

json message(int id, const std::string& content = "text") {
    return json{{"id", std::to_string(id)}, {"content", content}, {"reactions", json::array()}};
}

json range(int first, int last) {
    json list = json::array();
    for (int id = first; id <= last; ++id) list.push_back(message(id));
    return list;
}

std::string idsOf(const json& list) {
    std::string out;
    for (const json& item : list) out += item["id"].get<std::string>() + " ";
    return out;
}

}  // namespace

int main() {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "dw_store_test.sqlite";
    std::filesystem::remove(file);
    std::filesystem::remove(file.string() + "-wal");
    std::filesystem::remove(file.string() + "-shm");

    {
        Store store(file.string());
        expect(store.usable(), "the store opens in a new file");
        expect(store.load("c").empty(), "a new store holds no messages");

        // Messages: fetched pages, completeness, and the gap rule.
        store.storeLatest("c", range(100, 104));
        expect(idsOf(store.load("c")) == "100 101 102 103 104 ", "a fetched page is kept oldest first");
        expect(store.complete("c"), "a fetched newest page marks the channel complete");
        store.storeLatest("c", range(103, 107));
        expect(idsOf(store.load("c")) == "100 101 102 103 104 105 106 107 ", "a newer page replaces what it covers and keeps the rest");
        store.storeLatest("c", json::array({message(103), message(105), message(106), message(107)}));
        expect(idsOf(store.load("c")) == "100 101 102 103 105 106 107 ", "a message missing from a covered page is removed");
        store.storeLatest("c", range(200, 202));
        expect(idsOf(store.load("c")) == "200 201 202 ", "a page after a gap empties the channel, so there is no hole in it");
        store.storeLatest("c", range(202, 204));
        expect(idsOf(store.load("c")) == "200 201 202 203 204 ", "a page that overlaps the store joins it");

        store.appendLive("c", message(205));
        expect(idsOf(store.load("c")) == "200 201 202 203 204 205 ", "a new message joins a complete channel");
        store.markAllIncomplete();
        expect(!store.complete("c"), "after a reconnect no channel is complete");
        store.appendLive("c", message(206));
        expect(idsOf(store.load("c")) == "200 201 202 203 204 205 ", "a new message doesn't join a channel that may have missed events");
        store.storeOlder("c", range(150, 152));
        expect(idsOf(store.load("c")) == "150 151 152 200 201 202 203 204 205 ", "an older page is kept in order");

        store.updateExisting("c", message(201, "edited"));
        store.updateExisting("c", message(999, "not stored"));
        const json edited = store.load("c");
        expect(edited[4]["content"] == "edited" && edited.size() == 9, "an edit changes a stored message, and doesn't add one");
        store.removeMessage("c", "150");
        expect(idsOf(store.load("c")) == "151 152 200 201 202 203 204 205 ", "a deleted message is removed");

        store.applyReaction("c", "201", json{{"op", "add"}, {"emoji", "👍"}, {"emojiUrl", ""}, {"me", true}});
        store.applyReaction("c", "201", json{{"op", "add"}, {"emoji", "👍"}, {"emojiUrl", ""}, {"me", false}});
        const json reacted = store.load("c");
        expect(reacted[3]["id"] == "201" && reacted[3]["reactions"][0]["count"] == 2 && reacted[3]["reactions"][0]["me"] == true,
               "reactions are kept on the stored message");

        // Windows: the messages before a point, and after one.
        store.storeLatest("w", range(1, 100));
        expect(idsOf(store.before("w", "", 3)) == "98 99 100 ", "the newest messages come back oldest first");
        expect(idsOf(store.before("w", "50", 3)) == "47 48 49 ", "the messages before a point come back oldest first");
        expect(idsOf(store.before("w", "2", 5)) == "1 ", "a window before the first message is short");
        expect(idsOf(store.after("w", "50", 3)) == "51 52 53 ", "the messages after a point come back oldest first");
        expect(idsOf(store.after("w", "100", 3)).empty(), "nothing comes after the newest message");
        expect(store.newest("w") == std::optional<std::string>("100"), "the newest stored message is found");
        expect(!store.newest("nothing").has_value(), "a channel with no messages has no newest message");
        expect(store.before("w", "x1", 3).empty(), "a window with an id that isn't a number is empty");

        // Records: put, get, list by parent, remove.
        expect(store.put("guild", "1", "", 2, json{{"name", "Two"}}) && store.put("guild", "2", "", 1, json{{"name", "One"}}),
               "records are stored");
        expect(store.get("guild", "1").value_or(json())["name"] == "Two", "a record is read back");
        expect(!store.get("guild", "9").has_value(), "a missing record is not found");
        const json guilds = store.list("guild");
        expect(guilds.size() == 2 && guilds[0]["name"] == "One" && guilds[1]["name"] == "Two", "a list is ordered by sort key within its parent");
        store.put("channel", "10", "1", 0, json{{"name", "general"}});
        store.put("channel", "11", "2", 0, json{{"name", "other"}});
        expect(store.list("channel", "1").size() == 1 && store.list("channel", "1")[0]["name"] == "general", "a list holds one parent's records");
        store.remove("guild", "1");
        expect(store.list("guild").size() == 1, "a removed record is gone");
        store.removeKind("channel");
        expect(store.list("channel").empty(), "a whole kind can be removed");

        // Settings.
        store.setMeta("self", "99");
        expect(store.meta("self") == std::optional<std::string>("99"), "a setting is kept");
        expect(!store.meta("missing").has_value(), "a missing setting is not found");

        store.clear();
        expect(store.load("c").empty() && store.list("guild").empty() && !store.meta("self").has_value(), "clear removes everything");
        expect(store.usable(), "clear leaves the store usable");
    }

    // The data is still there after the store is closed and opened again.
    {
        Store first(file.string());
        first.storeLatest("p", range(1, 3));
        first.put("guild", "7", "", 0, json{{"name", "kept"}});
        first.setMeta("self", "42");
    }
    {
        Store again(file.string());
        expect(idsOf(again.load("p")) == "1 2 3 ", "messages survive a restart");
        expect(again.get("guild", "7").value_or(json())["name"] == "kept", "records survive a restart");
        expect(again.meta("self") == std::optional<std::string>("42"), "settings survive a restart");
    }

    // Messages past the limit are dropped, oldest first.
    {
        Store limited(file.string(), 5);
        limited.storeLatest("big", range(1, 4));
        limited.storeLatest("big", range(3, 9));
        expect(idsOf(limited.load("big")) == "5 6 7 8 9 ", "the store keeps only the newest messages up to its limit");
        expect(limited.count("big") == 5, "the count is at the limit");
    }

    // A database from the first layout kept messages without their author's id. They are dropped on open, and their channel is fetched again.
    {
        Store old(file.string());
        old.storeLatest("7", json::array({message(1), message(2)}));
        expect(old.complete("7"), "a channel with stored messages is complete before the upgrade");
        old.setMeta("schema", "1");
    }
    {
        Store upgraded(file.string());
        expect(upgraded.usable(), "a database from the first layout is opened");
        expect(upgraded.load("7").empty(), "messages from the first layout are dropped");
        expect(!upgraded.complete("7"), "a channel from the first layout is fetched again");
        expect(upgraded.meta("schema") == std::optional<std::string>("2"), "the database is marked as the current layout");
    }

    // A file written by a newer layout is refused, rather than read wrongly.
    {
        Store newer(file.string());
        newer.setMeta("schema", "99");
    }
    {
        Store refused(file.string());
        expect(!refused.usable(), "a database from a newer layout is not used");
    }

    // Search: the text of a message, ignoring ASCII case, in every channel or in one, newest first; authors and other fields don't match.
    {
        Store searched(":memory:");
        searched.storeLatest("1", json::array({json{{"id", "10"}, {"content", "Hello, World"}, {"authorName", "Ada"}},
                                               json{{"id", "11"}, {"content", "say \"quoted\" and 100% sure_ok"}, {"authorName", "Bob"}},
                                               json{{"id", "12"}, {"content", "nothing here"}, {"authorName", "World"}}}));
        searched.storeLatest("2", json::array({json{{"id", "20"}, {"content", "hello again"}, {"authorName", "Cy"}}}));

        expect(idsOf(searched.search("hello", "", 50)) == "20 10 ", "search finds matches in every channel, newest first, ignoring case");
        expect(searched.search("hello", "", 50)[0]["channelId"] == "2", "each result names its channel");
        expect(idsOf(searched.search("world", "", 50)) == "10 ", "an author's name is not a match");
        expect(idsOf(searched.search("hello", "1", 50)) == "10 ", "a search can be limited to one channel");
        expect(idsOf(searched.search("\"quoted\"", "", 50)) == "11 ", "quotes in the text are matched as written");
        expect(idsOf(searched.search("100%", "", 50)) == "11 ", "a percent sign is matched literally");
        expect(idsOf(searched.search("sure_ok", "", 50)) == "11 ", "an underscore is matched literally");
        expect(searched.search("sure-ok", "", 50).empty(), "an underscore doesn't match another character");
        expect(searched.search("", "", 50).empty(), "an empty search finds nothing");
        expect(searched.search("hello", "", 1).size() == 1, "a search stops at its limit");
    }

    std::filesystem::remove(file);
    std::filesystem::remove(file.string() + "-wal");
    std::filesystem::remove(file.string() + "-shm");
    if (failures == 0) std::printf("store checks: all passed\n");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
