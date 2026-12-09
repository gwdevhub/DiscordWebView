// Member list checks: roles and colours, the gateway operations that build the list, the snapshot the page draws, and the request.
// Platform-neutral.
#include <string>

#include <nlohmann/json.hpp>

#include "Check.h"
#include "Members.h"

namespace {

using discord::members::List;
using discord::members::Roles;
using nlohmann::json;

Roles sampleRoles() {
    return discord::members::roles(json::parse(R"({"roles": [
        {"id": "1", "name": "developers", "color": 16711680, "position": 5},
        {"id": "2", "name": "bots", "color": 0, "position": 9},
        {"id": "3", "name": "members", "color": 255, "position": 2}
    ]})"));
}

void colourComesFromHighestColouredRole() {
    // Role 2 is highest but has no colour, so the colour is role 1's.
    const json update = json::parse(R"({"id": "7", "ops": [{"op": "SYNC", "range": [0, 1], "items": [
        {"group": {"id": "1", "count": 1}},
        {"member": {"user": {"id": "10", "username": "dev", "avatar": "abc"}, "roles": ["1", "2", "3"], "nick": null}}
    ]}]})");
    List list;
    CHECK(list.apply(update, sampleRoles()));
    const json snap = list.snapshot(sampleRoles());
    CHECK(snap["members"].size() == 1);
    CHECK(snap["members"][0]["color"] == 16711680);
    CHECK(snap["members"][0]["name"] == "dev");
    // Discord sends no count with a group, so the group's count is the members that sit in it.
    CHECK(snap["groups"][0]["count"] == 1);
    // A later update's top-level group counts are the server's totals, which the group reports even when fewer rows are loaded.
    list.apply(json::parse(R"({"id": "7", "groups": [{"id": "1", "count": 250}], "ops": []})"), sampleRoles());
    CHECK(list.snapshot(sampleRoles())["groups"][0]["count"] == 250);
    CHECK(snap["members"][0]["groupId"] == "1");
    CHECK(snap["members"][0]["avatar"] == "abc");
}

void groupsAreNamedByRoleOrPresence() {
    const json update = json::parse(R"({"id": "7", "ops": [{"op": "SYNC", "range": [0, 3], "items": [
        {"group": {"id": "online", "count": 2}},
        {"member": {"user": {"id": "10", "username": "a", "global_name": "Alpha"}, "roles": []}},
        {"member": {"user": {"id": "11", "username": "b"}, "roles": [], "nick": "Bravo"}},
        {"group": {"id": "2", "count": 1}}
    ]}]})");
    List list;
    list.apply(update, sampleRoles());
    const json snap = list.snapshot(sampleRoles());
    CHECK(snap["groups"].size() == 2);
    CHECK(snap["groups"][0]["name"] == "Online");
    CHECK(snap["groups"][0]["count"] == 2);
    CHECK(snap["groups"][1]["name"] == "bots");
    CHECK(snap["members"].size() == 2);
    CHECK(snap["members"][0]["name"] == "Alpha");
    CHECK(snap["members"][1]["name"] == "Bravo");
    CHECK(snap["members"][1]["color"] == 0);
}

void insertUpdateAndDeleteChangeRows() {
    List list;
    list.apply(json::parse(R"({"id": "7", "ops": [{"op": "SYNC", "range": [0, 2], "items": [
        {"group": {"id": "online", "count": 2}},
        {"member": {"user": {"id": "10", "username": "a"}, "roles": []}},
        {"member": {"user": {"id": "11", "username": "b"}, "roles": []}}
    ]}]})"), Roles{});
    list.apply(json::parse(R"({"id": "7", "ops": [{"op": "INSERT", "index": 1, "item": {"member": {"user": {"id": "12", "username": "c"}, "roles": []}}}]})"),Roles{});
    list.apply(json::parse(R"({"id": "7", "ops": [{"op": "DELETE", "index": 2}]})"), Roles{});
    // Rows are now: group, 12, 11. The update replaces the row at index 2 (11) with 13.
    list.apply(json::parse(R"({"id": "7", "ops": [{"op": "UPDATE", "index": 2, "item": {"member": {"user": {"id": "13", "username": "d"}, "roles": []}}}]})"),Roles{});
    const json snap = list.snapshot(Roles{});
    CHECK(snap["members"].size() == 2);
    CHECK(snap["members"][0]["id"] == "12");
    CHECK(snap["members"][1]["id"] == "13");
    CHECK(snap["members"][0]["groupId"] == "online");
}

void updatesWithoutOperationsAreRejected() {
    List list;
    CHECK(!list.apply(json::parse(R"({"id": "8"})"), Roles{}));
    CHECK(list.snapshot(Roles{})["members"].empty());
}

void requestNamesTheChannelRange() {
    const json request = discord::members::request("5", "7", 0, 99);
    CHECK(request["op"] == 14);
    CHECK(request["d"]["guild_id"] == "5");
    CHECK(request["d"]["channels"]["7"][0][0] == 0);
    CHECK(request["d"]["channels"]["7"][0][1] == 99);
}

}  // namespace

void runMembersTests() {
    colourComesFromHighestColouredRole();
    groupsAreNamedByRoleOrPresence();
    insertUpdateAndDeleteChangeRows();
    updatesWithoutOperationsAreRejected();
    requestNamesTheChannelRange();
}
