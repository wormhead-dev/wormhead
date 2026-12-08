// SPDX-License-Identifier: GPL-3.0-or-later
// The team and worm records in the match data, and what WA.exe asks of them:
// alliances, living worms, ammo, and the counts of the teams in play.
#include <teams/team_records.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>

using namespace wh::sim;

TEST_CASE("teams and worms are numbered from 1", "[teams]") {
    MatchState state{};
    CHECK(&team_record(state, 1) == state.data.teams.teams.data());
    CHECK(&team_record(state, 6) == &state.data.teams.teams[5]);
    CHECK(&worm_record(state, 2, 1) == state.data.teams.teams[1].worms.data());
    CHECK(&worm_record(state, 2, 8) == &state.data.teams.teams[1].worms[7]);
}

TEST_CASE("a worm record's dword is read where WA.exe computes it, worm 0 one record early", "[teams]") {
    MatchState state{};
    state.data.teams.teams[1].worms[0].turn_running = 7;
    CHECK(worm_record_word(state, 2, 1, offsetof(WormRecord, turn_running)) == 7u);
    // Worm 0's turn flag is its team's total health; its state, the dword
    // 0x80 before the team's record: the previous team's last worm's, or for
    // the first team the bags' (the tenth bag's entry 91).
    state.data.teams.teams[0].total_health = 400;
    state.data.teams.teams[0].worms[7].use_counts[1] = 100;
    state.data.random.bags[9].entries[91] = 55;
    CHECK(worm_record_word(state, 1, 0, offsetof(WormRecord, turn_running)) == 400u);
    CHECK(worm_record_word(state, 2, 0, offsetof(WormRecord, control_state)) == 100u);
    CHECK(worm_record_word(state, 1, 0, offsetof(WormRecord, control_state)) == 55u);
    CHECK(state.unported.parts.empty());
    // Outside the bags and the team records it is reported, and 0.
    CHECK(worm_record_word(state, 1, -100, 0) == 0u);
    CHECK(worm_record_word(state, 6, 100, 0) == 0u);
    CHECK(state.unported.parts.size() == 1);
}

TEST_CASE("a team's alliance is kept in the next team's record, the sixth team's after the records", "[teams]") {
    MatchState state{};
    state.data.teams.teams[1].previous_alliance_group = 4;
    state.data.teams.teams[5].previous_alliance_group = 2;
    state.data.teams.last_team_alliance_group = 3;
    CHECK(alliance_of(state, 1) == 4);
    CHECK(alliance_of(state, 5) == 2);
    CHECK(alliance_of(state, 6) == 3);
}

TEST_CASE("only the worms within the team's count with health left are living", "[teams]") {
    MatchState state{};
    TeamRecord& record = state.data.teams.teams[0];
    record.worm_count = 3;
    record.worms[1].health = 5;
    CHECK_FALSE(has_two_living_worms(state, 1));
    record.worms[2].health = 1;
    CHECK(has_two_living_worms(state, 1));
    // A worm past the count does not count; a negative count is none.
    record.worm_count = 2;
    CHECK_FALSE(has_two_living_worms(state, 1));
    record.worm_count = -1;
    CHECK_FALSE(has_two_living_worms(state, 1));
    // A count past the eight worms reads the eight.
    record.worm_count = 12;
    CHECK(has_two_living_worms(state, 1));
}

TEST_CASE("a weapon's ammo is its alliance's count", "[teams]") {
    MatchState state{};
    // Team 1's alliance is in the second record.
    state.data.teams.teams[1].previous_alliance_group = 2;
    AllianceInventory& inventory = state.data.teams.inventories[2];
    inventory.counts[5] = 3;
    inventory.counts[6] = -1;
    CHECK(available_ammo(state, 1, Weapon::SHEEP_LAUNCHER) == 3);
    // Unlimited ammo is a negative count, passed on as it is.
    CHECK(available_ammo(state, 1, Weapon::GRENADE) == -1);
    CHECK(available_ammo(state, 1, Weapon::CLUSTER_BOMB) == 0);
}

