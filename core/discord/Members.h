// The server's member list, as Discord's gateway sends it for a channel: groups (online, offline, and each hoisted role) with their rows
// of members. The list is built from SYNC, INSERT, UPDATE and DELETE operations on rows. A member's colour is that of its highest role
// that has one, as Discord colours names.
#pragma once

#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace discord::members {

struct Role {
    std::string name;
    int color = 0;
    int position = 0;
};
using Roles = std::map<std::string, Role>;

// The roles of a server, from its GUILD_CREATE or READY data.
Roles roles(const nlohmann::json& guild);

// The request that asks the gateway for rows start to end (inclusive) of a channel's member list. Sent as opcode 14.
nlohmann::json request(const std::string& guildId, const std::string& channelId, int start, int end);

class List {
public:
    // Applies one GUILD_MEMBER_LIST_UPDATE to this list. Discord names a list by its own id rather than by the channel, so the caller
    // decides which list an update belongs to. Returns false when the update carries no operations.
    bool apply(const nlohmann::json& update, const Roles& roles);

    // The groups and member rows in order, for the page. Each member names its group and carries its colour.
    nlohmann::json snapshot(const Roles& roles) const;

private:
    struct Row {
        bool group = false;
        std::string id;      // a group's id, or a member's user id
        std::string name;    // a member's display name
        std::string avatar;  // a member's avatar hash
        std::string groupId; // the group a member row sits in
        int count = 0;       // a group's member count
        int color = 0;       // a member's colour, 0 when it has none
    };
    std::vector<Row> rows_;
    // Each group's member count for the whole server, from the top-level "groups" of an update. Only the rows loaded so far are listed.
    std::map<std::string, int> totals_;

    static bool parseItem(const nlohmann::json& item, const std::string& group, const Roles& roles, Row& row);
};

}  // namespace discord::members
