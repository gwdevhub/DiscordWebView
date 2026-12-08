// Permission calculation checks. Platform-neutral: the same test runs on Windows and Linux.
#include <vector>

#include "Check.h"
#include "Permissions.h"

namespace {

using namespace discord;
using namespace discord::permission;

constexpr Snowflake kGuild = 100;
constexpr Snowflake kUser = 5;
constexpr Snowflake kOwner = 1;
constexpr Snowflake kRoleA = 200;
constexpr Snowflake kRoleB = 201;
constexpr Snowflake kOtherRole = 300;
constexpr std::int64_t kNow = 1'000'000;

Role role(Snowflake id, std::uint64_t bits) {
    Role result;
    result.id = id;
    result.bits = bits;
    return result;
}

Overwrite overwrite(Snowflake id, std::uint8_t kind, std::uint64_t allow, std::uint64_t deny) {
    Overwrite result;
    result.id = id;
    result.kind = kind;
    result.allow = allow;
    result.deny = deny;
    return result;
}

// A guild the user isn't the owner of, with @everyone holding view and history, and no roles beyond it.
Guild baseGuild() {
    Guild guild;
    guild.id = kGuild;
    guild.owner = kOwner;
    guild.roles = std::vector<Role>{role(kGuild, kViewChannel | kReadMessageHistory)};
    guild.member = Member{};
    return guild;
}

std::optional<std::uint64_t> compute(const Guild& guild, const std::vector<Overwrite>& overwrites = {}) {
    return effectivePermissions(guild, kUser, overwrites, kNow);
}

void ownerHoldsEverythingWithoutRoles() {
    Guild guild;
    guild.id = kGuild;
    guild.owner = kUser;
    CHECK(compute(guild) == kAll);
}

void administratorRoleBypassesOverwrites() {
    Guild guild = baseGuild();
    guild.roles->push_back(role(kRoleA, kAdministrator));
    guild.member->roles = {kRoleA};
    const std::vector<Overwrite> overwrites = {overwrite(kGuild, 0, 0, kViewChannel)};
    CHECK(compute(guild, overwrites) == kAll);
}

void rolesUnionTheirBits() {
    Guild guild = baseGuild();
    guild.roles->push_back(role(kRoleA, kSendMessages));
    guild.member->roles = {kRoleA};
    const auto bits = compute(guild);
    CHECK(bits.has_value());
    CHECK(bits && *bits == (kViewChannel | kReadMessageHistory | kSendMessages));
}

void everyoneDenyThenRoleAllowThenMemberOverwrite() {
    Guild guild = baseGuild();
    guild.roles = std::vector<Role>{role(kGuild, kViewChannel | kSendMessages)};
    guild.roles->push_back(role(kRoleA, 0));
    guild.member->roles = {kRoleA};
    const std::vector<Overwrite> overwrites = {
        overwrite(kGuild, 0, 0, kSendMessages),        // @everyone denies send
        overwrite(kRoleA, 0, kSendMessages, 0),        // the held role allows it again
        overwrite(kUser, 1, 0, kViewChannel),          // the member is denied view
    };
    const auto bits = compute(guild, overwrites);
    CHECK(bits && *bits == kSendMessages);
}

void roleAllowBeatsAnotherRolesDeny() {
    Guild guild = baseGuild();
    guild.roles->push_back(role(kRoleA, 0));
    guild.roles->push_back(role(kRoleB, 0));
    guild.member->roles = {kRoleA, kRoleB};
    const std::vector<Overwrite> overwrites = {
        overwrite(kRoleA, 0, 0, kViewChannel),
        overwrite(kRoleB, 0, kViewChannel, 0),
    };
    const auto bits = compute(guild, overwrites);
    CHECK(bits && (*bits & kViewChannel) != 0);
}

void roleOverwriteForUnheldRoleIsIgnored() {
    Guild guild = baseGuild();
    guild.roles->push_back(role(kOtherRole, 0));
    const std::vector<Overwrite> overwrites = {overwrite(kOtherRole, 0, 0, kViewChannel)};
    const auto bits = compute(guild, overwrites);
    CHECK(bits && (*bits & kViewChannel) != 0);
}

void otherMembersOverwriteIsIgnored() {
    Guild guild = baseGuild();
    const std::vector<Overwrite> overwrites = {overwrite(7, 1, 0, kViewChannel)};
    const auto bits = compute(guild, overwrites);
    CHECK(bits && (*bits & kViewChannel) != 0);
}

void timeoutKeepsOnlyViewAndHistory() {
    Guild guild = baseGuild();
    guild.roles = std::vector<Role>{role(kGuild, kViewChannel | kReadMessageHistory | kSendMessages)};
    guild.member->timeoutUntil = kNow + 100;
    const auto bits = compute(guild);
    CHECK(bits && *bits == (kViewChannel | kReadMessageHistory));
}

void expiredTimeoutIsIgnored() {
    Guild guild = baseGuild();
    guild.roles = std::vector<Role>{role(kGuild, kViewChannel | kSendMessages)};
    guild.member->timeoutUntil = kNow - 1;
    const auto bits = compute(guild);
    CHECK(bits && *bits == (kViewChannel | kSendMessages));
}

void unknownOwnerIsUnknownForNonAdministrator() {
    Guild guild = baseGuild();
    guild.owner.reset();
    CHECK(compute(guild, {}) == std::nullopt);
}

void unknownOwnerIsFineForAdministrator() {
    Guild guild = baseGuild();
    guild.owner.reset();
    guild.roles->push_back(role(kRoleA, kAdministrator));
    guild.member->roles = {kRoleA};
    CHECK(compute(guild, {}) == kAll);
}

void unknownOverwritesAreUnknown() {
    CHECK(effectivePermissions(baseGuild(), kUser, std::nullopt, kNow) == std::nullopt);
}

void emptyOverwritesAreKnown() {
    const auto bits = effectivePermissions(baseGuild(), kUser, std::vector<Overwrite>{}, kNow);
    CHECK(bits && *bits == (kViewChannel | kReadMessageHistory));
}

void unknownRoleOverwriteIsRejected() {
    const std::vector<Overwrite> overwrites = {overwrite(999, 0, 0, kViewChannel)};
    CHECK(compute(baseGuild(), overwrites) == std::nullopt);
}

void duplicateOverwriteIsRejected() {
    const std::vector<Overwrite> overwrites = {overwrite(kUser, 1, 0, 0), overwrite(kUser, 1, kSendMessages, 0)};
    CHECK(compute(baseGuild(), overwrites) == std::nullopt);
}

void overwriteKindOutOfRangeIsRejected() {
    const std::vector<Overwrite> overwrites = {overwrite(kUser, 2, 0, 0)};
    CHECK(compute(baseGuild(), overwrites) == std::nullopt);
}

void tooManyOverwritesAreRejected() {
    std::vector<Overwrite> overwrites;
    for (Snowflake id = 1; id <= kMaxOverwrites + 1; ++id) {
        overwrites.push_back(overwrite(id, 1, 0, 0));
    }
    CHECK(compute(baseGuild(), overwrites) == std::nullopt);
}

void duplicateRoleIsRejected() {
    Guild guild = baseGuild();
    guild.roles->push_back(role(kRoleA, 0));
    guild.roles->push_back(role(kRoleA, kSendMessages));
    CHECK(compute(guild) == std::nullopt);
}

void everyoneRoleAssignedToMemberIsRejected() {
    Guild guild = baseGuild();
    guild.member->roles = {kGuild};
    CHECK(compute(guild) == std::nullopt);
}

void memberRoleMissingFromGuildIsRejected() {
    Guild guild = baseGuild();
    guild.member->roles = {kRoleA};
    CHECK(compute(guild) == std::nullopt);
}

void zeroIdsAreRejected() {
    Guild noGuild = baseGuild();
    noGuild.id = 0;
    CHECK(compute(noGuild) == std::nullopt);
    CHECK(effectivePermissions(baseGuild(), 0, std::vector<Overwrite>{}, kNow) == std::nullopt);
    Guild zeroOwner = baseGuild();
    zeroOwner.owner = 0;
    CHECK(compute(zeroOwner) == std::nullopt);
}

void missingMemberIsUnknown() {
    Guild guild = baseGuild();
    guild.member.reset();
    CHECK(compute(guild) == std::nullopt);
}

void missingRolesAreUnknown() {
    Guild guild = baseGuild();
    guild.roles.reset();
    CHECK(compute(guild) == std::nullopt);
}

}  // namespace

void runPermissionsTests() {
    ownerHoldsEverythingWithoutRoles();
    administratorRoleBypassesOverwrites();
    rolesUnionTheirBits();
    everyoneDenyThenRoleAllowThenMemberOverwrite();
    roleAllowBeatsAnotherRolesDeny();
    roleOverwriteForUnheldRoleIsIgnored();
    otherMembersOverwriteIsIgnored();
    timeoutKeepsOnlyViewAndHistory();
    expiredTimeoutIsIgnored();
    unknownOwnerIsUnknownForNonAdministrator();
    unknownOwnerIsFineForAdministrator();
    unknownOverwritesAreUnknown();
    emptyOverwritesAreKnown();
    unknownRoleOverwriteIsRejected();
    duplicateOverwriteIsRejected();
    overwriteKindOutOfRangeIsRejected();
    tooManyOverwritesAreRejected();
    duplicateRoleIsRejected();
    everyoneRoleAssignedToMemberIsRejected();
    memberRoleMissingFromGuildIsRejected();
    zeroIdsAreRejected();
    missingMemberIsUnknown();
    missingRolesAreUnknown();
}
