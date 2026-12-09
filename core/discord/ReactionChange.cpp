#include "ReactionChange.h"

namespace reactions {

using nlohmann::json;

namespace {

std::string keyOf(const json& reaction) {
    const std::string picture = reaction.is_object() && reaction.contains("emojiUrl") && reaction["emojiUrl"].is_string()
                                    ? reaction["emojiUrl"].get<std::string>()
                                    : std::string();
    if (!picture.empty()) return picture;
    return reaction.is_object() && reaction.contains("emoji") && reaction["emoji"].is_string() ? reaction["emoji"].get<std::string>() : std::string();
}

}  // namespace

json applyChange(const json& list, const json& change) {
    json reactions = list.is_array() ? list : json::array();
    if (!change.is_object() || !change.contains("op") || !change["op"].is_string()) return reactions;
    const std::string op = change["op"].get<std::string>();
    if (op == "clear") return json::array();

    const std::string key = keyOf(change);
    const bool me = change.contains("me") && change["me"].is_boolean() && change["me"].get<bool>();
    if (op == "clearEmoji") {
        json kept = json::array();
        for (const json& reaction : reactions) {
            if (keyOf(reaction) != key) kept.push_back(reaction);
        }
        return kept;
    }

    for (std::size_t i = 0; i < reactions.size(); ++i) {
        json& reaction = reactions[i];
        if (keyOf(reaction) != key) continue;
        const int count = reaction.contains("count") && reaction["count"].is_number_integer() ? reaction["count"].get<int>() : 0;
        if (op == "add") {
            reaction["count"] = count + 1;
            if (me) reaction["me"] = true;
            return reactions;
        }
        if (op == "remove") {
            if (count <= 1) {
                json kept = json::array();
                for (std::size_t j = 0; j < reactions.size(); ++j) {
                    if (j != i) kept.push_back(reactions[j]);
                }
                return kept;
            }
            reaction["count"] = count - 1;
            if (me) reaction["me"] = false;
            return reactions;
        }
        return reactions;
    }

    // Not on the message yet: an add starts it, and a removal of something not there changes nothing.
    if (op == "add") {
        reactions.push_back(json{{"emoji", change.value("emoji", std::string())},
                                 {"emojiUrl", change.value("emojiUrl", std::string())},
                                 {"count", 1},
                                 {"me", me}});
    }
    return reactions;
}

}  // namespace reactions
