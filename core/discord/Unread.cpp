#include "Unread.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <vector>

#include "Model.h"
#include "Permissions.h"

namespace discord::unread {

using nlohmann::json;

namespace {

std::string idOf(const json& object, const char* key) {
    if (!object.is_object()) return {};
    const auto found = object.find(key);
    return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

std::optional<Snowflake> parseId(const std::string& text) {
    if (text.empty() || text.size() > 20 || text.find_first_not_of("0123456789") != std::string::npos) return std::nullopt;
    const auto value = std::strtoull(text.c_str(), nullptr, 10);
    return value == 0 ? std::nullopt : std::optional<Snowflake>(value);
}

std::optional<Snowflake> snowflakeOf(const json& object, const char* key) {
    return parseId(idOf(object, key));
}

std::optional<std::uint64_t> bitsOf(const json& object, const char* key) {
    const std::string text = idOf(object, key);
    if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos) return std::nullopt;
    return std::strtoull(text.c_str(), nullptr, 10);
}

// Days from 1970-01-01 to the given civil date (proleptic Gregorian). From Howard Hinnant's date algorithms.
std::int64_t daysFromCivil(std::int64_t y, unsigned m, unsigned d) {
    y -= m <= 2 ? 1 : 0;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

bool isMutedNow(bool muted, const std::optional<std::int64_t>& until, std::int64_t now) {
    return muted && (!until || *until > now);
}

// A server's permission inputs, as the store keeps them: the owner, the roles, and the user's own membership.
json permissionRecord(const json& guild, const std::string& userId) {
    json record = json::object();
    record["owner"] = idOf(guild, "owner_id");
    if (guild.contains("roles") && guild["roles"].is_array()) {
        json roles = json::array();
        for (const json& role : guild["roles"]) roles.push_back(json{{"id", idOf(role, "id")}, {"permissions", idOf(role, "permissions")}});
        record["roles"] = roles;
    }
    if (guild.contains("members") && guild["members"].is_array()) {
        for (const json& member : guild["members"]) {
            if (!member.contains("user") || idOf(member["user"], "id") != userId) continue;
            json self = json::object();
            self["roles"] = member.contains("roles") && member["roles"].is_array() ? member["roles"] : json::array();
            self["timeout"] = idOf(member, "communication_disabled_until");
            record["member"] = self;
            break;
        }
    }
    return record;
}

// The permission data a stored record holds, as the permission calculation takes it. Parts that are missing stay missing.
Guild guildFromRecord(const json& record, const std::string& guildId) {
    Guild out;
    if (const auto id = parseId(guildId)) out.id = *id;
    if (const auto owner = snowflakeOf(record, "owner")) out.owner = *owner;
    if (record.contains("roles") && record["roles"].is_array()) {
        std::vector<Role> roles;
        bool complete = true;
        for (const json& role : record["roles"]) {
            const auto id = snowflakeOf(role, "id");
            const auto bits = bitsOf(role, "permissions");
            if (!id || !bits) {
                complete = false;
                break;
            }
            Role item;
            item.id = *id;
            item.bits = *bits;
            roles.push_back(item);
        }
        if (complete) out.roles = roles;
    }
    if (record.contains("member") && record["member"].is_object()) {
        const json& self = record["member"];
        Member member;
        bool complete = self.contains("roles") && self["roles"].is_array();
        if (complete) {
            for (const json& role : self["roles"]) {
                const auto id = role.is_string() ? parseId(role.get<std::string>()) : std::nullopt;
                if (!id) {
                    complete = false;
                    break;
                }
                member.roles.push_back(*id);
            }
        }
        if (complete) {
            const std::string timeout = idOf(self, "timeout");
            if (!timeout.empty()) member.timeoutUntil = parseTimestamp(timeout);
            out.member = member;
        }
    }
    return out;
}

// A channel's overwrites, as the store keeps them (as Discord sends them). A channel with none sends an empty list.
std::optional<std::vector<Overwrite>> overwritesFromRecord(const json& channel) {
    if (!channel.contains("overwrites")) return std::vector<Overwrite>{};
    if (!channel["overwrites"].is_array()) return std::nullopt;
    std::vector<Overwrite> out;
    for (const json& item : channel["overwrites"]) {
        const auto id = snowflakeOf(item, "id");
        const auto allow = bitsOf(item, "allow");
        const auto deny = bitsOf(item, "deny");
        if (!id || !allow || !deny || !item.contains("type") || !item["type"].is_number_integer()) return std::nullopt;
        Overwrite overwrite;
        overwrite.id = *id;
        overwrite.kind = static_cast<std::uint8_t>(item["type"].get<int>());
        overwrite.allow = *allow;
        overwrite.deny = *deny;
        out.push_back(overwrite);
    }
    return out;
}

// The overwrites as the store keeps them.
json overwritesRecord(const json& channel) {
    json list = json::array();
    if (channel.contains("permission_overwrites") && channel["permission_overwrites"].is_array()) {
        for (const json& item : channel["permission_overwrites"]) {
            list.push_back(json{{"id", idOf(item, "id")}, {"type", item.value("type", 0)}, {"allow", idOf(item, "allow")}, {"deny", idOf(item, "deny")}});
        }
    }
    return list;
}

// One mute setting, as the store keeps it: muted, and when the mute ends if it does.
json muteRecord(const json& settings) {
    json record = json{{"muted", settings.contains("muted") && settings["muted"].is_boolean() && settings["muted"].get<bool>()}, {"until", nullptr}};
    if (settings.contains("mute_config") && settings["mute_config"].is_object()) {
        const std::string end = idOf(settings["mute_config"], "end_time");
        if (const auto until = parseTimestamp(end)) record["until"] = *until;
    }
    return record;
}

// Whether a channel record is one the user reads: a text or announcement channel in a server, or a direct message.
bool tracked(const json& channel) {
    if (idOf(channel, "guild").empty()) return true;
    const int type = channel.value("type", -1);
    return type == channel_type::kGuildText || type == channel_type::kGuildAnnouncement;
}

// A channel is unread when its read position is behind its newest message, or when it has arrived since READY.
bool isUnread(const json& channel, const std::optional<json>& read) {
    const std::string latest = idOf(channel, "last");
    if (!read) return !latest.empty();
    const std::string last = idOf(*read, "last");
    if (read->value("arrived", false)) return true;
    if (latest.empty()) return false;
    return last.empty() || newer(latest, last);
}

// Stores the channel as the page lists it, plus what the tracker needs. `last` is its newest message, when Discord says.
void putChannel(Store& store, const json& channel, const std::string& guildId, std::int64_t position, const std::string& last) {
    const std::string id = idOf(channel, "id");
    if (id.empty()) return;
    json record = json{{"id", id}, {"guild", guildId}, {"type", channel.value("type", 0)}, {"name", idOf(channel, "name")},
                       {"position", position}, {"last", last}};
    record["overwrites"] = overwritesRecord(channel);
    store.put(kChannelKind, id, guildId.empty() ? kDirectParent : guildId, position, record);
}

}  // namespace

bool newer(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return a.size() > b.size();
    return a > b;
}

std::optional<std::int64_t> parseTimestamp(const std::string& text) {
    // The date and time come first, and any fraction is ignored. The offset at the end is "Z" or "+hh:mm" / "-hh:mm".
    int year = 0;
    unsigned month = 0;
    unsigned day = 0;
    unsigned hour = 0;
    unsigned minute = 0;
    unsigned second = 0;
    if (std::sscanf(text.c_str(), "%4d-%2u-%2uT%2u:%2u:%2u", &year, &month, &day, &hour, &minute, &second) != 6) return std::nullopt;
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 || minute > 59 || second > 60) return std::nullopt;

