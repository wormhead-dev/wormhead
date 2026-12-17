// SPDX-License-Identifier: GPL-3.0-or-later
// An offline match's rounds counted, as WA's offline screen counts them.
#include <match/offline_match.hh>
#include <match/rounds_played.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_statistics.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/rounds/offline_round.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/game/rounds/recording_name.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/setup/next_round.hh>
#include <wh/sim/setup/team_choice.hh>

#include <support/builtin_schemes_program.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using wh::app::OfflineMatch;
using wh::game::OfflineRoundEnd;
using wh::sim::setup::RoundOutcome;

namespace {

constexpr std::uint32_t FIRST_SEED = 11;
// A name's letter as a team record holds it.
constexpr auto TO_BYTE = [](char letter) { return static_cast<std::uint8_t>(letter); };

// A match of two teams, 1-UP and 2-UP, on the default scheme.
OfflineMatch two_team_match() {
    wh::game::MatchTeams teams;
    for (const auto& [name, place] : {std::pair{"1-UP", std::int8_t{0}}, std::pair{"2-UP", std::int8_t{1}}}) {
        wh::assets::Team team;
        team.name = wh::assets::make_team_name(name);
        REQUIRE(teams.add(team, place));
    }

    return OfflineMatch(
        wh::game::LocalChoices{.scheme = wh::game::MatchScheme(wh::assets::test::made_builtin_schemes()),
                               .teams = std::move(teams),
                               .map = wh::game::seeded_map(FIRST_SEED),
                               .rolling_seed = FIRST_SEED,
                               .wormhead_rules = {}});
}

// A round on the default scheme that ended as `outcome`, won by
// `winner`, with the teams' wins counted as `wins` and their worms' kills
// `kills`, the next round to start on `seed`. The teams are 1-UP and 2-UP, this machine's, from the store's
// first two places.
OfflineRoundEnd round_end(RoundOutcome outcome, std::int32_t winner, const std::vector<std::uint8_t>& wins,
                          std::uint32_t seed, const std::vector<std::uint32_t>& kills = {}) {
    wh::game::PlayedRound played;
    std::ranges::copy(wh::game::MatchScheme(wh::assets::test::made_builtin_schemes()).bytes(),
                      played.launched.scheme.begin());
    for (std::size_t slot = 0; slot < wins.size(); ++slot) {
        const std::string name = std::format("{}-UP", slot + 1);
        wh::sim::setup::TeamChoice team;
        std::vector<std::uint8_t> bytes;
        std::ranges::transform(name, std::back_inserter(bytes), TO_BYTE);
        team.name = std::move(bytes);
        team.wins = wins[slot];
        team.store_index = static_cast<std::int8_t>(slot);
        played.counted.teams.at(slot) = std::move(team);
        std::ranges::transform(name, played.launched.settings.roster.at(slot).name.begin(), TO_BYTE);
        wh::sim::WormResults worm;
        worm.kills = slot < kills.size() ? kills[slot] : 0U;
        played.results.teams.push_back({.worms = {worm}, .eliminated = 0, .panel_figure = 0});
    }

    return {.outcome = outcome, .rolling_seed = seed, .winner = winner, .played = std::move(played)};
}

wh::game::SavedRecording recording(const std::string& name) {
    return {.name = name, .first_round_name = name + " round 1"};
}

}  // namespace

