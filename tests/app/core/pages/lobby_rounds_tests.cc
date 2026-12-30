// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/lobby_page.hh>
#include <pages/lobby_rounds.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/round_over.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/wormnet/hosted_game.hh>
#include <wh/wormnet/lobby/lobby_round.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <support/builtin_schemes_program.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using wh::app::lobby_values;
using wh::app::LobbyHosting;
using wh::app::LobbyJoin;
using wh::app::LobbyRounds;
using wh::app::LobbyShown;
using wh::protocol::lobby::RoundEnd;
using wh::protocol::lobby::RoundOver;
using wh::rmlui::PageFields;
using wh::rmlui::PageRows;
using wh::rmlui::PageValues;
using wh::wormnet::HostedStatus;
using wh::wormnet::LobbyPlayer;
using wh::wormnet::LobbyTeamRow;
using wh::wormnet::PlayedRounds;
using HostStage = wh::protocol::lobby::HostStage;
using Step = wh::protocol::lobby::Step;

namespace {

constexpr std::int32_t RED = 0;
constexpr std::int32_t BLUE = 1;

// The host's, Ola's, back with Ewa; Zoe still coming back.
const std::vector<LobbyPlayer> PLAYERS{{.nick = "Ola", .host = true, .ready = false, .back = true},
                                       {.nick = "Ewa", .host = false, .ready = true, .back = true},
                                       {.nick = "Zoe", .host = false, .ready = false, .back = false}};
// Red, Ola's two teams, won the first round.
const std::vector<LobbyTeamRow> TEAMS{
    {.name = "Robaki", .owner = "Ola", .colour = RED, .worms = 4, .handicap = 0, .wins = 1, .slot = 0},
    {.name = "Glisty", .owner = "Ewa", .colour = BLUE, .worms = 4, .handicap = 0, .wins = 0, .slot = 1},
    {.name = "Krety", .owner = "Ola", .colour = RED, .worms = 4, .handicap = 0, .wins = 1, .slot = 2},
    {.name = "Pedraki", .owner = "Zoe", .colour = 2, .worms = 4, .handicap = 0, .wins = 0, .slot = 3},
};

// Intermediate, a team taking the match with `wins`, as a lobby holds it.
wh::protocol::lobby::HostedScheme scheme_needing(std::uint8_t wins) {
    const wh::game::MatchScheme intermediate(wh::assets::test::made_builtin_schemes());
    wh::protocol::lobby::HostedScheme held{.builtin = intermediate.builtin(), .modified = true, .body = {}};
    std::ranges::copy(intermediate.bytes(), held.body.begin());
    held.body[std::to_underlying(wh::assets::SchemeOption::NUMBER_OF_WINS)] = wins;
    return held;
}

PlayedRounds played(std::int32_t count, std::int32_t winner) {
    return {.count = count, .last = RoundOver{.end = RoundEnd::NEXT_ROUND, .winner_alliance = winner, .counted = true}};
}

// The host's page on the end screen after the first round, which red won.
LobbyShown host_after_round() {
    return {.name = "Ola's game",
            .room = "#AnythingGoes",
            .host = "Ola",
            .players = PLAYERS,
            .teams = TEAMS,
            .can_add = true,
            .chat = {},
            .scheme = scheme_needing(2),
            .map = "Junk",
            .side = LobbyHosting{.status = HostedStatus::STARTED,
                                 .error = wh::wormnet::HostedError::NONE,
                                 .server_message = {},
                                 .proxy_lost = false,
                                 .listed_at = {},
                                 .most_players = 7,
                                 .open_team = std::size_t{0},
                                 .typed = {},
                                 .start = {},
                                 .stage = HostStage::END_SCREEN},
            .rounds = LobbyRounds{.match_over = false,
                                  .played = played(1, RED),
                                  .can_go_back = false,
                                  .too_old = {},
                                  .ready_takes = false,
                                  .can_start = false}};
}

// Ewa's page, joined, at the same moment.
LobbyShown joined_after_round() {
    LobbyShown shown = host_after_round();
    shown.side = LobbyJoin{.step = Step::END_SCREEN,
                           .end = wh::protocol::lobby::End::NONE,
                           .nick = "Ewa",
                           .typed = {},
                           .ready_takes = false,
                           .start_pending = false,
                           .password_asked = false,
                           .password = {},
                           .password_left_ms = std::nullopt,
                           .password_sent = false,
                           .country = {}};
    return shown;
}

LobbyRounds& rounds(LobbyShown& shown) { return shown.rounds.value(); }

std::string text(const PageValues& values, const std::string& name) { return std::get<std::string>(values.at(name)); }

bool flag(const PageValues& values, const std::string& name) { return std::get<bool>(values.at(name)); }

const PageFields& place(const PageValues& values, std::size_t place) {
    const std::size_t column_places = 3;
    const auto& column = std::get<PageRows>(values.at(place < column_places ? "left_places" : "right_places"));
    return column.at(place % column_places);
}

std::string field(const PageFields& fields, const std::string& name) { return std::get<std::string>(fields.at(name)); }

bool field_flag(const PageFields& fields, const std::string& name) { return std::get<bool>(fields.at(name)); }

// The players' chips, from the host's row down.
std::vector<std::string> chips(const PageValues& values) {
    std::vector<std::string> words;
    for (const PageFields& row : std::get<PageRows>(values.at("rows"))) {
        words.push_back(std::format("{} {}", field(row, "state"), field(row, "chip")));
    }

    return words;
}

// The players all back, Ewa ready as she was.
void everyone_back(LobbyShown& shown, std::vector<LobbyPlayer>& players) {
    players = PLAYERS;
    players[2].back = true;
    shown.players = players;
}

}  // namespace

