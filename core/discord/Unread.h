// Unread state: which channels have messages the user hasn't read, and how many mentions wait in each. The state lives in the store, not in
// memory: READY, live messages and settings changes are written to it, and the page's snapshot is read back from it. Muted channels and
// servers are left out, as the web client leaves them out. Reading a channel here only changes what this program shows; sending the read
// position to Discord is the caller's job.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "Store.h"

namespace discord::unread {

// The store's record kinds this module keeps. Channels hold the fields the page lists and the permission check needs.
inline constexpr const char* kChannelKind = "channel";
inline constexpr const char* kPermissionKind = "perm";
inline constexpr const char* kReadKind = "read";
inline constexpr const char* kMuteKind = "mute";
// The parent of direct messages, which belong to no server.
inline constexpr const char* kDirectParent = "@dm";

class Tracker {
public:
    explicit Tracker(Store& store);

    // Takes the channels, permission inputs, read positions, mute settings and user from a READY payload. READY is the whole picture, so
    // what was stored about read positions and mutes is replaced.
    void loadReady(const nlohmann::json& ready);

    // Takes one server's mute settings, as sent when they change (USER_GUILD_SETTINGS_UPDATE). A null guild id is the direct messages.
    void applySettings(const nlohmann::json& settings);
    void replaceFromReady(const nlohmann::json& ready);

    // A channel was created or changed (CHANNEL_CREATE or CHANNEL_UPDATE). The guild is the channel's server, empty for a direct message.
    // Its newest message and read position are kept.
    void channelChanged(const nlohmann::json& channel, const std::string& guildId);

    // A channel was deleted (CHANNEL_DELETE), so it is no longer listed or tracked.
    void channelDeleted(const std::string& channel);

    // Applies a new message from the gateway. Your own messages don't make a channel unread.
    void messageCreated(const nlohmann::json& message);

    // The user has read the channel up to its newest message. Returns that message's id when the channel was unread, so the caller can
    // send the read position on; nothing when there was nothing new.
    std::optional<std::string> markRead(const std::string& channel);

    // The unread channels and servers, for the page, at the time given (seconds since the epoch, for timed mutes). A channel is listed
    // when it is unread or has mentions, and isn't muted. A server is listed when any of its unmuted channels is.
    nlohmann::json snapshot(std::int64_t now) const;

private:
    Store& store_;
};

// True when message id a is newer than b. Discord's ids are numbers, so the longer one is newer, then the larger one at equal length.
bool newer(const std::string& a, const std::string& b);

// Seconds since the epoch for a timestamp such as "2026-12-09T12:00:00.000000+00:00". Empty when it isn't one.
std::optional<std::int64_t> parseTimestamp(const std::string& text);

}  // namespace discord::unread
