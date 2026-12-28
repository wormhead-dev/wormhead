// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/match/round_results.hh>

#include <manager/standings.hh>
#include <manager/turn.hh>
#include <match/round_gate.hh>

#include <wh/sim/state/manager.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::sim {

namespace {

// One worm's line.
WormResults worm_results(const WormRecord& worm) {
    return {
        .pending_damage = worm.pending_damage,
        .starting_health = worm.starting_health,
        .health = worm.health,
        .damage_received = worm.damage_received,
        .kills = worm.kills,
        .damage_to_enemies = worm.damage_to_enemies,
        .allies_killed = worm.allies_killed,
        .damage_to_allies = worm.damage_to_allies,
        .teleports = worm.teleports,
        .turn_seconds = worm.turn_seconds,
        .alive_until_second = worm.alive_until_second,
        .most_kills_in_a_turn = worm.most_kills_in_a_turn,
        .most_damage_in_a_turn = worm.most_damage_in_a_turn,
        .pickups_kind_1 = worm.pickups_kind_1,
        .pickups_kind_4 = worm.pickups_kind_4,
        .pickups_kind_2 = worm.pickups_kind_2,
        .pickups_kind_5 = worm.pickups_kind_5,
        .highest_flight = worm.highest_flight,
        .widest_flight = worm.widest_flight,
        .home_runs = worm.home_runs,
        .turns_played = worm.turns_played,
        .use_counts = worm.use_counts,
        .shots_fired = worm.shots_fired,
        .shots_missed = worm.shots_missed,
    };
}

// The counts are compared signed.
std::size_t count_of(std::int64_t count, std::size_t most) {
    return static_cast<std::size_t>(std::clamp<std::int64_t>(count, 0, static_cast<std::int64_t>(most)));
}

}  // namespace

RoundEndQuery round_end_query(const MatchState& match) {
    const auto& manager = match.objects.get<Manager>(match.objects.root());
    const ManagerTurnBlock& turn = manager.turn;
    return {.seen_over = turn.round_over != 0,
            .decided = round_over(manager, match),
            .sudden_death = turn.sudden_death_turns != 0 || turn.sudden_death != 0};
}

RoundResults round_results(const MatchState& match, EndState end_state) {
    const TeamRegion& region = match.data.teams;
    RoundResults results;
    const GameState game_state = match.data.random.game_state;
    // The game state the manager set takes ROUND_OVER's place.
    results.end_state = end_state == EndState::ROUND_OVER && game_state != GameState::PLAYING
                            ? static_cast<EndState>(static_cast<std::int32_t>(std::to_underlying(game_state)))
                            : end_state;
    results.match_time_ms = match.data.frame.match_time_ms;
    results.turn_time_ms = match.data.frame.turn_time_ms;
    results.top_team = standings_leader(match);
    results.snapshot_rule = match.setup.snapshot_rule;
    results.snapshot_layout = match.setup.snapshot_layout;

    const std::size_t teams = count_of(static_cast<std::int32_t>(region.team_count), region.teams.size());
    for (std::size_t index = 0; index < teams; ++index) {
        const TeamRecord& team = region.teams[index];
        TeamResults& line = results.teams.emplace_back();
        line.eliminated = team.eliminated;
        line.panel_figure = team.hud_figure;
        const std::size_t worms = count_of(team.worm_count, team.worms.size());
        for (std::size_t worm = 0; worm < worms; ++worm) {
            line.worms.push_back(worm_results(team.worms[worm]));
        }
    }

    const std::size_t groups =
        count_of(static_cast<std::int32_t>(region.alliance_group_count), region.inventories.size());
    for (std::size_t group = 0; group < groups; ++group) {
        std::array<std::int16_t, WEAPON_KINDS>& row = results.alliance_ammo.emplace_back();
        std::ranges::transform(alliance_stock(match, group), row.begin(),
                               [](std::int32_t count) { return static_cast<std::int16_t>(count); });
    }

    results.players = match.settings.participant_count;
    return results;
}

}  // namespace wh::sim