TEST_CASE("in the lobby, the page shows no round: its title is Lobby, and no banner, wins or notes", "[app]") {
    LobbyShown lobby = host_after_round();
    lobby.rounds.reset();
    std::get<LobbyHosting>(lobby.side).stage = HostStage::LOBBY;
    const PageValues values = lobby_values(lobby);
    CHECK_FALSE(flag(values, "between"));
    CHECK(text(values, "title") == "Lobby");
    for (const std::string_view name :
         {"banner_title", "banner_line", "banner_score", "banner_score_note", "banner_colour", "match_note",
          "lock_line", "back_help", "leave_title", "leave_line", "leave_text"}) {
        CAPTURE(name);
        CHECK(text(values, std::string(name)).empty());
    }

    CHECK_FALSE(flag(values, "banner_won"));
    CHECK(flag(values, "status_shows"));
    CHECK_FALSE(flag(values, "back_shows"));
    CHECK(flag(values, "start_shows"));
    CHECK(text(values, "team_note") == "4 of 6");
    CHECK(field(place(values, 0), "wins").empty());
    CHECK_FALSE(field_flag(place(values, 0), "pips"));
    CHECK_FALSE(field_flag(place(values, 0), "winner"));
    CHECK(field(place(values, 0), "pip_0").empty());
    // Ready flags show, whoever is back.
    CHECK(chips(values) == std::vector<std::string>{"Not ready ", "Ready ready", "Not ready "});
}

TEST_CASE("after a round the page says which round is over, who won it, and the wins to take the match", "[app]") {
    const PageValues values = lobby_values(host_after_round());
    CHECK(flag(values, "between"));
    CHECK(text(values, "title") == "Round 1 over");
    CHECK(text(values, "banner_title") == "Red won round 1");
    CHECK(text(values, "banner_line") == "Robaki and Krety, Ola's teams");
    CHECK(text(values, "banner_score") == "1 of 2");
    CHECK(text(values, "banner_score_note") == "wins to take the match");
    CHECK(text(values, "banner_colour") == "team-0");
    CHECK(flag(values, "banner_won"));
    CHECK(text(values, "team_note") == "First to 2 wins");
    CHECK(text(values, "match_note") == "Round 2 next");
    CHECK(text(values, "lock_line") == "Teams, scheme and map stay as they are until the match is over.");
    // The status line goes; the host's ready switch stays, for the next
    // round.
    CHECK_FALSE(flag(values, "status_shows"));
    CHECK(flag(values, "ready_shows"));
    CHECK(text(values, "count_note") == "3 here");

    // Teams of several players name them all; a single team, its own.
    std::vector<LobbyTeamRow> teams = TEAMS;
    teams[2].owner = "Ewa";
    teams[2].colour = BLUE;
    LobbyShown shown = host_after_round();
    shown.teams = teams;
    CHECK(text(lobby_values(shown), "banner_line") == "Robaki, Ola's team");
    teams[1].colour = RED;
    CHECK(text(lobby_values(shown), "banner_line") == "Robaki and Glisty, the teams of Ola and Ewa");
    // Teams whose players left name no one.
    teams = TEAMS;
    teams[0].owner.clear();
    teams[2].owner.clear();
    shown.teams = teams;
    CHECK(text(lobby_values(shown), "banner_line") == "Robaki and Krety");
    // A colour past the six has no swatch.
    rounds(shown).played.last.winner_alliance = 6;
    CHECK(text(lobby_values(shown), "banner_colour").empty());
}

