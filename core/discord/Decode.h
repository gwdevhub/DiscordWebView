// Turns Discord's JSON into the models in Model.h. A required field that is missing or malformed makes the whole object missing, so a
// bad payload never becomes a half-filled model. An optional field or a list entry that can't be read is dropped, so one bad mention,
// recipient or reaction doesn't lose the message or conversation. Text and lists over their bounds are trimmed, and the embed is marked
// `limited`. Ported from the decoding rules in Serein's discord-protocol and model crates (ViceVerse-cz/Serein, MIT OR Apache-2.0).
#pragma once

#include <optional>

#include <nlohmann/json.hpp>

#include "Model.h"

namespace discord {

// A Discord ID, sent as a decimal string. Missing for anything that isn't one: an empty or over-long string, a non-digit, zero,
// or a value above 2^64 - 1.
std::optional<Snowflake> parseSnowflake(const nlohmann::json& value);

std::optional<User> decodeUser(const nlohmann::json& value);
std::optional<Channel> decodeChannel(const nlohmann::json& value);
// Missing when the value isn't a reaction with a valid emoji, a positive count, and a boolean "me" when present.
std::optional<Reaction> decodeReaction(const nlohmann::json& value);
// Missing only when the value isn't an object. Anything inside it that doesn't fit is trimmed or dropped, with `limited` set.
std::optional<Embed> decodeEmbed(const nlohmann::json& value);
std::optional<Message> decodeMessage(const nlohmann::json& value);

}  // namespace discord
