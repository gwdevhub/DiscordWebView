// Discord's permission bits, and the calculation that works out which of them a member holds in a channel.
// The rules follow Discord's documentation (https://docs.discord.com/developers/topics/permissions). Ported from the permission
// calculation in Serein (ViceVerse-cz/Serein, MIT OR Apache-2.0), crates/model/src/permissions.rs.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "Model.h"

namespace discord::permission {

inline constexpr std::uint64_t kKickMembers = 1ull << 1;
inline constexpr std::uint64_t kBanMembers = 1ull << 2;
inline constexpr std::uint64_t kAdministrator = 1ull << 3;
inline constexpr std::uint64_t kManageChannels = 1ull << 4;
inline constexpr std::uint64_t kManageGuild = 1ull << 5;
inline constexpr std::uint64_t kAddReactions = 1ull << 6;
inline constexpr std::uint64_t kViewChannel = 1ull << 10;
inline constexpr std::uint64_t kSendMessages = 1ull << 11;
inline constexpr std::uint64_t kManageMessages = 1ull << 13;
inline constexpr std::uint64_t kReadMessageHistory = 1ull << 16;
inline constexpr std::uint64_t kManageRoles = 1ull << 28;
inline constexpr std::uint64_t kModerateMembers = 1ull << 40;

// Every bit a permission can hold. Owners and administrators hold all of them.
inline constexpr std::uint64_t kAll = ~0ull;

// Limits from Discord's own caps. Metadata over a limit is refused rather than truncated: a dropped deny would grant access.
inline constexpr std::size_t kMaxRoles = 512;
inline constexpr std::size_t kMaxMemberRoles = 512;
inline constexpr std::size_t kMaxOverwrites = 1000;

}  // namespace discord::permission

namespace discord {

// The bits a member holds in a channel. Owners and administrators hold all bits and skip overwrites and timeouts. A member in a timeout
// keeps only view and history. Missing when the data can't establish the answer (an unknown role, a duplicate ID, an unknown owner for a
// non-administrator, or metadata over a limit), so a caller never acts on a partial answer. `overwrites` is missing when the channel's
// overwrites are unknown, and holds nothing when the channel has none. `now` is UTC Unix seconds.
std::optional<std::uint64_t> effectivePermissions(const Guild& guild, Snowflake user,
                                                  const std::optional<std::vector<Overwrite>>& overwrites, std::int64_t now);

}  // namespace discord