TEST_CASE("between rounds each team shows its wins, a pip for each the scheme needs, and the winners outlined",
          "[app]") {
    LobbyShown shown = host_after_round();
    PageValues values = lobby_values(shown);
    const PageFields& robaki = place(values, 0);
    CHECK(field(robaki, "wins") == "1 win");
    CHECK(field_flag(robaki, "pips"));
    CHECK(field(robaki, "pip_0") == "won");
    CHECK(field(robaki, "pip_1") == "left");
    CHECK(field(robaki, "pip_2").empty());
    CHECK(field_flag(robaki, "winner"));
    const PageFields& glisty = place(values, 1);
    CHECK(field(glisty, "wins") == "no wins");
    CHECK(field(glisty, "pip_0") == "left");
    CHECK(field(glisty, "pip_1") == "left");
    CHECK_FALSE(field_flag(glisty, "winner"));
    // A free place shows none.
    const PageFields& free = place(values, 5);
    CHECK_FALSE(field_flag(free, "filled"));
    CHECK(field(free, "wins").empty());
    CHECK_FALSE(field_flag(free, "pips"));
    CHECK(field(free, "pip_0").empty());

    // The places are read only, with no Add your team, and nobody's team's
    // controls show; the footer tells of a team between rounds.
    for (std::size_t at = 0; at < wh::protocol::lobby::TEAM_SLOTS; ++at) {
        CAPTURE(at);
        CHECK(field(place(values, at), "action").empty());
        CHECK_FALSE(field_flag(place(values, at), "add"));
        CHECK_FALSE(field_flag(place(values, at), "open"));
    }
    CHECK(field(place(values, 0), "about") == "round-team");
    CHECK_FALSE(flag(values, "team_open"));
    CHECK(wh::app::lobby_team_rows(shown) == TEAMS.size());

    // As many pips as the scheme's most, 9; past them the words alone.
    std::vector<LobbyTeamRow> teams = TEAMS;
    teams[0].wins = 3;
    shown.teams = teams;
    shown.scheme = scheme_needing(9);
    values = lobby_values(shown);
    CHECK(text(values, "team_note") == "First to 9 wins");
    CHECK(field(place(values, 0), "wins") == "3 wins");
    CHECK(field(place(values, 0), "pip_2") == "won");
    CHECK(field(place(values, 0), "pip_3") == "left");
    CHECK(field(place(values, 0), "pip_8") == "left");
    shown.scheme = scheme_needing(10);
    values = lobby_values(shown);
    CHECK(text(values, "team_note") == "First to 10 wins");
    CHECK_FALSE(field_flag(place(values, 0), "pips"));
    CHECK(field(place(values, 0), "pip_0").empty());
    CHECK(field(place(values, 0), "wins") == "3 wins");
}

TEST_CASE("with no scheme shown, no wins are needed", "[app]") {
    LobbyShown shown = host_after_round();
    shown.scheme = std::nullopt;
    CHECK(wh::app::wins_needed(shown) == 0);
}

TEST_CASE("a match of a single round has no pips and no score, and a scheme's byte past 127 needs none", "[app]") {
    LobbyShown shown = host_after_round();
    // The byte as WA.exe reads it, signed.
    shown.scheme = scheme_needing(GENERATE(std::uint8_t{0}, std::uint8_t{0x80}, std::uint8_t{0xFF}));
    rounds(shown).match_over = true;
    const PageValues values = lobby_values(shown);
    CHECK(text(values, "team_note") == "One round");
    CHECK(text(values, "banner_score").empty());
    CHECK(text(values, "banner_score_note").empty());
    CHECK_FALSE(field_flag(place(values, 0), "pips"));
    CHECK(field(place(values, 0), "wins") == "1 win");
}

