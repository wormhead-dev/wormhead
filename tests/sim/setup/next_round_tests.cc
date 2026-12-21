// SPDX-License-Identifier: GPL-3.0-or-later
// What the front end does with a round's results (setup/next_round.hh): the
// round counted, and the next round's request. The replay dataset's
// consecutive rounds check both against the headers WA.exe wrote
// (tests/match-engine/next_round_tests.cc).
#include <wh/sim/setup/next_round.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

using namespace wh::sim;
using namespace wh::sim::setup;

namespace {

constexpr std::size_t SCHEME_STOCKPILING = 0x08;
constexpr std::size_t SCHEME_WORM_SELECT = 0x09;
constexpr std::size_t SCHEME_WINS = 0x18;

TeamChoice team(std::vector<std::uint8_t> name, std::int8_t alliance, std::uint8_t wins) {
    TeamChoice choice;
    choice.name = std::move(name);
    choice.alliance = alliance;
    choice.wins = wins;
    return choice;
}

// Three teams: A (selector alliance 3) and C (3) in alliance 0, B (selector
// alliance 1) in alliance 1. Two wins win the match.
MatchRequest played() {
    MatchRequest request;
    request.logic_version = 500;
    request.teams[0] = team({'A'}, 3, 0);
    request.teams[2] = team({'B'}, 1, 1);
    request.teams[4] = team({'C'}, 3, 0);
    request.rolling_seed = 1;
    return request;
}

std::unique_ptr<PreMatch> launched() {
    auto match = std::make_unique<PreMatch>();
    match->scheme[SCHEME_WINS] = 2;
    SettingsBlock& settings = match->settings;
    settings.team_count = 3;
    settings.alliance_count = 2;
    const std::array<std::uint8_t, 3> names{'A', 'B', 'C'};
    const std::array<std::int8_t, 3> alliances{0, 1, 0};
    const std::array<std::uint8_t, 3> wins{0, 1, 0};

    for (std::size_t index = 0; index < 3; ++index) {
        settings.roster[index].name[0] = names[index];
        settings.roster[index].alliance = alliances[index];
        settings.roster[index].wins = wins[index];
    }

    settings.first_alliance = 1;
    settings.alliances[0].opening_team = 0;
    settings.alliances[1].opening_team = 0;
    match->earlier_games = 1;
    match->rolling_seed = 0xC0FFEE;
    return match;
}

RoundResults won_by(std::int32_t top_team) {
    RoundResults results;
    results.end_state = EndState::ROUND_OVER;
    results.top_team = top_team;
    results.match_time_ms = 60000;
    results.turn_time_ms = 6000;
    return results;
}

}  // namespace

TEST_CASE("a round that did not end goes back to the menu, counting nothing", "[next round]") {
    const auto match = launched();

    for (const std::int32_t end_state : {0, 1}) {
        RoundResults results = won_by(1);
        results.end_state = static_cast<EndState>(end_state);
        const auto counted = count_round(played(), *match, results);
        REQUIRE(counted.has_value());
        CHECK(counted.value() == CountedRound{.outcome = RoundOutcome::QUIT, .request = played()});
    }

    // The end state is compared unsigned.
    RoundResults results = won_by(1);
    results.end_state = static_cast<EndState>(-1);
    CHECK(count_round(played(), *match, results).value().outcome == RoundOutcome::NEXT_ROUND);
}

TEST_CASE("a scheme that asks for no wins ends the match with its first round", "[next round]") {
    const auto match = launched();
    match->settings.launch_flags[1] = 1;
    const auto counted = count_round(played(), *match, won_by(2));
    REQUIRE(counted.has_value());
    CHECK(counted.value() == CountedRound{.outcome = RoundOutcome::MATCH_OVER, .request = played()});
}

TEST_CASE("the winner's alliance wins the round, and the match with the scheme's wins", "[next round]") {
    const auto match = launched();
    SECTION("one win short") {
        const auto counted = count_round(played(), *match, won_by(1));
        REQUIRE(counted.has_value());
        CHECK(counted.value().outcome == RoundOutcome::NEXT_ROUND);
        // Every team selector of the winner's alliance, by its own number.
        CHECK(counted.value().request.teams[0].value().wins == 1);
        CHECK(counted.value().request.teams[4].value().wins == 1);
        CHECK(counted.value().request.teams[2].value().wins == 1);
    }

    SECTION("the last win") {
        const auto counted = count_round(played(), *match, won_by(2));
        REQUIRE(counted.has_value());
        CHECK(counted.value().outcome == RoundOutcome::MATCH_OVER);
        CHECK(counted.value().request.teams[2].value().wins == 2);
        CHECK(counted.value().request.teams[0].value().wins == 0);
    }

    SECTION("a winner whose selector is gone still decides, by the roster's wins") {
        MatchRequest request = played();
        request.teams[2].reset();
        const auto counted = count_round(request, *match, won_by(2));
        REQUIRE(counted.has_value());
        CHECK(counted.value() == CountedRound{.outcome = RoundOutcome::MATCH_OVER, .request = request});
    }

    SECTION("the scheme's wins are a signed byte") {
        match->scheme[SCHEME_WINS] = 0x80;
        CHECK(count_round(played(), *match, won_by(1)).value().outcome == RoundOutcome::MATCH_OVER);
    }
}

