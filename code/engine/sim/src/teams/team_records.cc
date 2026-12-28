// SPDX-License-Identifier: GPL-3.0-or-later
#include <teams/team_records.hh>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstring>
#include <optional>
#include <span>

namespace wh::sim {

namespace {

// Where the bags (RandomBlock) and the team region start, counted from the
// bags' start: the team region follows the bags directly.
constexpr std::int64_t BAGS_AT = 0;
constexpr std::int64_t TEAMS_AT = BAGS_AT + std::int64_t{sizeof(RandomBlock)};

// The dword `at` bytes from the bags' start, if `bytes` (from `from` on)
// hold it.
std::optional<std::uint32_t> word_in(std::span<const std::byte> bytes, std::int64_t from, std::int64_t at) {
    const std::int64_t offset = at - from;
    if (offset < 0 || offset + std::int64_t{sizeof(std::uint32_t)} > std::ssize(bytes)) {
        return std::nullopt;
    }

    std::uint32_t word = 0;
    std::memcpy(&word, bytes.subspan(static_cast<std::size_t>(offset)).data(), sizeof word);
    return word;
}

}  // namespace

const WeaponCounts& weapon_counts(const MatchState& match, std::uint32_t team) {
    assert(team >= 1 && team <= match.round_gate.shares.size());
    const auto& share = match.round_gate.shares[team - 1];
    return share ? *share : inventory_of(match, team).counts;
}

WeaponCounts& weapon_counts(MatchState& match, std::uint32_t team) {
    assert(team >= 1 && team <= match.round_gate.shares.size());
    auto& share = match.round_gate.shares[team - 1];
    return share ? *share : inventory_of(match, team).counts;
}

const AllianceInventory& inventory_of(const MatchState& match, std::uint32_t team) {
    const auto alliance = static_cast<std::size_t>(alliance_of(match, team));
    assert(alliance < match.data.teams.inventories.size());
    return match.data.teams.inventories[alliance];
}

AllianceInventory& inventory_of(MatchState& match, std::uint32_t team) {
    const auto alliance = static_cast<std::size_t>(alliance_of(match, team));
    assert(alliance < match.data.teams.inventories.size());
    return match.data.teams.inventories[alliance];
}

TeamRecord& team_record(MatchState& match, std::uint32_t team) {
    assert(team >= 1 && team <= match.data.teams.teams.size());
    return match.data.teams.teams[team - 1];
}

WormRecord& worm_record(MatchState& match, std::uint32_t team, std::uint32_t worm) {
    assert(worm >= 1 && worm <= 8);
    return team_record(match, team).worms[worm - 1];
}

std::uint32_t worm_record_word(MatchState& match, std::uint32_t team, std::int32_t worm, std::size_t field) {
    const std::int64_t at =
        TEAMS_AT + std::int64_t{offsetof(TeamRegion, teams)} +
        std::int64_t{sizeof(TeamRecord)} * (std::int64_t{team} - 1) + std::int64_t{offsetof(TeamRecord, worms)} +
        std::int64_t{sizeof(WormRecord)} * (std::int64_t{worm} - 1) + static_cast<std::int64_t>(field);
    const auto word = at >= TEAMS_AT ? word_in(std::as_bytes(std::span(&match.data.teams, 1)), TEAMS_AT, at)
                                     : word_in(std::as_bytes(std::span(&match.data.random, 1)), BAGS_AT, at);
    if (!word) {
        match.unported.note("a worm record read outside the bags and the team records");
        return 0;
    }

    return *word;
}

std::int32_t alliance_of(const MatchState& match, std::uint32_t team) {
    const TeamRegion& teams = match.data.teams;
    assert(team >= 1 && team <= teams.teams.size());
    return team < teams.teams.size() ? teams.teams[team].previous_alliance_group : teams.last_team_alliance_group;
}

bool has_two_living_worms(const MatchState& match, std::uint32_t team) {
    const TeamRecord& record = match.data.teams.teams[team - 1];
    const auto worms = std::span(record.worms)
                           .first(static_cast<std::size_t>(
                               std::clamp(record.worm_count, 0, static_cast<std::int32_t>(record.worms.size()))));
    return std::ranges::count_if(worms, [](const WormRecord& worm) { return worm.health > 0; }) > 1;
}

std::int32_t available_ammo(const MatchState& match, std::uint32_t team, Weapon weapon) {
    const AllianceInventory& inventory = inventory_of(match, team);
    const std::size_t index = weapon_index(weapon);
    const Rules rules{match.setup.weapon_rules_version};
    if (inventory.flags[index] != 0) {
        if (match.data.teams.worm_awaiting_spawn == 0) {
            return 0;
        }

        // The Teleport still places a worm that waits to be placed.
        if (rules.delays_hold_while_placing() && weapon != Weapon::TELEPORT) {
            return 0;
        }
    }

    // Selecting a worm needs a second one.
    if (rules.select_worm_needs_two() && weapon == Weapon::SELECT_WORM && !has_two_living_worms(match, team)) {
        return 0;
    }

    return weapon_counts(match, team)[index];
}

void set_active_worm(MatchState& match, std::uint32_t team, std::uint32_t worm) {
    TeamRecord& record = team_record(match, team);
    ActiveTeams& active = match.transient.active_teams;
    const std::int32_t player = record.player;

    if (worm != 0) {
        if (record.active_worm == 0) {
            ++active.count;
            active.last_team = static_cast<std::int32_t>(team);
            active.last_player = player;

            if (player >= 0) {
                ++active.with_player;

                if (player == match.setup.local_player) {
                    ++active.local;
                } else {
                    ++active.remote;
                }
            }
        }
    } else if (record.active_worm != 0) {
        --active.count;

        if (player >= 0) {
            --active.with_player;

            if (player == match.setup.local_player) {
                --active.local;
            } else {
                --active.remote;
            }
        }
    }

    record.active_worm = worm;
}

}  // namespace wh::sim
