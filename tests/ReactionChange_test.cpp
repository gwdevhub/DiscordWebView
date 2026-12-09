// Checks for applying reaction changes to a reaction list. Platform-neutral.
#include <cstdio>
#include <cstdlib>

#include <nlohmann/json.hpp>

#include "ReactionChange.h"

namespace {

using nlohmann::json;

int failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAILED: %s\n", what);
    }
}

const json kList = json::parse(R"([
    {"emoji":"👍","emojiUrl":"","count":2,"me":false},
    {"emoji":"pepe","emojiUrl":"https://cdn.discordapp.com/emojis/5.webp?size=48","count":1,"me":true}
])");

}  // namespace

int main() {
    using reactions::applyChange;

    json added = applyChange(kList, json{{"op", "add"}, {"emoji", "👍"}, {"emojiUrl", ""}, {"me", true}});
    expect(added[0]["count"] == 3 && added[0]["me"] == true, "adding a reaction the message has raises its count and marks the user's own");

    json other = applyChange(kList, json{{"op", "add"}, {"emoji", "👍"}, {"emojiUrl", ""}, {"me", false}});
    expect(other[0]["count"] == 3 && other[0]["me"] == false, "someone else's reaction doesn't mark the user's");

    json fresh = applyChange(kList, json{{"op", "add"}, {"emoji", "🎉"}, {"emojiUrl", ""}, {"me", true}});
    expect(fresh.size() == 3 && fresh[2]["emoji"] == "🎉" && fresh[2]["count"] == 1 && fresh[2]["me"] == true,
           "a new reaction starts with a count of one");

    json removed = applyChange(kList, json{{"op", "remove"}, {"emoji", "pepe"}, {"emojiUrl", "https://cdn.discordapp.com/emojis/5.webp?size=48"}, {"me", true}});
    expect(removed.size() == 1, "removing the last one takes the reaction off the message");

    json lowered = applyChange(kList, json{{"op", "remove"}, {"emoji", "👍"}, {"emojiUrl", ""}, {"me", false}});
    expect(lowered[0]["count"] == 1 && lowered[0]["me"] == false, "removing one of several lowers the count");

    json cleared = applyChange(kList, json{{"op", "clearEmoji"}, {"emoji", "👍"}, {"emojiUrl", ""}, {"me", false}});
    expect(cleared.size() == 1 && cleared[0]["emoji"] == "pepe", "clearing one emoji takes only that emoji");

    expect(applyChange(kList, json{{"op", "clear"}}).empty(), "clearing every reaction empties the list");

    // A custom emoji matches by its picture, not by its name.
    json byPicture = applyChange(kList, json{{"op", "add"}, {"emoji", "other name"}, {"emojiUrl", "https://cdn.discordapp.com/emojis/5.webp?size=48"}, {"me", false}});
    expect(byPicture.size() == 2 && byPicture[1]["count"] == 2, "a custom emoji is matched by its picture");

    expect(applyChange(kList, json{{"op", "remove"}, {"emoji", "🎉"}, {"emojiUrl", ""}, {"me", false}}) == kList,
           "removing a reaction that isn't there changes nothing");
    expect(applyChange(kList, json{{"op", "mystery"}}) == kList, "an unknown change changes nothing");
    expect(applyChange(json(nullptr), json{{"op", "add"}, {"emoji", "x"}, {"emojiUrl", ""}, {"me", false}}).size() == 1,
           "a missing list is treated as empty");

    if (failures == 0) std::printf("reaction change checks: all passed\n");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