TEST_CASE("a round without a winner that counts goes on to the next", "[next round]") {
    const auto match = launched();
    const auto unchanged = [&](const RoundResults& results) {
        const auto counted = count_round(played(), *match, results);
        REQUIRE(counted.has_value());
        CHECK(counted.value() == CountedRound{.outcome = RoundOutcome::NEXT_ROUND, .request = played()});
    };
    unchanged(won_by(0));
    unchanged(won_by(7));  // past the six teams
    for (const std::int32_t end_state : {2, 6, 7, 8, 9}) {
        RoundResults results = won_by(1);
        results.end_state = static_cast<EndState>(end_state);
        unchanged(results);
    }

    RoundResults results = won_by(1);
    results.end_state = EndState::UNKNOWN_5;
    CHECK(count_round(played(), *match, results).value().outcome == RoundOutcome::NEXT_ROUND);
    CHECK(count_round(played(), *match, results).value().request != played());
}

TEST_CASE("under the snapshot rule short rounds count differently", "[next round]") {
    const auto match = launched();
    RoundResults results = won_by(2);
    results.snapshot_rule = 1;
    SECTION("from 15 seconds, and 5 of the turn, as without it") {
        results.match_time_ms = 15000;
        results.turn_time_ms = 5000;
        CHECK(count_round(played(), *match, results).value().outcome == RoundOutcome::MATCH_OVER);
    }

    SECTION("below 2 seconds, or 2 of the turn, no winner") {
        results.match_time_ms = 1999;
        CHECK(count_round(played(), *match, results).value() ==
              CountedRound{.outcome = RoundOutcome::NEXT_ROUND, .request = played()});
        results.match_time_ms = 60000;
        results.turn_time_ms = 1999;
        CHECK(count_round(played(), *match, results).value().outcome == RoundOutcome::NEXT_ROUND);
    }

    SECTION("in between, the layout's table") {
        results.turn_time_ms = 4999;
        CHECK(count_round(played(), *match, results).value() ==
              CountedRound{.outcome = RoundOutcome::NEXT_ROUND, .request = played()});
        match->scheme[SCHEME_WINS] = 0;
        CHECK(count_round(played(), *match, results).value().outcome == RoundOutcome::MATCH_OVER);
        results.snapshot_layout = 8;
        CHECK(count_round(played(), *match, results).error().blocker == SetupBlocker::UNPORTED);
    }
}

TEST_CASE("the round's winner the screens after a round report", "[next round]") {
    CHECK(round_winner(won_by(2)).value() == 1);
    CHECK_FALSE(round_winner(won_by(0)).has_value());

    for (const std::int32_t end_state : {0, 1, 2, 6, 7, 8, 9}) {
        RoundResults results = won_by(2);
        results.end_state = static_cast<EndState>(end_state);
        CHECK_FALSE(round_winner(results).has_value());
    }

    RoundResults results = won_by(2);
    results.snapshot_rule = 1;
    results.match_time_ms = 15000;
    results.turn_time_ms = 5000;
    CHECK(round_winner(results).value() == 1);
    results.turn_time_ms = 4999;
    CHECK_FALSE(round_winner(results).has_value());
    results.turn_time_ms = 5000;
    results.match_time_ms = 14999;
    CHECK_FALSE(round_winner(results).has_value());
}

TEST_CASE("the next round carries the WORMHEAD rules on", "[next round]") {
    auto match = launched();
    MatchRequest counted = played();
    counted.wormhead_rules = WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .ghost_worms = true};
    const MatchRequest next = next_round_request(counted, *match, won_by(1));
    CHECK(next.wormhead_rules == counted.wormhead_rules);
    // A later round over the lobby's tables keeps them too.
    MatchRequest lobby = counted;
    lobby.wormhead_rules.reset();
    const MatchRequest kept = next_round_request(counted, *match, won_by(1), lobby);
    CHECK(kept.wormhead_rules == counted.wormhead_rules);
}