    std::int64_t offset = 0;
    const auto sign = text.find_last_of("+-");
    if (sign != std::string::npos && sign > 10) {
        int hours = 0;
        int minutes = 0;
        if (std::sscanf(text.c_str() + sign + 1, "%2d:%2d", &hours, &minutes) == 2) {
            offset = (text[sign] == '-' ? -1 : 1) * (hours * 3600 + minutes * 60);
        }
    }
    const std::int64_t utc = daysFromCivil(year, month, day) * 86400 + hour * 3600 + minute * 60 + second;
    return utc - offset;
}

Tracker::Tracker(Store& store) : store_(store) {}

void Tracker::loadReady(const json& ready) {
    if (!ready.is_object() || !store_.usable()) return;
    // READY writes a record for every channel and read state. Each write on its own waits for a disk sync, which took about three seconds
    // on the window's thread, so they are committed together.
    store_.batch([&] { replaceFromReady(ready); });
}

void Tracker::replaceFromReady(const json& ready) {
    const std::string userId = ready.contains("user") ? idOf(ready["user"], "id") : std::string();
    if (!userId.empty()) store_.setMeta("self", userId);

    // READY is the whole picture of servers, channels, read positions and mutes, so what was stored about them is replaced.
    store_.removeKind(kChannelKind);
    store_.removeKind(kPermissionKind);
    store_.removeKind(kReadKind);
    store_.removeKind(kMuteKind);

    if (ready.contains("guilds") && ready["guilds"].is_array()) {
        for (const json& guild : ready["guilds"]) {
            const std::string guildId = idOf(guild, "id");
            if (guildId.empty()) continue;
            store_.put(kPermissionKind, guildId, "", 0, permissionRecord(guild, userId));
            if (!guild.contains("channels") || !guild["channels"].is_array()) continue;
            for (const json& channel : guild["channels"]) {
                const std::int64_t position = channel.value("position", 0);
                putChannel(store_, channel, guildId, position, idOf(channel, "last_message_id"));
            }
        }
    }
    if (ready.contains("private_channels") && ready["private_channels"].is_array()) {
        for (const json& channel : ready["private_channels"]) {
            putChannel(store_, channel, std::string(), 0, idOf(channel, "last_message_id"));
        }
    }

    // A read position is the newest message the user has read, and the mentions waiting since then.
    const json* states = nullptr;
    if (ready.contains("read_state") && ready["read_state"].is_array()) {
        states = &ready["read_state"];
    } else if (ready.contains("read_state") && ready["read_state"].is_object() && ready["read_state"].contains("entries")) {
        states = &ready["read_state"]["entries"];
    }
    if (states && states->is_array()) {
        for (const json& state : *states) {
            const std::string id = idOf(state, "id");
            if (id.empty()) continue;
            const int mentions = state.contains("mention_count") && state["mention_count"].is_number_integer() ? state["mention_count"].get<int>() : 0;
            store_.put(kReadKind, id, "", 0, json{{"last", idOf(state, "last_message_id")}, {"mentions", mentions < 0 ? 0 : mentions}, {"arrived", false}});
        }
    }

    if (ready.contains("user_guild_settings") && ready["user_guild_settings"].is_array()) {
        for (const json& settings : ready["user_guild_settings"]) applySettings(settings);
    }
}

void Tracker::channelChanged(const json& channel, const std::string& guildId) {
    if (!channel.is_object() || !store_.usable()) return;
    const std::string id = idOf(channel, "id");
    if (id.empty()) return;
    const auto existing = store_.get(kChannelKind, id);
    const std::string last = existing ? idOf(*existing, "last") : std::string();
    putChannel(store_, channel, guildId, channel.value("position", 0), last);
}

void Tracker::channelDeleted(const std::string& channel) {
    if (!store_.usable()) return;
    store_.remove(kChannelKind, channel);
    store_.remove(kReadKind, channel);
}

void Tracker::applySettings(const json& settings) {
    if (!settings.is_object() || !store_.usable()) return;
    const std::string guildId = idOf(settings, "guild_id");
    if (!guildId.empty()) store_.put(kMuteKind, "g:" + guildId, "", 0, muteRecord(settings));
    if (settings.contains("channel_overrides") && settings["channel_overrides"].is_array()) {
        for (const json& override : settings["channel_overrides"]) {
            const std::string channel = idOf(override, "channel_id");
            if (!channel.empty()) store_.put(kMuteKind, "c:" + channel, "", 0, muteRecord(override));
        }
    }
}

void Tracker::messageCreated(const json& message) {
    if (!message.is_object() || !store_.usable()) return;
    const std::string channelId = idOf(message, "channel_id");
    const std::string id = idOf(message, "id");
    if (channelId.empty() || id.empty()) return;

    auto record = store_.get(kChannelKind, channelId);
    if (!record) {
        // A message from a channel the store doesn't know: a direct message is tracked; one in a server is not, as it isn't listed.
        if (message.contains("guild_id")) return;
        record = json{{"id", channelId}, {"guild", std::string()}, {"type", channel_type::kDirectMessage}, {"name", std::string()}, {"position", 0}, {"last", std::string()}, {"overwrites", json::array()}};
    }
    if (!tracked(*record)) return;

    std::string last = idOf(*record, "last");
    if (last.empty() || newer(id, last)) {
        (*record)["last"] = id;
        store_.put(kChannelKind, channelId, record->value("guild", std::string()).empty() ? kDirectParent : record->value("guild", std::string()),
                   record->value("position", 0), *record);
    }

    const std::string self = store_.meta("self").value_or(std::string());
    auto read = store_.get(kReadKind, channelId).value_or(json{{"last", std::string()}, {"mentions", 0}, {"arrived", false}});
    if (!self.empty() && idOf(message.contains("author") ? message["author"] : json(), "id") == self) {
        // Your own message means you've read to the end of the channel.
        read = json{{"last", id}, {"mentions", 0}, {"arrived", false}};
        store_.put(kReadKind, channelId, "", 0, read);
        return;
    }

    bool mentioned = message.contains("mention_everyone") && message["mention_everyone"].is_boolean() && message["mention_everyone"].get<bool>();
    if (message.contains("mentions") && message["mentions"].is_array()) {
        for (const json& user : message["mentions"]) {
            if (!self.empty() && idOf(user, "id") == self) mentioned = true;
        }
    }
    read["arrived"] = true;
    if (mentioned) read["mentions"] = read.value("mentions", 0) + 1;
    store_.put(kReadKind, channelId, "", 0, read);
}

std::optional<std::string> Tracker::markRead(const std::string& channel) {
    if (!store_.usable()) return std::nullopt;
    const auto record = store_.get(kChannelKind, channel);
    if (!record) return std::nullopt;
    const std::string latest = idOf(*record, "last");
    const auto read = store_.get(kReadKind, channel);
    const bool wasUnread = isUnread(*record, read) && !latest.empty();
    store_.put(kReadKind, channel, "", 0, json{{"last", latest}, {"mentions", 0}, {"arrived", false}});
    if (!wasUnread) return std::nullopt;
    return latest;
}

json Tracker::snapshot(std::int64_t now) const {
    json listed = json::array();
    std::map<std::string, std::pair<bool, int>> guilds;
    if (!store_.usable()) return json{{"channels", listed}, {"guilds", json::array()}};

    const json channels = store_.list(kChannelKind);
    for (const json& channel : channels) {
        if (!tracked(channel)) continue;
        const std::string id = idOf(channel, "id");
        const std::string guildId = idOf(channel, "guild");

        // A channel's own mute wins over its server's, in either direction.
        bool muted = false;
        if (const auto own = store_.get(kMuteKind, "c:" + id)) {
            muted = isMutedNow(own->value("muted", false), own->contains("until") && (*own)["until"].is_number() ? std::optional<std::int64_t>((*own)["until"].get<std::int64_t>()) : std::nullopt, now);
        } else if (!guildId.empty()) {
            if (const auto server = store_.get(kMuteKind, "g:" + guildId)) {
                muted = isMutedNow(server->value("muted", false), server->contains("until") && (*server)["until"].is_number() ? std::optional<std::int64_t>((*server)["until"].get<std::int64_t>()) : std::nullopt, now);
            }
        }
        if (muted) continue;

        // A channel the user can't view is left out. Unknown permissions count as visible.
        if (!guildId.empty()) {
            const auto permissions = store_.get(kPermissionKind, guildId);
            const auto user = parseId(store_.meta("self").value_or(std::string()));
            if (permissions && user) {
                const auto overwrites = overwritesFromRecord(channel);
                const auto bits = effectivePermissions(guildFromRecord(*permissions, guildId), *user, overwrites, now);
                if (bits && (*bits & permission::kViewChannel) == 0) continue;
            }
        }

        const auto read = store_.get(kReadKind, id);
        const bool unreadNow = isUnread(channel, read);
        const int count = read ? read->value("mentions", 0) : 0;
        if (!unreadNow && count == 0) continue;
        listed.push_back(json{{"id", id}, {"unread", unreadNow}, {"mentions", count}});

        if (!guildId.empty()) {
            auto& total = guilds[guildId];
            total.first = total.first || unreadNow;
            total.second += count;
        }
    }

    json servers = json::array();
    for (const auto& [id, total] : guilds) {
        servers.push_back(json{{"id", id}, {"unread", total.first}, {"mentions", total.second}});
    }
    return json{{"channels", listed}, {"guilds", servers}};
}

}  // namespace discord::unread
