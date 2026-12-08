#include "Permissions.h"

#include <map>
#include <set>
#include <utility>

namespace discord {

std::optional<std::uint64_t> effectivePermissions(const Guild& guild, Snowflake user,
                                                  const std::optional<std::vector<Overwrite>>& overwrites, std::int64_t now) {
    if (guild.id == 0 || user == 0 || (guild.owner && *guild.owner == 0)) {
        return std::nullopt;
    }
    if (guild.owner && *guild.owner == user) {
        return permission::kAll;
    }
    if (!guild.roles || !guild.member) {
        return std::nullopt;
    }
    const std::vector<Role>& roles = *guild.roles;
    const Member& member = *guild.member;
    if (roles.size() > permission::kMaxRoles || member.roles.size() > permission::kMaxMemberRoles) {
        return std::nullopt;
    }

    std::map<Snowflake, std::uint64_t> roleBits;
    for (const Role& role : roles) {
        if (role.id == 0 || !roleBits.emplace(role.id, role.bits).second) {
            return std::nullopt;
        }
    }
    const auto everyone = roleBits.find(guild.id);
    if (everyone == roleBits.end()) {
        return std::nullopt;
    }
    std::uint64_t bits = everyone->second;

    std::set<Snowflake> memberRoles;
    for (Snowflake id : member.roles) {
        if (id == guild.id || !memberRoles.insert(id).second) {
            return std::nullopt;
        }
        const auto role = roleBits.find(id);
        if (role == roleBits.end()) {
            return std::nullopt;
        }
        bits |= role->second;
    }
    if (bits & permission::kAdministrator) {
        return permission::kAll;
    }
    // Without the owner's ID a non-administrator might be the owner, so the bits can't be trusted.
    if (!guild.owner || !overwrites || overwrites->size() > permission::kMaxOverwrites) {
        return std::nullopt;
    }

    std::set<std::pair<std::uint8_t, Snowflake>> seen;
    const Overwrite* everyoneOverwrite = nullptr;
    const Overwrite* ownOverwrite = nullptr;
    std::uint64_t roleAllow = 0;
    std::uint64_t roleDeny = 0;
    for (const Overwrite& overwrite : *overwrites) {
        const bool roleKind = overwrite.kind == 0;
        if (overwrite.id == 0 || overwrite.kind > 1 || !seen.insert({overwrite.kind, overwrite.id}).second ||
            (roleKind && !roleBits.contains(overwrite.id))) {
            return std::nullopt;
        }
        if (roleKind && overwrite.id == guild.id) {
            everyoneOverwrite = &overwrite;
        } else if (roleKind && memberRoles.contains(overwrite.id)) {
            // Every held role's allows and denies are merged first, so an allow from one role beats a deny from another.
            roleAllow |= overwrite.allow;
            roleDeny |= overwrite.deny;
        } else if (!roleKind && overwrite.id == user) {
            ownOverwrite = &overwrite;
        }
    }

    if (everyoneOverwrite) {
        bits = (bits & ~everyoneOverwrite->deny) | everyoneOverwrite->allow;
    }
    bits = (bits & ~roleDeny) | roleAllow;
    if (ownOverwrite) {
        bits = (bits & ~ownOverwrite->deny) | ownOverwrite->allow;
    }
    if (member.timeoutUntil && *member.timeoutUntil > now) {
        bits &= permission::kViewChannel | permission::kReadMessageHistory;
    }
    return bits;
}

}  // namespace discord