TEST_CASE("after a draw the banner says no team gets a win, and who leads", "[app]") {
    LobbyShown shown = host_after_round();
    rounds(shown).played = {.count = 2,
                            .last = RoundOver{.end = RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false}};
    PageValues values = lobby_values(shown);
    CHECK(text(values, "title") == "Round 2 over");
    CHECK(text(values, "banner_title") == "Round 2 was a draw");
    CHECK(text(values, "banner_line") == "No team gets a win");
    CHECK(text(values, "banner_score") == "Red leads, 1 win");
    CHECK(text(values, "banner_score_note") == "first to 2 wins");
    CHECK(text(values, "banner_colour").empty());
    CHECK_FALSE(flag(values, "banner_won"));
    CHECK_FALSE(field_flag(place(values, 0), "winner"));
    CHECK(text(values, "match_note") == "Round 3 next");

    // A colour has the most wins of its teams.
    std::vector<LobbyTeamRow> teams = TEAMS;
    teams.at(0).wins = 2;
    shown.teams = teams;
    CHECK(text(lobby_values(shown), "banner_score") == "Red leads, 2 wins");

    // Colours level lead together; with no win yet, nobody leads.
    teams = TEAMS;
    teams.at(1).wins = 1;
    shown.teams = teams;
    CHECK(text(lobby_values(shown), "banner_score") == "Red and Blue lead, 1 win each");
    for (LobbyTeamRow& team : teams) {
        team.wins = 0;
    }
    CHECK(text(lobby_values(shown), "banner_score") == "No wins yet");
    shown.scheme = scheme_needing(1);
    CHECK(text(lobby_values(shown), "banner_score_note") == "first to 1 win");
}

TEST_CASE("once the match is over, the banner names its winner, and the host's START goes back to the lobby", "[app]") {
    LobbyShown shown = host_after_round();
    std::vector<LobbyTeamRow> teams = TEAMS;
    teams.at(0).wins = 2;
    teams.at(2).wins = 2;
    shown.teams = teams;
    std::get<LobbyHosting>(shown.side).stage = HostStage::MATCH_OVER;
    rounds(shown) = {.match_over = true, .played = played(3, RED), .can_go_back = false, .too_old = {}};
    std::vector<LobbyPlayer> players;
    everyone_back(shown, players);
    PageValues values = lobby_values(shown);
    CHECK(text(values, "title") == "Match over");
    CHECK(text(values, "banner_title") == "Red won the match");
    CHECK(text(values, "banner_line") == "Robaki and Krety, Ola's teams, took round 3");
    CHECK(text(values, "banner_score") == "2 of 2");
    CHECK(text(values, "banner_score_note") == "wins");
    CHECK(text(values, "match_note") == "3 rounds played");
    CHECK(text(values, "lock_line") == "Teams, scheme and map open again in the lobby.");
    CHECK(text(values, "start_text") == "BACK TO THE LOBBY");
    // Longer than START's other words, they take a smaller size.
    CHECK(flag(values, "start_long"));
    CHECK(text(values, "start_hint") == "Back to the lobby");
    CHECK(text(values, "start_help") == "Takes everyone back to the lobby for a new match, once everyone is back.");
    CHECK(text(values, "help") == "Takes everyone back to the lobby for a new match.");
    CHECK(text(values, "start_line") == "Everyone is back");
    // A game too old to go back between rounds goes back once the match is
    // over.
    rounds(shown).too_old = {"Zoe"};
    CHECK(text(lobby_values(shown), "start_line") == "Everyone is back");
    rounds(shown).too_old.clear();
    // Nobody is ready once the match is over: everyone is back.
    CHECK(chips(values) == std::vector<std::string>{"Back back", "Back back", "Back back"});
    // START takes a press as everyone can go back; no smaller button, and
    // the host's Say stays.
    CHECK_FALSE(flag(values, "start_on"));
    rounds(shown).can_go_back = true;
    values = lobby_values(shown);
    CHECK(flag(values, "start_on"));
    CHECK_FALSE(flag(values, "back_shows"));
    CHECK(flag(values, "say_shows"));
    CHECK_FALSE(flag(values, "ready_shows"));

    // A single round's: one round played.
    rounds(shown).played = played(1, RED);
    CHECK(text(lobby_values(shown), "match_note") == "1 round played");
    // The match over with no winner, as a single round drawn.
    rounds(shown).played.last.winner_alliance = -1;
    values = lobby_values(shown);
    CHECK(text(values, "banner_title") == "Round 1 was a draw");
    CHECK(text(values, "banner_line") == "The match is over");
}

