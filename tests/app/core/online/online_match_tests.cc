// SPDX-License-Identifier: GPL-3.0-or-later
// An online match's rounds counted between them, as this machine plays them.
#include <online/online_match.hh>

#include <wh/game/match/match_statistics.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/game/rounds/recording_name.hh>
#include <wh/protocol/lobby/round_over.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/setup/team_choice.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using wh::app::OnlineMatch;
using wh::game::TeamTotals;
using wh::protocol::lobby::RoundEnd;
using wh::protocol::lobby::RoundOver;

namespace {

constexpr std::string_view TEAM = "1-UP";
// A name's letter as a team record holds it.
constexpr auto TO_BYTE = [](char letter) { return static_cast<std::uint8_t>(letter); };

RoundOver ended(RoundEnd end) { return {.end = end, .winner_alliance = 0, .counted = true}; }

// A round whose one team, 1-UP, has a worm with `kills` and
// `allies_killed`, and `wins`.
wh::game::PlayedRound round(std::uint32_t kills, std::uint32_t allies_killed, std::uint8_t wins = 0) {
    wh::game::PlayedRound played;
    wh::sim::setup::TeamChoice team;
    std::vector<std::uint8_t> name;
    std::ranges::transform(TEAM, std::back_inserter(name), TO_BYTE);
    team.name = std::move(name);
    team.wins = wins;
    played.counted.teams.at(0) = std::move(team);
    std::ranges::transform(TEAM, played.launched.settings.roster.at(0).name.begin(), TO_BYTE);
    wh::sim::WormResults worm;
    worm.kills = kills;
    worm.allies_killed = allies_killed;
    played.results.teams.push_back({.worms = {worm}, .eliminated = 0, .panel_figure = 0});
    return played;
}

wh::game::SavedRecording first_round_recording(const std::string& name) {
    return {.name = name, .first_round_name = name + " round 1"};
}

}  // namespace

TEST_CASE("an online match's next round goes on from the round before it, and only from that one", "[app]") {
    OnlineMatch match;
    CHECK_FALSE(match.start_round(false).has_value());
    CHECK_FALSE(match.count(ended(RoundEnd::NEXT_ROUND), round(1, 0, 1)).has_value());
    const std::optional<wh::game::PlayedRound> before = match.start_round(true);
    REQUIRE(before.has_value());
    CHECK(before.value().counted.teams.at(0).value().wins == 1);
    // Taken by the round it started.
    CHECK_FALSE(match.start_round(true).has_value());

    // A first round goes on from none, and neither does a round after one
    // that didn't end.
    std::ignore = match.count(ended(RoundEnd::NEXT_ROUND), round(1, 0));
    CHECK_FALSE(match.start_round(false).has_value());
    std::ignore = match.count(ended(RoundEnd::NEXT_ROUND), round(1, 0));
    std::ignore = match.count(ended(RoundEnd::UNFINISHED), std::nullopt);
    CHECK_FALSE(match.start_round(true).has_value());
}

TEST_CASE("an online match adds up its rounds, gives the round that ended it, and starts afresh at a first round",
          "[app]") {
    OnlineMatch match;
    std::ignore = match.start_round(false);
    CHECK_FALSE(match.count(ended(RoundEnd::NEXT_ROUND), round(2, 1)).has_value());
    CHECK(match.totals().team(0) == TeamTotals{.kills = 2, .allies_killed = 1});

    std::ignore = match.start_round(true);
    const std::optional<wh::game::PlayedRound> last = match.count(ended(RoundEnd::MATCH_OVER), round(3, 0, 2));
    REQUIRE(last.has_value());
    CHECK(last.value().counted.teams.at(0).value().wins == 2);
    CHECK(match.totals().team(0) == TeamTotals{.kills = 5, .allies_killed = 1});
    // The match goes on from none of it.
    CHECK_FALSE(match.start_round(true).has_value());

    // A round that didn't end adds nothing.
    CHECK_FALSE(match.count(ended(RoundEnd::UNFINISHED), round(4, 4)).has_value());
    CHECK_FALSE(match.count(ended(RoundEnd::NEXT_ROUND), std::nullopt).has_value());
    CHECK(match.totals().team(0) == TeamTotals{.kills = 5, .allies_killed = 1});

    // The next match's totals start from nothing.
    std::ignore = match.start_round(false);
    CHECK(match.totals().team(0) == TeamTotals{});
}

TEST_CASE("an online match keeps its first round's recording for the second round's start, and no other", "[app]") {
    OnlineMatch match;
    match.keep_recording(wh::game::SavedRecording{.name = "later", .first_round_name = std::nullopt});
    match.keep_recording(std::nullopt);
    CHECK_FALSE(match.take_first_recording().has_value());

    match.keep_recording(first_round_recording("first"));
    std::ignore = match.start_round(true);
    CHECK(match.take_first_recording() == first_round_recording("first"));
    CHECK_FALSE(match.take_first_recording().has_value());

    // A first round drops the recording of the match before.
    match.keep_recording(first_round_recording("old"));
    std::ignore = match.start_round(false);
    CHECK_FALSE(match.take_first_recording().has_value());
}
