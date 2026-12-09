// A change to one message's reactions, from the gateway: someone reacted, or took a reaction away. Applied to a message's reaction list the
// same way the page applies it, so a cached message and a message on screen stay the same.
#pragma once

#include <nlohmann/json.hpp>

namespace reactions {

// Applies a change to a reaction list (an array of {emoji, emojiUrl, count, me}) and returns the new list. A change is {op, emoji,
// emojiUrl, me}: op is "add", "remove", "clear" (every reaction) or "clearEmoji" (one emoji). Emoji are matched by their picture when they
// have one, and by name otherwise.
nlohmann::json applyChange(const nlohmann::json& list, const nlohmann::json& change);

}  // namespace reactions