TEST_CASE("the next round moves the order on and carries the scheme and the seed", "[next round]") {
    auto match = launched();
    // A team weapon's store of the expansion.
    match->scheme[0xA1] = 2;
    MatchRequest counted = played();
    counted.alliances.worm_select = WormSelect::CHOSEN;
    const MatchRequest next = next_round_request(counted, *match, won_by(1));
    CHECK(next.scheme == match->scheme);
    CHECK(next.alliances.mode == 1);
    // The lead wraps; alliance 0 has two teams, alliance 1 one.
    CHECK(next.alliances.lead == 0);
    REQUIRE(next.alliances.entries.size() == 2);
    CHECK(next.alliances.entries[0].first_team == 1);
    CHECK(next.alliances.entries[1].first_team == 0);
    CHECK_FALSE(next.alliances.entries[0].stocked_weapons.has_value());
    CHECK_FALSE(next.alliances.worm_select.has_value());
    CHECK(next.rolling_seed == 0xC0FFEE);
    CHECK(next.teams == counted.teams);

    match->settings.first_alliance = 0;
    match->settings.alliances[0].opening_team = 1;
    match->earlier_games = 0x10002;
    const MatchRequest third = next_round_request(next, *match, won_by(1));
    CHECK(third.alliances.mode == 2);
    CHECK(third.alliances.lead == 1);
    CHECK(third.alliances.entries[0].first_team == 0);
}

TEST_CASE("below logic version 2 the worm select travels when the scheme has it", "[next round]") {
    auto match = launched();
    match->settings.worm_select = WormSelect::RANDOM;
    MatchRequest counted = played();
    counted.logic_version = 1;
    CHECK_FALSE(next_round_request(counted, *match, won_by(1)).alliances.worm_select.has_value());
    match->scheme[SCHEME_WORM_SELECT] = 1;
    CHECK(next_round_request(counted, *match, won_by(1)).alliances.worm_select ==
          std::optional<WormSelect>{WormSelect::RANDOM});
    counted.logic_version = -2;
    CHECK_FALSE(next_round_request(counted, *match, won_by(1)).alliances.worm_select.has_value());
}

TEST_CASE("stockpiling carries each alliance's weapons as the round left them", "[next round]") {
    auto match = launched();
    match->scheme[SCHEME_STOCKPILING] = 2;
    RoundResults results = won_by(1);
    std::array<std::int16_t, WEAPON_KINDS> ammo{};
    ammo[0] = 0x0102;
    ammo[70] = -1;
    results.alliance_ammo = {ammo};
    SECTION("the first team that is not passive gives its alliance's row") {
        match->settings.roster[0].passive = 1;
        const MatchRequest next = next_round_request(played(), *match, results);
        std::array<std::uint8_t, STOCKED_WEAPONS_SIZE> row{};
        row[0] = 0x02;
        row[1] = 0x01;
        row[140] = 0xFF;
        row[141] = 0xFF;
        CHECK(next.alliances.entries[0].stocked_weapons == row);
        // Alliance 1 has a team but no row in the results: zeros.
        CHECK(next.alliances.entries[1].stocked_weapons == std::array<std::uint8_t, STOCKED_WEAPONS_SIZE>{});
    }

    SECTION("an alliance of passive teams carries nothing") {
        match->settings.roster[1].passive = 1;
        CHECK_FALSE(next_round_request(played(), *match, results).alliances.entries[1].stocked_weapons.has_value());
    }

    SECTION("nothing without stockpiling, or before a game was played") {
        match->scheme[SCHEME_STOCKPILING] = 0;
        CHECK_FALSE(next_round_request(played(), *match, results).alliances.entries[0].stocked_weapons.has_value());
        match->scheme[SCHEME_STOCKPILING] = 1;
        match->earlier_games = 0;
        CHECK_FALSE(next_round_request(played(), *match, results).alliances.entries[0].stocked_weapons.has_value());
    }

    SECTION("a team the round's roster lacks carries nothing") {
        // The roster's third record has another name: C played no round.
        match->settings.roster[2].name[0] = 'Z';
        match->settings.roster[0].passive = 1;
        CHECK_FALSE(next_round_request(played(), *match, results).alliances.entries[0].stocked_weapons.has_value());
    }

    SECTION("a team past WA.exe's six alliances makes no alliance and carries nothing") {
        MatchRequest odd = played();
        match->settings.roster[0].passive = 1;

        for (const std::int8_t alliance : {std::int8_t{6}, std::int8_t{7}, std::int8_t{-1}}) {
            odd.teams[4].value().alliance = alliance;
            const MatchRequest next = next_round_request(odd, *match, results);
            REQUIRE(next.alliances.entries.size() == 2);
            CHECK_FALSE(next.alliances.entries[0].stocked_weapons.has_value());
        }
    }
}