TEST_CASE(
    "on the end screen the host starts the next round once everyone is back and ready, and can go back to the "
    "lobby",
    "[app]") {
    LobbyShown shown = host_after_round();
    PageValues values = lobby_values(shown);
    CHECK(text(values, "start_text") == "START ROUND 2");
    CHECK_FALSE(flag(values, "start_long"));
    CHECK(text(values, "start_hint") == "Start round 2");
    CHECK(text(values, "start_help") == "Starts round 2 once everyone is back and ready.");
    CHECK(text(values, "help") == "Starts round 2 once everyone is back and ready.");
    CHECK(text(values, "start_line") == "Waiting for Zoe to come back");
    CHECK_FALSE(flag(values, "start_on"));
    CHECK(flag(values, "back_shows"));
    CHECK_FALSE(flag(values, "back_on"));
    CHECK(text(values, "back_help") ==
          "Ends the match here and takes everyone back to the lobby, once everyone is back.");
    // The host's Say shows on the end screen.
    CHECK(flag(values, "say_shows"));
    CHECK(chips(values) == std::vector<std::string>{"Back back", "Back back", "Coming back coming"});
    // Ewa's connection gone: back, and her chip says why, until everyone
    // else is and her row goes. She still counts as here.
    std::vector<LobbyPlayer> lost = PLAYERS;
    lost.at(1).lost = true;
    shown.players = lost;
    PageValues gone = lobby_values(shown);
    CHECK(chips(gone) == std::vector<std::string>{"Back back", "Connection lost lost", "Coming back coming"});
    CHECK(text(gone, "count_note") == "3 here");
    // Ewa left the game and said so: her chip says that instead, and she
    // isn't here.
    lost.at(1).lost = false;
    lost.at(1).left = true;
    shown.players = lost;
    gone = lobby_values(shown);
    CHECK(chips(gone) == std::vector<std::string>{"Back back", "Left left", "Coming back coming"});
    CHECK(text(gone, "count_note") == "2 here");
    shown.players = PLAYERS;
    // From the players' last row Down goes to the host's ready switch, which
    // takes no press until everyone is back.
    const auto& rows = std::get<PageRows>(values.at("rows"));
    CHECK(field(rows.back(), "down") == "#lobby-ready");
    CHECK(text(values, "start_up") == "auto");
    CHECK_FALSE(flag(values, "ready_takes"));

    std::vector<LobbyPlayer> players;
    everyone_back(shown, players);
    rounds(shown).ready_takes = true;
    values = lobby_values(shown);
    CHECK(flag(values, "ready_takes"));
    CHECK(text(values, "start_line") == "Everyone is back. Ewa is ready, Zoe isn't");
    // START takes a press only as the host says it can: once everyone, the
    // host too, is ready.
    CHECK_FALSE(flag(values, "start_on"));
    rounds(shown).can_start = true;
    CHECK(flag(lobby_values(shown), "start_on"));
    rounds(shown).can_start = false;
    // Once everyone is back every ready flag shows, the host's too.
    CHECK(chips(values) == std::vector<std::string>{"Not ready ", "Ready ready", "Not ready "});
    // Everyone back but Zoe's game too old to go back between rounds: the
    // line under the players names her after who is ready, and so does Back
    // to the lobby's help, and Ewa too once hers is.
    rounds(shown).too_old = {"Zoe"};
    values = lobby_values(shown);
    CHECK_FALSE(flag(values, "back_on"));
    CHECK(text(values, "start_line") ==
          "Everyone is back. Ewa is ready, Zoe isn't. Zoe's game is too old to go back to the lobby between rounds");
    CHECK(text(values, "back_help") ==
          "Zoe's game is too old to go back to the lobby between rounds: the match plays to its end.");
    rounds(shown).too_old = {"Ewa", "Zoe"};
    values = lobby_values(shown);
    CHECK(text(values, "start_line") ==
          "Everyone is back. Ewa is ready, Zoe isn't. Ewa's and Zoe's games are too "
          "old to go back to the lobby between rounds");
    CHECK(text(values, "back_help") ==
          "Ewa's and Zoe's games are too old to go back to the lobby between rounds: the match plays to its end.");
    rounds(shown).too_old.clear();
    rounds(shown).can_go_back = true;
    values = lobby_values(shown);
    CHECK(flag(values, "back_on"));
    CHECK(text(values, "back_help") ==
          "Ends the match here and takes everyone back to the lobby, every team's wins cleared.");

    players[2].ready = true;
    CHECK(text(lobby_values(shown), "start_line") == "Everyone else is ready. Ready when you are");
    players[0].ready = true;
    values = lobby_values(shown);
    CHECK(text(values, "start_line") == "Everyone is back and ready");
    CHECK(flag(values, "ready_on"));
    CHECK(chips(values) == std::vector<std::string>{"Ready ready", "Ready ready", "Ready ready"});
    players[0].ready = false;
    players[1].ready = false;
    players[2].ready = false;
    CHECK(text(lobby_values(shown), "start_line") == "Everyone is back. Ewa and Zoe aren't ready yet");
    players[1].nick = "Ewa";
    players.push_back({.nick = "Kuba", .host = false, .ready = true, .back = true});
    players.push_back({.nick = "Iga", .host = false, .ready = true, .back = true});
    shown.players = players;
    CHECK(text(lobby_values(shown), "start_line") == "Everyone is back. Kuba and Iga are ready, Ewa and Zoe aren't");
    players.resize(2);
    players[1].ready = false;
    shown.players = players;
    CHECK(text(lobby_values(shown), "start_line") == "Everyone is back. Ewa isn't ready yet");
    // The host alone.
    players.resize(1);
    shown.players = players;
    CHECK(text(lobby_values(shown), "start_line") == "Everyone is back");

    // Several coming back are named together.
    players = PLAYERS;
    players[1].back = false;
    shown.players = players;
    CHECK(text(lobby_values(shown), "start_line") == "Waiting for Ewa and Zoe to come back");
    // More than three are counted.
    players.push_back({.nick = "Kuba", .host = false, .ready = false, .back = false});
    players.push_back({.nick = "Iga", .host = false, .ready = false, .back = false});
    shown.players = players;
    CHECK(text(lobby_values(shown), "start_line") == "Waiting for 4 players to come back");
}