TEST_CASE("an offline match counts each round it goes on from, and its last", "[app]") {
    constexpr std::uint32_t SECOND_SEED = 22;
    constexpr std::uint32_t THIRD_SEED = 33;
    const std::int32_t needed =
        wh::app::scheme_wins_needed(wh::game::MatchScheme(wh::assets::test::made_builtin_schemes()));

    OfflineMatch match = two_team_match();
    CHECK(match.played() == 0);
    CHECK(match.last() == nullptr);

    const auto first = match.count(round_end(RoundOutcome::NEXT_ROUND, 0, {1, 0}, SECOND_SEED), recording("first"));
    REQUIRE(first.has_value());
    CHECK(first.value().played ==
          wh::app::RoundsPlayed{.count = 1, .match_over = false, .winner = 0, .needed = needed});
    CHECK(first.value().wins == std::vector<std::int32_t>{1, 0});
    CHECK(match.played() == 1);
    REQUIRE(match.last() != nullptr);
    CHECK(match.last()->counted.teams.at(0).value().wins == 1);
    // The next round starts on the seed the round gave it.
    CHECK(match.choices().rolling_seed == SECOND_SEED);

    const auto second = match.count(round_end(RoundOutcome::NEXT_ROUND, 1, {1, 1}, THIRD_SEED), recording("second"));
    REQUIRE(second.has_value());
    CHECK(second.value().played.count == 2);
    CHECK(second.value().played.winner == 1);
    CHECK(second.value().wins == std::vector<std::int32_t>{1, 1});
    CHECK(match.last()->counted.teams.at(1).value().wins == 1);
    CHECK(match.choices().rolling_seed == THIRD_SEED);

    // The round that ends the match is counted, and kept as its last, but no
    // round goes on from it.
    const auto last = match.count(round_end(RoundOutcome::MATCH_OVER, 0, {2, 1}, FIRST_SEED), std::nullopt);
    REQUIRE(last.has_value());
    CHECK(last.value().played == wh::app::RoundsPlayed{.count = 3, .match_over = true, .winner = 0, .needed = needed});
    CHECK(last.value().wins == std::vector<std::int32_t>{2, 1});
    CHECK(match.choices().rolling_seed == THIRD_SEED);
    CHECK(match.last()->counted.teams.at(0).value().wins == 2);
}

TEST_CASE("an offline round that didn't end counts nothing", "[app]") {
    OfflineMatch match = two_team_match();
    CHECK_FALSE(match.count(round_end(RoundOutcome::QUIT, -1, {0, 0}, FIRST_SEED), recording("quit")).has_value());
    CHECK_FALSE(match
                    .count({.outcome = RoundOutcome::NEXT_ROUND, .rolling_seed = FIRST_SEED, .winner = 0, .played = {}},
                           recording("none"))
                    .has_value());
    CHECK(match.played() == 0);
    CHECK(match.last() == nullptr);
    CHECK_FALSE(match.take_first_recording().has_value());
}

TEST_CASE("an offline match keeps its first round's recording until it is taken, and no other", "[app]") {
    OfflineMatch match = two_team_match();
    std::ignore = match.count(round_end(RoundOutcome::NEXT_ROUND, 0, {1, 0}, FIRST_SEED), recording("first"));
    std::ignore = match.count(round_end(RoundOutcome::NEXT_ROUND, 1, {1, 1}, FIRST_SEED), recording("second"));
    CHECK(match.take_first_recording() == recording("first"));
    CHECK_FALSE(match.take_first_recording().has_value());
}

TEST_CASE("an offline match adds up its teams' kills over all its rounds, the last one too", "[app]") {
    OfflineMatch match = two_team_match();
    std::ignore = match.count(round_end(RoundOutcome::NEXT_ROUND, 0, {1, 0}, FIRST_SEED, {2, 1}), std::nullopt);
    CHECK(match.totals().team(0) == wh::game::TeamTotals{.kills = 2, .allies_killed = 0});
    CHECK(match.totals().team(1) == wh::game::TeamTotals{.kills = 1, .allies_killed = 0});

    std::ignore = match.count(round_end(RoundOutcome::MATCH_OVER, 0, {2, 0}, FIRST_SEED, {1, 0}), std::nullopt);
    CHECK(match.totals().team(0).kills == 3);
    CHECK(match.totals().team(1).kills == 1);
    // A round that didn't end adds nothing.
    std::ignore = match.count(round_end(RoundOutcome::QUIT, -1, {0, 0}, FIRST_SEED, {5, 5}), std::nullopt);
    CHECK(match.totals().team(0).kills == 3);
}