TEST_CASE("a delayed weapon has no ammo unless a worm waits to spawn", "[teams]") {
    MatchState state{};
    AllianceInventory& inventory = state.data.teams.inventories[0];
    inventory.counts[5] = 3;
    inventory.flags[5] = 2;
    inventory.counts[40] = 2;
    inventory.flags[40] = 1;
    CHECK(available_ammo(state, 1, Weapon::SHEEP_LAUNCHER) == 0);
    CHECK(available_ammo(state, 1, Weapon::TELEPORT) == 0);
    state.data.teams.worm_awaiting_spawn = 1;
    // Before the weapon rules of 484 a waiting worm frees every delayed
    // weapon; from 484 only the placement weapon (40).
    state.setup.weapon_rules_version = 483;
    CHECK(available_ammo(state, 1, Weapon::SHEEP_LAUNCHER) == 3);
    CHECK(available_ammo(state, 1, Weapon::TELEPORT) == 2);
    state.setup.weapon_rules_version = 484;
    CHECK(available_ammo(state, 1, Weapon::SHEEP_LAUNCHER) == 0);
    CHECK(available_ammo(state, 1, Weapon::TELEPORT) == 2);
}

TEST_CASE("weapon 59 needs two living worms, except under the oldest weapon rules", "[teams]") {
    MatchState state{};
    state.data.teams.inventories[0].counts[59] = 2;
    TeamRecord& record = state.data.teams.teams[0];
    record.worm_count = 2;
    record.worms[0].health = 10;
    CHECK(available_ammo(state, 1, Weapon::SELECT_WORM) == 0);
    record.worms[1].health = 10;
    CHECK(available_ammo(state, 1, Weapon::SELECT_WORM) == 2);
    record.worms[1].health = 0;
    state.setup.weapon_rules_version = -3;
    CHECK(available_ammo(state, 1, Weapon::SELECT_WORM) == 2);
}

TEST_CASE("a team's worm in play counts its team among the teams in play, by player", "[teams]") {
    MatchState state{};
    state.setup.local_player = 1;
    TeamRecord& record = state.data.teams.teams[2];
    record.player = 1;
    const ActiveTeams& active = state.transient.active_teams;
    set_active_worm(state, 3, 2);
    CHECK(record.active_worm == 2u);
    CHECK(active.count == 1);
    CHECK(active.with_player == 1);
    CHECK(active.local == 1);
    CHECK(active.remote == 0);
    CHECK(active.last_team == 3);
    CHECK(active.last_player == 1);
    // Another of its worms counts nothing again.
    set_active_worm(state, 3, 4);
    CHECK(record.active_worm == 4u);
    CHECK(active.count == 1);
    CHECK(active.local == 1);
    // No worm in play takes the team off the counts; the last team stays.
    set_active_worm(state, 3, 0);
    CHECK(record.active_worm == 0u);
    CHECK(active.count == 0);
    CHECK(active.with_player == 0);
    CHECK(active.local == 0);
    CHECK(active.last_team == 3);
    set_active_worm(state, 3, 0);
    CHECK(active.count == 0);
}

TEST_CASE("another machine's team counts as remote, a team without a player only in the total", "[teams]") {
    MatchState state{};
    state.setup.local_player = 1;
    state.data.teams.teams[0].player = 0;
    state.data.teams.teams[1].player = -1;
    const ActiveTeams& active = state.transient.active_teams;
    set_active_worm(state, 1, 1);
    set_active_worm(state, 2, 1);
    CHECK(active.count == 2);
    CHECK(active.with_player == 1);
    CHECK(active.remote == 1);
    CHECK(active.local == 0);
    CHECK(active.last_team == 2);
    CHECK(active.last_player == -1);
    set_active_worm(state, 1, 0);
    CHECK(active.count == 1);
    CHECK(active.with_player == 0);
    CHECK(active.remote == 0);
    set_active_worm(state, 2, 0);
    CHECK(active.count == 0);
    CHECK(active.with_player == 0);
}