TEST_CASE(
    "on the host's end screen with too few sides left for the next round, START and the ready switch go, and the page "
    "says why",
    "[app]") {
    LobbyShown shown = host_after_round();
    std::vector<LobbyPlayer> players;
    everyone_back(shown, players);
    PageValues values = lobby_values(shown);
    CHECK(flag(values, "start_shows"));
    CHECK(flag(values, "ready_shows"));

    rounds(shown).next_round_shows = false;
    values = lobby_values(shown);
    CHECK_FALSE(flag(values, "start_shows"));
    CHECK_FALSE(flag(values, "ready_shows"));
    CHECK(flag(values, "back_shows"));
    CHECK(text(values, "start_line") == "Too few sides are left for round 2");
    CHECK(text(values, "help") ==
          "Teams of one colour play as allies, and too few sides have teams left for another round.");
    // Down from the players' last row goes to Back to the lobby, whose help
    // the footer gives once it takes a press.
    const auto& rows = std::get<PageRows>(values.at("rows"));
    CHECK(field(rows.back(), "down") == "#lobby-back");
    rounds(shown).can_go_back = true;
    CHECK(text(lobby_values(shown), "help") ==
          "Teams of one colour play as allies, and too few sides have teams left for another round. Back to the "
          "lobby starts a new match.");
    // While a player is still coming back, the line waits for it first.
    shown.players = PLAYERS;
    CHECK(text(lobby_values(shown), "start_line") == "Waiting for Zoe to come back");
    // Once the match is over, START shows again to go back to the lobby.
    rounds(shown).match_over = true;
    CHECK(flag(lobby_values(shown), "start_shows"));
}

