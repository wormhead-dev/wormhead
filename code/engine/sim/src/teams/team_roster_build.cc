// SPDX-License-Identifier: GPL-3.0-or-later
#include <teams/team_roster_build.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace wh::sim {

namespace {

// By the rules the names may be copied with strcpy rather than strncpy.

// strncpy(to, from, to.size()): the bytes up to the terminator, then zeros.
void copy_name(std::span<std::uint8_t> to, std::span<const std::uint8_t> from) {
    bool ended = false;

    for (std::size_t index = 0; index < to.size(); ++index) {
        ended = ended || from[index] == 0;
        to[index] = ended ? std::uint8_t{0} : from[index];
    }
}

// strcpy(to, from): the bytes through the terminator, and what follows them
// stays. A name of no terminator, which it would copy on past, is a stop.
// The length copied before the terminator, which may be past `to`.
std::optional<std::size_t> copy_terminated(std::span<std::uint8_t> to, std::span<const std::uint8_t> from,
                                           MatchState& match) {
    const auto end = std::ranges::find(from, std::uint8_t{0});
    if (end == from.end()) {
        match.unported.note("a name without its terminator below logic 10, which strcpy copies past");
        return std::nullopt;
    }

    const auto length = static_cast<std::size_t>(end - from.begin());
    const std::size_t copied = std::min(length + 1, to.size());
    std::ranges::copy(from.first(copied), to.begin());
    return length;
}

// The name as the roster builder copies it: strncpy's 16 bytes, or by the
// rules strcpy's.
void copy_roster_name(std::span<std::uint8_t> to, std::span<const std::uint8_t> from, MatchState& match, Rules rules) {
    if (rules.names_by_strncpy()) {
        copy_name(to.first(16), from);
    } else {
        static_cast<void>(copy_terminated(to, from, match));
    }
}

// The alliances' inventories: ammunition and delays read signed; by the
// rules a weapon without ammunition has no delay.
void build_inventories(const SettingsBlock& settings, MatchState& match) {
    TeamRegion& region = match.data.teams;
    const auto alliances = std::min<std::size_t>(settings.alliance_count, settings.alliances.size());
    for (std::size_t alliance = 0; alliance < alliances; ++alliance) {
        const AllianceRow& row = settings.alliances[alliance];
        AllianceInventory& inventory = region.inventories[alliance];
        for (std::size_t weapon = 0; weapon < row.ammo.size(); ++weapon) {
            inventory.counts[weapon] = row.ammo[weapon];
            inventory.flags[weapon] = row.delays[weapon];

            if (!Rules{settings.logic_version}.empty_weapons_keep_delays() && inventory.counts[weapon] == 0) {
                inventory.flags[weapon] = 0;
            }
        }

        match.data.alliance_turns[alliance] = 0;
    }

    region.alliance_group_count = settings.alliance_count;
}

// One worm's record: waiting to be placed, with its health twice and its
// name; everything else cleared but `turn_seconds`.
void build_worm(const RosterWorm& roster, WormRecord& worm, MatchState& match, Rules rules) {
    const std::int32_t turn_seconds = worm.turn_seconds;
    std::array<std::uint8_t, sizeof(worm.name)> name{};
    std::ranges::copy(worm.name, name.begin());
    copy_roster_name(name, roster.name, match, rules);
    worm = WormRecord{};
    worm.control_state = WormState::AWAITING_SPAWN;
    worm.turn_seconds = turn_seconds;
    worm.starting_health = roster.health;
    worm.health = roster.health;
    worm.name = name;
}

// The record of the team before `team`'s: its alliance goes one record
// late, the sixth team's into the dword after the records.
std::int32_t& next_alliance_slot(TeamRegion& region, std::size_t team) {
    return team + 1 < region.teams.size() ? region.teams[team + 1].previous_alliance_group
                                          : region.last_team_alliance_group;
}

void build_team(const SettingsBlock& settings, std::size_t index, MatchState& match) {
    const RosterRecord& roster = settings.roster[index];
    TeamRecord& team = match.data.teams.teams[index];

    if (Rules{settings.logic_version}.names_by_strncpy()) {
        copy_name(team.name, roster.name);
    } else if (copy_terminated(team.name, roster.name, match) == team.name.size()) {
        // The terminator of a name of 16 lands on the next dword's low byte.
        team.unknown_1 &= ~std::uint32_t{0xFF};
    }

    // The roster holds eight worms; WA.exe trusts the count.
    const auto worms = std::min<std::size_t>(roster.worm_count, roster.worms.size());
    std::int32_t total_health = 0;
    for (std::size_t worm = 0; worm < worms; ++worm) {
        build_worm(roster.worms[worm], team.worms[worm], match, Rules{settings.logic_version});
        total_health += roster.worms[worm].health;
    }

    team.hud_figure = 0;
    team.eliminated = 0;
    team.player = roster.player;
    team.total_health = total_health;
    team.worm_count = roster.worm_count;
    team.active_worm = 0;
    team.unknown_2 = 0;
    team.flags = 0;
    team.roster_byte_2 = roster.passive;
    next_alliance_slot(match.data.teams, index) = roster.alliance;
}

}  // namespace

void build_team_roster(const SettingsBlock& settings, MatchState& match) {
    TeamRegion& region = match.data.teams;
    match.setup.weapon_rules_version = settings.logic_version;
    region.turn_kills = 0;
    region.teams[0].previous_alliance_group = 0;
    build_inventories(settings, match);
    const auto teams = std::min<std::size_t>(settings.team_count, settings.roster.size());
    for (std::size_t team = 0; team < teams; ++team) {
        build_team(settings, team, match);
    }

    region.team_count = settings.team_count;
    match.setup.local_player = settings.local_participant;
    ActiveTeams& active = match.transient.active_teams;
    active.count = 0;
    active.with_player = 0;
    active.local = 0;
    active.remote = 0;
}

}  // namespace wh::sim
