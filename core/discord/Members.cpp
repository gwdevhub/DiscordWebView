#include "Members.h"

#include <algorithm>
#include <cstddef>
#include <map>

namespace discord::members {

namespace {

std::string text(const nlohmann::json& object, const char* key) {
    if (!object.is_object()) return {};
    const auto found = object.find(key);
    return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

// A member's colour: the colour of its highest-positioned role that has one.
int colourOf(const nlohmann::json& roleIds, const Roles& roles) {
    int colour = 0;
    int best = -1;
    if (!roleIds.is_array()) return 0;
    for (const nlohmann::json& id : roleIds) {
        if (!id.is_string()) continue;
        const auto found = roles.find(id.get<std::string>());
        if (found == roles.end() || found->second.color == 0) continue;
        if (found->second.position > best) {
            best = found->second.position;
            colour = found->second.color;
        }
    }
    return colour;
}

}  // namespace

Roles roles(const nlohmann::json& guild) {
    Roles out;
    if (!guild.is_object() || !guild.contains("roles") || !guild["roles"].is_array()) return out;
    for (const nlohmann::json& role : guild["roles"]) {
        const std::string id = text(role, "id");
        if (id.empty()) continue;
        Role entry;
        entry.name = text(role, "name");
        entry.color = role.value("color", 0);
        entry.position = role.value("position", 0);
        out[id] = entry;
    }
    return out;
}

nlohmann::json request(const std::string& guildId, const std::string& channelId, int start, int end) {
    return nlohmann::json{{"op", 14},
                          {"d", nlohmann::json{{"guild_id", guildId},
                                                {"typing", true},
                                                {"threads", true},
                                                {"activities", true},
                                                {"members", nlohmann::json::array()},
                                                {"channels", nlohmann::json{{channelId, nlohmann::json::array({nlohmann::json::array({start, end})})}}}}}};
}

// Reads one row. A group carries its id and count; a member carries its user, its display name (nickname first), its colour and the
// group it sits in.
bool List::parseItem(const nlohmann::json& item, const std::string& group, const Roles& roles, Row& row) {
    if (item.contains("group") && item["group"].is_object()) {
        row = Row{};
        row.group = true;
        row.id = text(item["group"], "id");
        row.count = item["group"].value("count", 0);
        return !row.id.empty();
    }
    if (!item.contains("member") || !item["member"].is_object()) return false;
    const nlohmann::json& member = item["member"];
    const nlohmann::json& user = member.contains("user") ? member["user"] : nlohmann::json();
    row = Row{};
    row.id = text(user, "id");
    if (row.id.empty()) return false;
    row.name = text(member, "nick");
    if (row.name.empty()) row.name = text(user, "global_name");
    if (row.name.empty()) row.name = text(user, "username");
    row.avatar = text(user, "avatar");
    row.groupId = group;
    row.color = colourOf(member.contains("roles") ? member["roles"] : nlohmann::json(), roles);
    return true;
}

bool List::apply(const nlohmann::json& update, const Roles& roles) {
    if (!update.contains("ops") || !update["ops"].is_array()) return false;
    // The whole server's counts come with each update, so they are kept whatever the operations do.
    if (update.contains("groups") && update["groups"].is_array()) {
        for (const nlohmann::json& group : update["groups"]) {
            const std::string id = text(group, "id");
            if (!id.empty() && group.contains("count") && group["count"].is_number_integer()) totals_[id] = group["count"].get<int>();
        }
    }
    for (const nlohmann::json& op : update["ops"]) {
        const std::string kind = text(op, "op");
        if (kind == "SYNC" && op.contains("range") && op["range"].is_array() && op["range"].size() == 2 && op["range"][0].is_number_integer() &&
            op["range"][1].is_number_integer()) {
            const int start = op["range"][0].get<int>();
            const int end = op["range"][1].get<int>();
            if (start < 0 || end < start || !op.contains("items") || !op["items"].is_array()) continue;
            // The rows the range covers are replaced by the items sent for it. Groups carry over their member rows' group.
            if (rows_.size() < static_cast<std::size_t>(start)) rows_.resize(start);
            const std::size_t last = std::min<std::size_t>(rows_.size(), static_cast<std::size_t>(end) + 1);
            rows_.erase(rows_.begin() + start, rows_.begin() + last);
            std::string group;
            if (start > 0 && rows_.size() >= static_cast<std::size_t>(start)) {
                for (int i = start - 1; i >= 0; --i) {
                    if (rows_[i].group) {
                        group = rows_[i].id;
                        break;
                    }
                }
            }
            std::vector<Row> items;
            for (const nlohmann::json& item : op["items"]) {
                Row row;
                if (!parseItem(item, group, roles, row)) continue;
                if (row.group) group = row.id;
                items.push_back(row);
            }
            rows_.insert(rows_.begin() + start, items.begin(), items.end());
        } else if ((kind == "INSERT" || kind == "UPDATE") && op.contains("index") && op["index"].is_number_integer() && op.contains("item")) {
            const int index = op["index"].get<int>();
            std::string group;
            for (int i = std::min<int>(index, static_cast<int>(rows_.size())) - 1; i >= 0; --i) {
                if (rows_[i].group) {
                    group = rows_[i].id;
                    break;
                }
            }
            Row row;
            if (!parseItem(op["item"], group, roles, row) || index < 0) continue;
            if (kind == "INSERT" && static_cast<std::size_t>(index) <= rows_.size()) {
                rows_.insert(rows_.begin() + index, row);
            } else if (kind == "UPDATE" && static_cast<std::size_t>(index) < rows_.size()) {
                rows_[index] = row;
            }
        } else if (kind == "DELETE" && op.contains("index") && op["index"].is_number_integer()) {
            const int index = op["index"].get<int>();
            if (index >= 0 && static_cast<std::size_t>(index) < rows_.size()) rows_.erase(rows_.begin() + index);
        }
    }
    return true;
}

nlohmann::json List::snapshot(const Roles& roles) const {
    nlohmann::json groups = nlohmann::json::array();
    nlohmann::json members = nlohmann::json::array();
    // A group's count is the server's total when the update carried one. Otherwise it is the members loaded into that group.
    std::map<std::string, int> counts;
    for (const Row& row : rows_) {
        if (!row.group) ++counts[row.groupId];
    }
    for (const auto& [id, total] : totals_) counts[id] = total;
    for (const Row& row : rows_) {
        if (row.group) {
            std::string name = row.id == "online" ? "Online" : row.id == "offline" ? "Offline" : row.id;
            const auto role = roles.find(row.id);
            if (role != roles.end() && !role->second.name.empty()) name = role->second.name;
            groups.push_back(nlohmann::json{{"id", row.id}, {"name", name}, {"count", counts[row.id]}});
        } else {
            members.push_back(nlohmann::json{{"id", row.id}, {"name", row.name}, {"avatar", row.avatar}, {"groupId", row.groupId}, {"color", row.color}});
        }
    }
    return nlohmann::json{{"groups", groups}, {"members", members}};
}

}  // namespace discord::members