TEST_CASE("a joined player's end screen: ready once everyone is back, and the host's start of the next round",
          "[app]") {
    LobbyShown shown = joined_after_round();
    PageValues values = lobby_values(shown);
    CHECK(text(values, "title") == "Round 1 over");
    CHECK(text(values, "start_line") == "Waiting for Zoe to come back");
    CHECK(text(values, "help") == "Ready opens once everyone is back from the round.");
    CHECK(flag(values, "ready_shows"));
    // The joined player's chat box sends between rounds too.
    CHECK(flag(values, "say_shows"));
    CHECK_FALSE(flag(values, "back_shows"));
    // START is the host's alone.
    CHECK_FALSE(flag(values, "start_shows"));
    CHECK(text(values, "start_text") == "START THE GAME");
    CHECK(text(values, "count_note") == "3 here");
    // Ewa's row is hers.
    const auto& rows = std::get<PageRows>(values.at("rows"));
    CHECK(field(rows[1], "role") == "You");
    CHECK(field(rows.back(), "down") == "#lobby-ready");

    std::vector<LobbyPlayer> players;
    everyone_back(shown, players);
    players[1].ready = false;
    values = lobby_values(shown);
    CHECK(text(values, "start_line") == "Everyone is back. Ready when you are");
    CHECK(text(values, "help") == "Say you're ready for round 2. The host starts it.");
    players[1].ready = true;
    CHECK(text(lobby_values(shown), "start_line") == "Waiting for the host to start round 2");
    std::get<LobbyJoin>(shown.side).start_pending = true;
    values = lobby_values(shown);
    CHECK(text(values, "start_line") == "Ola started round 2. Press Ready to go");
    CHECK(flag(values, "ready_flash"));

    // A player not in the rows waits as one not ready.
    std::get<LobbyJoin>(shown.side).start_pending = false;
    std::get<LobbyJoin>(shown.side).nick = "Nobody";
    CHECK(text(lobby_values(shown), "start_line") == "Everyone is back. Ready when you are");
}

TEST_CASE("a joined player's match-over screen has no ready, and waits for the host to go back to the lobby", "[app]") {
    LobbyShown shown = joined_after_round();
    std::get<LobbyJoin>(shown.side).step = Step::MATCH_OVER;
    rounds(shown).match_over = true;
    PageValues values = lobby_values(shown);
    CHECK(text(values, "title") == "Match over");
    CHECK_FALSE(flag(values, "ready_shows"));
    CHECK(flag(values, "say_shows"));
    CHECK(text(values, "help") == "The host takes everyone back to the lobby for a new match.");
    CHECK(text(values, "start_line") == "Waiting for Zoe to come back");
    const auto& rows = std::get<PageRows>(values.at("rows"));
    CHECK(field(rows.back(), "down") == "none");
    std::vector<LobbyPlayer> players;
    everyone_back(shown, players);
    CHECK(text(lobby_values(shown), "start_line") == "Waiting for the host");
}

TEST_CASE("between rounds the window that asks before leaving says the host's leave closes the game for everyone",
          "[app]") {
    LobbyShown shown = host_after_round();
    PageValues values = lobby_values(shown);
    CHECK(text(values, "leave_title") == "Close the game?");
    CHECK(text(values, "leave_line") == "The match ends here, and every player leaves the game.");
    CHECK(text(values, "leave_text") == "CLOSE THE GAME");
    rounds(shown).match_over = true;
    CHECK(text(lobby_values(shown), "leave_line") == "Every player leaves the game.");

    // A joined player's leave takes it out alone.
    shown = joined_after_round();
    values = lobby_values(shown);
    CHECK(text(values, "leave_title") == "Leave the game?");
    CHECK(text(values, "leave_line") == "The match plays on without you.");
    CHECK(text(values, "leave_text") == "LEAVE THE GAME");
    rounds(shown).match_over = true;
    CHECK(text(lobby_values(shown), "leave_line") == "The others go back to the lobby without you.");
}

TEST_CASE("between rounds the page sets every value the lobby sets", "[app]") {
    // The page sets only the values that changed, so one between rounds
    // left out would keep what the lobby showed.
    LobbyShown lobby = host_after_round();
    lobby.rounds.reset();
    const PageValues in_lobby = lobby_values(lobby);
    for (const LobbyShown& between : {host_after_round(), joined_after_round()}) {
        CHECK(std::ranges::equal(in_lobby | std::views::keys, lobby_values(between) | std::views::keys));
    }
}