TEST_CASE("a later round is the lobby's players and teams as they are, its order wrapped over the alliances left",
          "[next round]") {
    auto match = launched();
    match->scheme[SCHEME_STOCKPILING] = 1;
    MatchRequest counted = played();
    counted.teams[0].value().wins = 1;
    for (const auto& [row, nick] : {std::pair<std::size_t, std::uint8_t>{std::size_t{0}, std::uint8_t{'O'}},
                                    {std::size_t{1}, std::uint8_t{'E'}},
                                    {std::size_t{2}, std::uint8_t{'Z'}}}) {
        PlayerChoice& player = counted.players.at(row).emplace();
        player.name = {nick};
    }

    counted.local_slot = 2;
    counted.local_name = {'Z'};
    // The round left alliance 0 (A and C) one of the first weapon, and
    // alliance 1 (B) two.
    RoundResults results = won_by(1);
    std::array<std::int16_t, WEAPON_KINDS> first{};
    first[0] = 1;
    std::array<std::int16_t, WEAPON_KINDS> second{};
    second[0] = 2;
    results.alliance_ammo = {first, second};
    const auto row_of = [](std::uint8_t ammo) {
        std::array<std::uint8_t, STOCKED_WEAPONS_SIZE> row{};
        row[0] = ammo;
        return row;
    };
    // The lobby's tables: the round's rows and teams, A's win counted in its
    // selector.
    MatchRequest lobby = counted;

    SECTION("with everyone still in, it is the round's own next round") {
        CHECK(next_round_request(counted, *match, results, lobby) == next_round_request(counted, *match, results));
    }

    SECTION("the player of B gone: its row and team are out, and one alliance is left") {
        lobby.players[1].reset();
        lobby.teams[2].reset();
        const MatchRequest next = next_round_request(counted, *match, results, lobby);
        CHECK(next.players == lobby.players);
        CHECK(next.teams == lobby.teams);
        CHECK(next.teams[0].value().wins == 1);
        // The lead moves on from alliance 1 to 2, past the one left, and
        // wraps; alliance 0's opening team moves on to its second team.
        CHECK(next.alliances.lead == 0);
        REQUIRE(next.alliances.entries.size() == 1);
        CHECK(next.alliances.entries[0].first_team == 1);
        CHECK(next.alliances.entries[0].stocked_weapons == row_of(1));
    }

    SECTION("the local row and name are the lobby's") {
        lobby.local_slot = 0;
        lobby.local_name = {'O'};
        const MatchRequest next = next_round_request(counted, *match, results, lobby);
        CHECK(next.local_slot == 0);
        CHECK(next.local_name == lobby.local_name);
    }

    SECTION("a team's wins are the ones its selector holds, not the round's") {
        lobby.teams[4].value().wins = 2;
        CHECK(next_round_request(counted, *match, results, lobby).teams[4] == lobby.teams[4]);
    }

    SECTION("A gone: B and C are numbered again, and each one's stockpile follows it") {
        lobby.teams[0].reset();
        const MatchRequest next = next_round_request(counted, *match, results, lobby);
        CHECK(next.players == counted.players);
        REQUIRE(next.alliances.entries.size() == 2);
        CHECK(next.alliances.lead == 0);
        CHECK(next.alliances.entries[0].stocked_weapons == row_of(2));
        CHECK(next.alliances.entries[1].stocked_weapons == row_of(1));
    }

    SECTION("an opening team's number carries over bare, not to the alliance it was") {
        // A alone in alliance 0; B and C allied in 1, whose opening team was
        // C.
        counted.teams[0].value().alliance = 1;
        counted.teams[2].value().alliance = 3;
        counted.teams[4].value().alliance = 3;
        match->settings.roster[0].alliance = 0;
        match->settings.roster[1].alliance = 1;
        match->settings.roster[2].alliance = 1;
        match->settings.first_alliance = 0;
        match->settings.alliances[0].opening_team = 0;
        match->settings.alliances[1].opening_team = 1;
        lobby = counted;
        lobby.teams[0].reset();
        const MatchRequest next = next_round_request(counted, *match, results, lobby);
        // B and C are alliance 0 now, which moves A's alliance's number on
        // to 1, C; their own would have wrapped to B.
        CHECK(next.alliances.lead == 0);
        REQUIRE(next.alliances.entries.size() == 1);
        CHECK(next.alliances.entries[0].first_team == 1);
        CHECK(next.alliances.entries[0].stocked_weapons == row_of(2));
    }

    SECTION("a team the round lacks plays as the lobby has it") {
        lobby.teams[1] = team({'D'}, 1, 0);
        const MatchRequest next = next_round_request(counted, *match, results, lobby);
        CHECK(next.teams[1] == lobby.teams[1]);
        // D's alliance is B's, which B's stockpile gives, D having none.
        CHECK(next.alliances.entries[1].stocked_weapons == row_of(2));
    }
}
