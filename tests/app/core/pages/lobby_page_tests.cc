// SPDX-License-Identifier: GPL-3.0-or-later
#include <bots/bot_place.hh>
#include <pages/lobby_page.hh>
#include <pages/lobby_rounds.hh>

#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/wormnet/hosted_game.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <support/builtin_schemes_program.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using wh::app::BotPlace;
using wh::app::CANCEL_JOIN_ACTION;
using wh::app::hosted_error_text;
using wh::app::line_sent;
using wh::app::line_typed;
using wh::app::lobby_values;
using wh::app::LobbyHosting;
using wh::app::LobbyJoin;
using wh::app::LobbyShown;
using wh::app::password_action;
using wh::rmlui::PageField;
using wh::rmlui::PageFields;
using wh::rmlui::PageRows;
using wh::rmlui::PageValue;
using wh::rmlui::PageValues;
using wh::wormnet::ChatKind;
using wh::wormnet::HostedError;
using wh::wormnet::HostedStatus;
using wh::wormnet::LobbyChatLine;
using wh::wormnet::LobbyPlayer;
using wh::wormnet::LobbyTeamRow;
using End = wh::protocol::lobby::End;
using HostStage = wh::protocol::lobby::HostStage;
using Step = wh::protocol::lobby::Step;

namespace {

const std::vector<LobbyPlayer> PLAYERS{{.nick = "Ola", .host = true, .ready = true},
                                       {.nick = "Ewa", .host = false, .ready = false}};
const std::vector<LobbyTeamRow> TEAMS{
    {.name = "Robaki", .owner = "Ola", .colour = 0, .worms = 4, .handicap = 0, .slot = 0},
    {.name = "Glisty", .owner = "Ewa", .colour = 1, .worms = 1, .handicap = 1, .slot = 1},
    {.name = "Dzdzownice", .owner = "Ewa", .colour = 1, .worms = 8, .handicap = -1, .slot = 2},
    {.name = "Kret", .owner = "Ola", .colour = 5, .worms = 3, .handicap = 0, .slot = 3},
};
const std::vector<LobbyChatLine> CHAT{
    {.kind = ChatKind::EVERYONE, .from = "Ewa", .to = "", .text = "hello"},
    {.kind = ChatKind::ACTION, .from = "Ewa", .to = "", .text = "Ewa waves"},
    {.kind = ChatKind::PRIVATE, .from = "Ewa", .to = "", .text = "psst"},
    {.kind = ChatKind::SENT_PRIVATE, .from = "Ola", .to = "Ewa", .text = "later"},
    {.kind = ChatKind::SENT_PRIVATE, .from = "Ola", .to = "", .text = "Ewa hi"},
};

// `scheme` as a lobby holds it, its quick options stepped since when
// `stepped`.
wh::protocol::lobby::HostedScheme hosted(const wh::game::MatchScheme& scheme, bool stepped) {
    wh::protocol::lobby::HostedScheme held{.builtin = scheme.builtin(), .modified = stepped, .body = {}};
    std::ranges::copy(scheme.bytes(), held.body.begin());
    return held;
}

LobbyShown shown(HostedStatus status) {
    return {.name = "Ola's game",
            .room = "#AnythingGoes",
            .host = "Ola",
            .players = PLAYERS,
            .teams = TEAMS,
            .can_add = false,
            .chat = CHAT,
            .scheme = hosted(wh::game::MatchScheme(wh::assets::test::made_builtin_schemes()), false),
            .map = "Junk",
            .side = LobbyHosting{.status = status,
                                 .error = HostedError::NONE,
                                 .server_message = {},
                                 .proxy_lost = false,
                                 .listed_at = {},
                                 .most_players = 7,
                                 .open_team = std::nullopt,
                                 .typed = "Caf\u00e9?",
                                 .start = {}}};
}

// The host's side of `lobby`.
LobbyHosting& hosting(LobbyShown& lobby) { return std::get<LobbyHosting>(lobby.side); }

// A join at `step`, by `nick`, with nothing typed in Say and the ready
// switch taking no press.
LobbyJoin joined_at(Step step, std::string_view nick = "Ewa", End end = End::NONE) {
    return {.step = step,
            .end = end,
            .nick = nick,
            .typed = {},
            .ready_takes = false,
            .start_pending = false,
            .password_asked = false,
            .password = {},
            .password_left_ms = std::nullopt,
            .password_sent = false,
            .country = {}};
}

// Where Left and Down go from a place.
struct PlaceWays {
    std::string_view left;
    std::string_view down;
};

// A team's name, line and handicap mark as its place shows them.
struct PlaceTexts {
    std::string_view name;
    std::string_view line;
    std::string_view handicap;
};

// A place's wins in the lobby, where none show.
PageFields no_wins() {
    PageFields fields{{"wins", std::string()}, {"pips", false}, {"winner", false}};
    for (std::size_t pip = 0; pip < wh::app::PIP_SLOTS; ++pip) {
        fields.emplace(std::format("pip_{}", pip), std::string());
    }

    return fields;
}

// A team's place; its team's slot is its place, as in TEAMS.
PageFields place(std::string_view id, PlaceTexts texts, std::string_view colour, PlaceWays ways) {
    PageFields fields{{"id", std::string(id)},
                      {"filled", true},
                      {"add", false},
                      {"about", std::string("team")},
                      {"open", false},
                      {"action", std::format("lobby:team:{}:open", id.substr(id.find('-') + 1))},
                      {"name", std::string(texts.name)},
                      {"line", std::string(texts.line)},
                      {"handicap", std::string(texts.handicap)},
                      {"colour", std::string(colour)},
                      {"left", std::string(ways.left)},
                      {"down", std::string(ways.down)}};
    fields.merge(no_wins());
    return fields;
}

PageFields free_place(std::string_view id, PlaceWays ways) {
    PageFields fields = place(id, {}, "", ways);
    fields["filled"] = false;
    fields["action"] = std::string();
    return fields;
}

PageFields add_place(std::string_view id, PlaceWays ways) {
    PageFields fields = free_place(id, ways);
    fields["add"] = true;
    fields["about"] = std::string("add-team");
    fields["action"] = std::string("match:add-team");
    return fields;
}

std::string text(const PageValues& values, const std::string& name) { return std::get<std::string>(values.at(name)); }

bool flag(const PageValues& values, const std::string& name) { return std::get<bool>(values.at(name)); }

}  // namespace

TEST_CASE("the lobby lists its players, the host's row first, and who is ready", "[app]") {
    const PageValues values = lobby_values(shown(HostedStatus::OPEN));
    CHECK(values.at("rows") == PageValue{PageRows{PageFields{{"id", std::string("player-0")},
                                                             {"action", std::string()},
                                                             {"sound", std::string("refused")},
                                                             {"shows", std::string("lobby.about=player")},
                                                             {"nick", std::string("Ola")},
                                                             {"role", std::string("Host · you")},
                                                             {"chip", std::string("ready")},
                                                             {"state", std::string("Ready")},
                                                             {"right", std::string("#team-0")},
                                                             {"down", std::string("auto")}},
                                                  PageFields{{"id", std::string("player-1")},
                                                             {"action", std::string("lobby:ask-remove:Ewa")},
                                                             {"sound", std::string("click")},
                                                             {"shows", std::string("lobby.about=guest")},
                                                             {"nick", std::string("Ewa")},
                                                             {"role", std::string()},
                                                             {"chip", std::string()},
                                                             {"state", std::string("Not ready")},
                                                             {"right", std::string("#team-1")},
                                                             {"down", std::string("#lobby-ready")}}}});
    CHECK(text(values, "name") == "Ola's game");
    CHECK(text(values, "count_note") == "2 here, up to 7");
    CHECK(text(values, "back_hint") == "Close the game");
    CHECK(flag(values, "hosting"));
}

TEST_CASE("in the host's lobby another player's row asks to send the player away, and no row does once started",
          "[app]") {
    const auto asks = [](const LobbyShown& lobby) {
        std::vector<std::string> actions;
        for (const PageFields& row : std::get<PageRows>(lobby_values(lobby).at("rows"))) {
            actions.push_back(std::get<std::string>(row.at("action")));
        }

        return actions;
    };

    CHECK(asks(shown(HostedStatus::OPEN)) == std::vector<std::string>{"", "lobby:ask-remove:Ewa"});
    LobbyShown started = shown(HostedStatus::STARTED);
    hosting(started).stage = HostStage::PLAYING;
    CHECK(asks(started) == std::vector<std::string>{"", ""});
    LobbyShown between = shown(HostedStatus::STARTED);
    hosting(between).stage = HostStage::END_SCREEN;
    CHECK(asks(between) == std::vector<std::string>{"", ""});
    // A player who joined sends nobody away.
    LobbyShown joined = shown(HostedStatus::OPEN);
    joined.side = joined_at(Step::LOBBY);
    CHECK(asks(joined) == std::vector<std::string>{"", ""});

    CHECK(wh::app::player_asked_away("lobby:ask-remove:Jan:2") == "Jan:2");
    const std::string_view other =
        GENERATE(as<std::string_view>{}, "lobby:ask-remove", "lobby:remove-player", "lobby:ready");
    CAPTURE(other);
    CHECK_FALSE(wh::app::player_asked_away(other).has_value());
}

TEST_CASE("the lobby's teams fill its six places down the left column, then the right, each with its owner", "[app]") {
    LobbyShown four = shown(HostedStatus::OPEN);
    // A colour past the six has no swatch, and a team with no owner named
    // has its worms alone on its line.
    const std::vector<LobbyTeamRow> teams{
        TEAMS[0], TEAMS[1], TEAMS[2], {.name = "Kret", .owner = "", .colour = 6, .worms = 3, .handicap = 0, .slot = 3}};
    four.teams = teams;
    const PageValues values = lobby_values(four);
    CHECK(text(values, "team_note") == "4 of 6");
    CHECK(values.at("left_places") ==
          PageValue{PageRows{place("team-0", {.name = "Robaki", .line = "Ola · 4 worms", .handicap = ""}, "team-0",
                                   {.left = "#player-0", .down = "auto"}),
                             place("team-1", {.name = "Glisty", .line = "Ewa · 1 worm", .handicap = "+25%"}, "team-1",
                                   {.left = "#player-1", .down = "auto"}),
                             place("team-2", {.name = "Dzdzownice", .line = "Ewa · 8 worms", .handicap = "-25%"},
                                   "team-1", {.left = "#player-1", .down = "none"})}});
    // Down from a column's last team goes nowhere, not past its free places.
    CHECK(values.at("right_places") ==
          PageValue{PageRows{place("team-3", {.name = "Kret", .line = "3 worms", .handicap = ""}, "",
                                   {.left = "auto", .down = "none"}),
                             free_place("team-4", {.left = "auto", .down = "none"}),
                             free_place("team-5", {.left = "auto", .down = "none"})}});
    CHECK(text(values, "match_left") == "auto");

    // With no teams every place is free, and the players' rows and the Match
    // panel's go to each other.
    four.teams = {};
    const PageValues none = lobby_values(four);
    CHECK(text(none, "team_note") == "0 of 6");
    CHECK(none.at("left_places") == PageValue{PageRows{free_place("team-0", {.left = "#player-0", .down = "none"}),
                                                       free_place("team-1", {.left = "#player-1", .down = "none"}),
                                                       free_place("team-2", {.left = "#player-1", .down = "none"})}});
    CHECK(text(none, "match_left") == "#player-0");
    CHECK(std::get<std::string>(std::get<PageRows>(none.at("rows")).back().at("right")) == "#match-scheme");
}

TEST_CASE("while the host can bring a team, the lobby's first free place is Add your team, which the keys reach",
          "[app]") {
    LobbyShown two = shown(HostedStatus::OPEN);
    const std::vector<LobbyTeamRow> teams(TEAMS.begin(), TEAMS.begin() + 2);
    two.teams = teams;
    two.can_add = true;
    const PageValues values = lobby_values(two);
    CHECK(text(values, "team_note") == "2 of 6");
    CHECK(values.at("left_places") ==
          PageValue{PageRows{place("team-0", {.name = "Robaki", .line = "Ola · 4 worms", .handicap = ""}, "team-0",
                                   {.left = "#player-0", .down = "auto"}),
                             place("team-1", {.name = "Glisty", .line = "Ewa · 1 worm", .handicap = "+25%"}, "team-1",
                                   {.left = "#player-1", .down = "auto"}),
                             add_place("team-2", {.left = "#player-1", .down = "none"})}});
    CHECK(values.at("right_places") == PageValue{PageRows{free_place("team-3", {.left = "auto", .down = "none"}),
                                                          free_place("team-4", {.left = "auto", .down = "none"}),
                                                          free_place("team-5", {.left = "auto", .down = "none"})}});
    CHECK(wh::app::lobby_team_id(2) == "team-2");

    // With none in, it is the first place, which the players and the Match
    // panel go to.
    two.teams = {};
    const PageValues none = lobby_values(two);
    CHECK(std::get<PageRows>(none.at("left_places")).front() ==
          add_place("team-0", {.left = "#player-0", .down = "none"}));
    CHECK(text(none, "match_left") == "auto");
    CHECK(std::get<std::string>(std::get<PageRows>(none.at("rows")).front().at("right")) == "#team-0");

    // In the right column, below the left one's three.
    two.teams = TEAMS;
    const PageValues four = lobby_values(two);
    CHECK(std::get<PageRows>(four.at("right_places")).at(1) == add_place("team-4", {.left = "auto", .down = "none"}));
    CHECK(std::get<std::string>(std::get<PageRows>(four.at("right_places")).front().at("down")) == "auto");

    // Not while the host can't.
    two.can_add = false;
    CHECK(std::get<PageRows>(lobby_values(two).at("right_places")).at(1) ==
          free_place("team-4", {.left = "auto", .down = "none"}));

    // Nor once six teams fill the places.
    std::vector<LobbyTeamRow> six = TEAMS;
    six.push_back({.name = "Mrowki", .owner = "Ewa", .colour = 2, .worms = 3, .handicap = 0, .slot = 4});
    six.push_back({.name = "Zuki", .owner = "Ola", .colour = 3, .worms = 3, .handicap = 0, .slot = 5});
    two.teams = six;
    two.can_add = true;
    const PageValues full = lobby_values(two);
    CHECK(text(full, "team_note") == "6 of 6");
    for (const std::string_view column : {"left_places", "right_places"}) {
        for (const PageFields& fields : std::get<PageRows>(full.at(std::string(column)))) {
            CHECK(fields.at("filled") == PageField{true});
            CHECK(fields.at("add") == PageField{false});
        }
    }
}

TEST_CASE("the lobby's open team shows its colour, worms and handicap, and Down from each column's last goes there",
          "[app]") {
    LobbyShown shown_open = shown(HostedStatus::OPEN);
    const PageValues closed = lobby_values(shown_open);
    CHECK_FALSE(flag(closed, "team_open"));
    CHECK(text(closed, "open_row") == "auto");
    CHECK(text(closed, "open_name").empty());

    // Glisty, the second, open: one worm, and a quarter more energy.
    hosting(shown_open).open_team = std::size_t{1};
    const PageValues values = lobby_values(shown_open);
    CHECK(flag(values, "team_open"));
    CHECK(text(values, "open_row") == "#team-1");
    CHECK(text(values, "open_name") == "Glisty");
    CHECK(text(values, "open_colour") == "Blue");
    CHECK(text(values, "open_worms") == "1");
    CHECK(flag(values, "fewest_worms"));
    CHECK_FALSE(flag(values, "most_worms"));
    CHECK(text(values, "open_handicap") == "+25% energy");
    const PageRows left = std::get<PageRows>(values.at("left_places"));
    CHECK(std::get<bool>(left[1].at("open")));
    CHECK_FALSE(std::get<bool>(left[0].at("open")));
    CHECK(std::get<std::string>(left[0].at("down")) == "auto");
    CHECK(std::get<std::string>(left[2].at("down")) == "#lobby-team-colour");
    const PageRows right = std::get<PageRows>(values.at("right_places"));
    CHECK(std::get<std::string>(right[0].at("down")) == "#lobby-team-colour");
    CHECK(std::get<std::string>(right[2].at("down")) == "#lobby-team-colour");

    // Dzdzownice: eight worms, the most, and a quarter less.
    hosting(shown_open).open_team = std::size_t{2};
    const PageValues most = lobby_values(shown_open);
    CHECK(text(most, "open_worms") == "8");
    CHECK_FALSE(flag(most, "fewest_worms"));
    CHECK(flag(most, "most_worms"));
    CHECK(text(most, "open_handicap") == "-25% energy");
    CHECK(text(most, "open_colour") == "Blue");

    // A place past the teams opens none.
    hosting(shown_open).open_team = std::size_t{4};
    CHECK_FALSE(flag(lobby_values(shown_open), "team_open"));
}

TEST_CASE("the lobby's Teams controls ask for Match setup's steps, a team by its slot", "[app]") {
    using wh::app::lobby_team_step;
    using wh::app::TeamChange;
    using wh::app::TeamStep;
    using wh::match_setup::StepWay;
    CHECK(lobby_team_step("lobby:team:4:open") == TeamStep{.change = TeamChange::OPEN, .team = 4, .way = StepWay::UP});
    CHECK(lobby_team_step("lobby:team:colour:down") ==
          TeamStep{.change = TeamChange::COLOUR, .team = 0, .way = StepWay::DOWN});
    CHECK(lobby_team_step("lobby:team:worms:up") ==
          TeamStep{.change = TeamChange::WORMS, .team = 0, .way = StepWay::UP});
    CHECK(lobby_team_step("lobby:team:handicap:up") ==
          TeamStep{.change = TeamChange::HANDICAP, .team = 0, .way = StepWay::UP});
    CHECK(lobby_team_step("lobby:team:remove") ==
          TeamStep{.change = TeamChange::REMOVE, .team = 0, .way = StepWay::UP});
    const std::string_view other =
        GENERATE(as<std::string_view>{}, "team:4:open", "lobby:say:x", "lobby:team:", "lobby:team:x:open",
                 "lobby:team:colour:left", "match:add-team");
    CAPTURE(other);
    CHECK_FALSE(lobby_team_step(other).has_value());
}

TEST_CASE("the open team's controls are Colour to Take out, and its row isn't one of them", "[app]") {
    for (const std::string_view id :
         {"lobby-team-colour", "lobby-team-worms", "lobby-team-handicap", "lobby-team-remove"}) {
        CAPTURE(id);
        CHECK(wh::app::open_team_control(id));
    }
    for (const std::string_view id : {"team-1", "lobby-team", "lobby-say", ""}) {
        CAPTURE(id);
        CHECK_FALSE(wh::app::open_team_control(id));
    }
}

TEST_CASE("Right from the lobby's players goes to the team beside each, the last team below it", "[app]") {
    LobbyShown two = shown(HostedStatus::OPEN);
    const std::vector<LobbyPlayer> players(3, {.nick = "Ewa", .host = false, .ready = false});
    two.players = players;
    const std::vector<LobbyTeamRow> teams(TEAMS.begin(), TEAMS.begin() + 2);
    two.teams = teams;
    const PageRows rows = std::get<PageRows>(lobby_values(two).at("rows"));
    REQUIRE(rows.size() == 3);
    CHECK(std::get<std::string>(rows[0].at("right")) == "#team-0");
    CHECK(std::get<std::string>(rows[1].at("right")) == "#team-1");
    CHECK(std::get<std::string>(rows[2].at("right")) == "#team-1");
}

TEST_CASE("the lobby's chat names who said each line, an action in its sender's words, the host's private line whom to",
          "[app]") {
    const PageValues values = lobby_values(shown(HostedStatus::OPEN));
    const auto line = [](std::string_view kind, std::string_view from, std::string_view to, std::string_view said) {
        return PageFields{{"kind", std::string(kind)},
                          {"from", std::string(from)},
                          {"to", std::string(to)},
                          {"text", std::string(said)}};
    };
    CHECK(values.at("chat_lines") == PageValue{PageRows{
                                         line("everyone", "Ewa", "", "hello"),
                                         line("action", "", "", "Ewa waves"),
                                         line("private", "Ewa", "", "psst"),
                                         line("sent-private", "Ola", "Ewa", "later"),
                                         // Sent with two spaces, to nobody.
                                         line("sent-private", "Ola", "", "Ewa hi"),
                                     }});
    CHECK_FALSE(std::get<bool>(values.at("no_chat")));

    LobbyShown quiet = shown(HostedStatus::OPEN);
    quiet.chat = {};
    CHECK(std::get<bool>(lobby_values(quiet).at("no_chat")));
}

TEST_CASE("the lobby's Say shows the line typed, and takes as much as WA.exe's chat box", "[app]") {
    const PageValues values = lobby_values(shown(HostedStatus::OPEN));
    CHECK(text(values, "typed") == "Caf\u00e9?");
    CHECK(text(values, "say_length") == "500");
}

TEST_CASE("Say's actions carry its line as it is typed and as Enter sends it", "[app]") {
    CHECK(line_typed("lobby:say:gg: again?") == "gg: again?");
    CHECK(line_typed("lobby:say:") == "");
    CHECK(line_typed("lobby:send:gg") == std::nullopt);
    CHECK(line_sent("lobby:send:/me waves") == "/me waves");
    CHECK(line_sent("lobby:say:gg") == std::nullopt);
    CHECK(line_sent("lobby:chat") == std::nullopt);
}

TEST_CASE("the lobby's Match panel shows its scheme as Match setup does, and its map", "[app]") {
    LobbyShown stepped = shown(HostedStatus::OPEN);
    CHECK(text(lobby_values(stepped), "scheme_name") == "Intermediate");
    wh::game::MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    scheme.step_quick_option(wh::match_setup::QuickOption::TURN_TIME, wh::match_setup::StepWay::UP,
                             wh::match_setup::StepEnds::STOP);
    stepped.scheme = hosted(scheme, true);
    const PageValues values = lobby_values(stepped);
    CHECK(text(values, "scheme_name") == "Intermediate *");
    CHECK(text(values, "turn_time") == "60 s");
    CHECK(text(values, "round_time") == "20 min");
    CHECK(text(values, "wins") == "2");
    CHECK(text(values, "worm_select") == "On");
    CHECK(text(values, "worm_energy") == "100");
    CHECK(text(values, "placing_worms") == "Automatic");
    CHECK(text(values, "map_name") == "Junk");
}

TEST_CASE("the host's Map row opens the Map window while the lobby takes changes, and no other player's does",
          "[app]") {
    CHECK(text(lobby_values(shown(HostedStatus::OPEN)), "map_action") == "lobby:map");
    CHECK(text(lobby_values(shown(HostedStatus::LISTING)), "map_action").empty());
    LobbyShown started = shown(HostedStatus::STARTED);
    hosting(started).stage = HostStage::PLAYING;
    CHECK(text(lobby_values(started), "map_action").empty());
    // Between rounds the map stays as the match plays it.
    LobbyShown between = shown(HostedStatus::STARTED);
    between.rounds = wh::app::LobbyRounds{.match_over = false,
                                          .played = {},
                                          .can_go_back = false,
                                          .too_old = {},
                                          .ready_takes = false,
                                          .can_start = false,
                                          .next_round_shows = true};
    CHECK(text(lobby_values(between), "map_action").empty());
    LobbyShown joined = shown(HostedStatus::OPEN);
    joined.side = joined_at(Step::LOBBY);
    CHECK(text(lobby_values(joined), "map_action").empty());
}

TEST_CASE("the host's Map row names its own map file so, and a joined player's leaves it blank, as WA.exe's does",
          "[app]") {
    LobbyShown own = shown(HostedStatus::OPEN);
    own.map = "";
    CHECK(text(lobby_values(own), "map_name") == "Your map");
    LobbyShown joined = own;
    joined.side = joined_at(Step::LOBBY);
    CHECK(text(lobby_values(joined), "map_name").empty());
}

TEST_CASE("the lobby's status line follows the game to WormNET, and says when it is open", "[app]") {
    const auto [status, dot, line, help, findable] =
        GENERATE(std::tuple{HostedStatus::REACHING_PROXY, "waiting", "Reaching the WormNAT2 proxy…",
                            "The game opens on WormNET in a moment.", false},
                 std::tuple{HostedStatus::LISTING, "waiting", "Listing the game in #AnythingGoes…",
                            "The game opens on WormNET in a moment.", false},
                 // Open, the page says where players find it.
                 std::tuple{HostedStatus::OPEN, "up", "Open in #AnythingGoes", "", true});
    CAPTURE(status);
    const PageValues values = lobby_values(shown(status));
    CHECK(text(values, "dot") == dot);
    CHECK(text(values, "status") == line);
    CHECK(text(values, "help") == help);
    CHECK(flag(values, "findable") == findable);
    CHECK_FALSE(flag(values, "local"));
    CHECK_FALSE(flag(values, "direct"));
    CHECK_FALSE(flag(values, "listed_privately"));
    CHECK(text(values, "room") == "#AnythingGoes");
    CHECK(text(values, "count_note") == "2 here, up to 7");
    CHECK(text(values, "back_hint") == "Close the game");
}

TEST_CASE("the lobby of a game hosted directly says the address it is open at, where players connect", "[app]") {
    LobbyShown direct = shown(HostedStatus::OPEN);
    hosting(direct).listed_at = "203.0.113.7";
    const PageValues values = lobby_values(direct);
    CHECK(text(values, "status") == "Open in #AnythingGoes at 203.0.113.7");
    CHECK(flag(values, "direct"));
    CHECK(flag(values, "findable"));
    CHECK_FALSE(flag(values, "listed_privately"));

    // Listed at a private address, as from behind a router, it says only
    // players on this network can reach it.
    for (const char* address : {"192.168.1.5", "10.0.0.7", "172.16.4.2", "169.254.0.9"}) {
        hosting(direct).listed_at = address;
        const PageValues listed_privately = lobby_values(direct);
        CHECK(text(listed_privately, "status") ==
              std::format("Open in #AnythingGoes at {}: only your network can reach it", address));
        CHECK(flag(listed_privately, "listed_privately"));
    }

    hosting(direct).status = HostedStatus::LISTING;
    CHECK(text(lobby_values(direct), "status") == "Listing the game in #AnythingGoes…");
}

TEST_CASE("the lobby of a game on the local network says it is open there", "[app]") {
    // A game with no room is on the local network.
    LobbyShown local = shown(HostedStatus::OPEN);
    local.room = std::nullopt;
    const PageValues values = lobby_values(local);
    CHECK(text(values, "dot") == "up");
    CHECK(text(values, "status") == "Open on your local network");
    CHECK(text(values, "help").empty());
    CHECK(flag(values, "findable"));
    CHECK(flag(values, "local"));
    CHECK(text(values, "room").empty());
    CHECK(text(values, "count_note") == "2 here, up to 7");
    CHECK(text(values, "back_hint") == "Close the game");
}

TEST_CASE("the lobby says when the proxy left, that nobody more can join, and how to let more in", "[app]") {
    LobbyShown lost = shown(HostedStatus::OPEN);
    hosting(lost).proxy_lost = true;
    const PageValues values = lobby_values(lost);
    CHECK(text(values, "dot") == "down");
    CHECK(text(values, "status") == "The WormNAT2 proxy left: nobody more can join.");
    CHECK(text(values, "help") == "The players in stay. To let more in, close the game and host it again.");
    // Nor does the footer say where players find the game.
    CHECK_FALSE(flag(values, "findable"));
    CHECK(text(values, "back_hint") == "Close the game");
}

TEST_CASE("the host's ready switch shows whether the host is ready, and takes a press once a team is in", "[app]") {
    LobbyShown lobby = shown(HostedStatus::OPEN);
    const bool teams = GENERATE(false, true);
    hosting(lobby).start.teams = teams;
    const PageValues values = lobby_values(lobby);
    CHECK(flag(values, "ready_on"));
    CHECK(flag(values, "ready_takes") == teams);
    CHECK(text(values, "ready_up") == "#player-1");

    const std::vector<LobbyPlayer> unready{{.nick = "Ola", .host = true, .ready = false}};
    lobby.players = unready;
    CHECK_FALSE(flag(lobby_values(lobby), "ready_on"));

    // Until the game is open, and once it started, the switch takes none.
    hosting(lobby).status = GENERATE(HostedStatus::LISTING, HostedStatus::STARTED);
    hosting(lobby).stage = HostStage::PLAYING;
    CHECK_FALSE(flag(lobby_values(lobby), "ready_takes"));
}

TEST_CASE("Add a bot shows under the host's players in a lobby of WORMHEAD rules, and the keys reach it", "[app]") {
    LobbyShown lobby = shown(HostedStatus::OPEN);
    const PageValues without = lobby_values(lobby);
    CHECK_FALSE(flag(without, "bot_shows"));
    CHECK_FALSE(flag(without, "bot_on"));
    CHECK(text(without, "bot_help").empty());
    CHECK_FALSE(wh::app::shows_add_bot(without));
    CHECK_FALSE(wh::app::shows_add_bot({}));

    hosting(lobby).bot_place = BotPlace::FREE;
    const PageValues with = lobby_values(lobby);
    CHECK(flag(with, "bot_shows"));
    CHECK(flag(with, "bot_on"));
    CHECK(wh::app::shows_add_bot(with));
    // Down from the last player goes there, and Up from there back; Up from
    // the ready switch goes there too.
    const PageRows& rows = std::get<PageRows>(with.at("rows"));
    CHECK(std::get<std::string>(rows.front().at("down")) == "auto");
    CHECK(std::get<std::string>(rows.back().at("down")) == "#lobby-add-bot");
    CHECK(text(with, "bot_up") == "#player-1");
    CHECK(text(with, "ready_up") == "#lobby-add-bot");

    // A player who joined adds none.
    lobby.side = joined_at(Step::LOBBY);
    CHECK_FALSE(wh::app::shows_add_bot(lobby_values(lobby)));
}

TEST_CASE("Add a bot stays, off, while the lobby has no place for one, and the footer says why", "[app]") {
    LobbyShown lobby = shown(HostedStatus::OPEN);
    const auto [place, help] =
        GENERATE(table<BotPlace, std::string_view>({{BotPlace::TURNS, "simultaneous turns only"},
                                                    {BotPlace::FULL, "no place for one more team"},
                                                    {BotPlace::CLOSED, "close the game and host it again"}}));
    CAPTURE(help);
    hosting(lobby).bot_place = place;
    const PageValues values = lobby_values(lobby);
    CHECK(flag(values, "bot_shows"));
    CHECK_FALSE(flag(values, "bot_on"));
    CHECK_THAT(text(values, "bot_help"), ContainsSubstring(std::string(help)));
}

TEST_CASE("with a bot in, START says that bots play simultaneous turns only while the scheme asks for others",
          "[app]") {
    LobbyShown lobby = shown(HostedStatus::OPEN);
    hosting(lobby).start.teams = true;
    hosting(lobby).bot_place = BotPlace::TURNS;
    const auto line = [&lobby] { return text(lobby_values(lobby), "start_line"); };
    CHECK(line() == "Waiting for Ewa");
    hosting(lobby).bots = true;
    CHECK(line() == "Bots play simultaneous turns only");
    hosting(lobby).bot_place = BotPlace::FREE;
    CHECK(line() == "Waiting for Ewa");
}

TEST_CASE("START says what it waits for: a team, the players not ready, or the players who can't play", "[app]") {
    LobbyShown lobby = shown(HostedStatus::OPEN);
    const std::vector<LobbyPlayer> three{{.nick = "Ola", .host = true, .ready = false},
                                         {.nick = "Ewa", .host = false, .ready = true},
                                         {.nick = "Zo\u00eb", .host = false, .ready = false},
                                         {.nick = "Kuba", .host = false, .ready = false}};
    lobby.players = three;
    const auto line = [&lobby] { return text(lobby_values(lobby), "start_line"); };
    const auto on = [&lobby] { return flag(lobby_values(lobby), "start_on"); };

    CHECK(line() == "Waiting for a team");
    CHECK_FALSE(on());

    hosting(lobby).start.teams = true;
    CHECK(line() == "Waiting for you, Zo\u00eb and Kuba");
    // More than three are counted.
    std::vector<LobbyPlayer> full = three;
    full.push_back({.nick = "Iga", .host = false, .ready = false});
    lobby.players = full;
    CHECK(line() == "Waiting for you and 3 others");
    full.push_back({.nick = "Jan", .host = false, .ready = false});
    lobby.players = std::span(full).subspan(1);
    CHECK(line() == "Waiting for 4 players");
    lobby.players = std::span(three).subspan(1, 2);
    CHECK(line() == "Waiting for Zo\u00eb");
    CHECK_FALSE(on());

    // A player whose game has not confirmed new rules can't be ready, so the
    // line names what holds the start instead of the switch.
    hosting(lobby).start.rules_unanswered = {"Zo\u00eb"};
    CHECK(line() == "Zo\u00eb has not confirmed the new rules yet");
    hosting(lobby).start.rules_unanswered = {"Ewa", "Zo\u00eb"};
    CHECK(line() == "Ewa and Zo\u00eb have not confirmed the new rules yet");
    CHECK_FALSE(on());
    hosting(lobby).start.rules_unanswered.clear();
    CHECK(line() == "Waiting for Zo\u00eb");

    // The players who can't play are named only once everyone is ready, as
    // WA.exe writes its reasons only then; so is the version conflict.
    hosting(lobby).start.unplayable = {{.nick = "Ewa", .map = true, .scheme = false},
                                       {.nick = "Zo\u00eb", .map = false, .scheme = true},
                                       {.nick = "Kuba", .map = true, .scheme = true}};
    hosting(lobby).start.version_conflict = true;
    CHECK(line() == "Waiting for Zo\u00eb");
    hosting(lobby).start.version_conflict = false;

    hosting(lobby).start.ready = true;
    CHECK(line() ==
          "Ewa can't play this map, Zo\u00eb can't play this scheme, Kuba can't play this map or this "
          "scheme");
    CHECK_FALSE(on());

    hosting(lobby).start.unplayable.clear();
    hosting(lobby).start.version_conflict = true;
    CHECK(line() == "A player of version 3.6.28 can't play with older versions");
    CHECK_FALSE(on());

    // A player with several teams is named as soon as there is one, before
    // anyone is ready: simultaneous turns play one team each.
    hosting(lobby).start.several_teams = {"Zo\u00eb"};
    CHECK(line() == "Zo\u00eb has more than one team: simultaneous turns play one team each");
    hosting(lobby).start.ready = false;
    hosting(lobby).start.several_teams = {"Zo\u00eb", "Kuba"};
    CHECK(line() == "Zo\u00eb and Kuba have more than one team: simultaneous turns play one team each");
    CHECK_FALSE(on());

    // The host reads the line, so the host's own row is "You".
    lobby.players = three;
    hosting(lobby).start.several_teams = {"Ola"};
    CHECK(line() == "You have more than one team: simultaneous turns play one team each");
    hosting(lobby).start.several_teams = {"Ola", "Kuba"};
    CHECK(line() == "You and Kuba have more than one team: simultaneous turns play one team each");
    lobby.players = std::span(three).subspan(1, 2);
    hosting(lobby).start.several_teams.clear();
    hosting(lobby).start.ready = true;

    // START is on as the lobby's own rule says.
    hosting(lobby).start.version_conflict = false;
    CHECK(line() == "Everyone is ready");
    CHECK_FALSE(on());
    hosting(lobby).start.startable = true;
    CHECK(on());

    // The host alone may start without being ready, as in WA.exe.
    lobby.players = std::span(three).first(1);
    CHECK(line() == "You can start on your own");
    CHECK(on());
}

TEST_CASE("START waits for nothing until the game is open, and is off once it started", "[app]") {
    LobbyShown lobby = shown(GENERATE(HostedStatus::REACHING_PROXY, HostedStatus::STARTED, HostedStatus::FAILED));
    hosting(lobby).stage = HostStage::PLAYING;
    hosting(lobby).start = {.teams = true,
                            .ready = true,
                            .unplayable = {},
                            .version_conflict = false,
                            .several_teams = {},
                            .rules_unanswered = {},
                            .startable = true};
    const PageValues values = lobby_values(lobby);
    CHECK(text(values, "start_line").empty());
    CHECK_FALSE(flag(values, "start_on"));
}

TEST_CASE("a game that started says so, and how to let the players go", "[app]") {
    LobbyShown started = shown(HostedStatus::STARTED);
    hosting(started).stage = HostStage::PLAYING;
    const PageValues values = lobby_values(started);
    CHECK(text(values, "dot") == "up");
    CHECK(text(values, "status") == "The game started.");
    CHECK(text(values, "help") == "Close the game to let the players go.");
    CHECK_FALSE(flag(values, "findable"));
    CHECK(text(values, "back_hint") == "Close the game");
    CHECK_FALSE(flag(values, "ready_takes"));
}

TEST_CASE("back in the lobby from a match, the game takes changes and starts again, and nobody new joins", "[app]") {
    LobbyShown back = shown(HostedStatus::STARTED);
    hosting(back).start = {.teams = true,
                           .ready = true,
                           .unplayable = {},
                           .version_conflict = false,
                           .several_teams = {},
                           .rules_unanswered = {},
                           .startable = true};
    const PageValues values = lobby_values(back);
    CHECK(text(values, "dot") == "up");
    CHECK(text(values, "status") == "Back in the lobby: nobody new can join");
    CHECK(text(values, "help") == "To let more players in, close the game and host it again.");
    CHECK_FALSE(flag(values, "findable"));
    CHECK(flag(values, "ready_takes"));
    CHECK(flag(values, "start_on"));
    CHECK(text(values, "start_line") == "Everyone is ready");
    CHECK(text(values, "start_text") == "START THE GAME");
    CHECK_FALSE(flag(values, "start_long"));
    const PageRows& left = std::get<PageRows>(values.at("left_places"));
    CHECK(std::get<std::string>(left.front().at("action")) == "lobby:team:0:open");
}

TEST_CASE("once the game started, a team's row asks for nothing, as no team changes", "[app]") {
    LobbyShown started = shown(HostedStatus::STARTED);
    hosting(started).stage = GENERATE(HostStage::PLAYING, HostStage::ENDED);
    const PageValues values = lobby_values(started);
    const PageRows& left = std::get<PageRows>(values.at("left_places"));
    REQUIRE(std::get<bool>(left.front().at("filled")));
    for (const std::string column : {"left_places", "right_places"}) {
        for (const PageFields& place : std::get<PageRows>(values.at(column))) {
            CHECK(std::get<std::string>(place.at("action")).empty());
        }
    }
}

TEST_CASE("until the lobby opens, the host is in it alone", "[app]") {
    LobbyShown listing = shown(HostedStatus::LISTING);
    listing.players = {};
    const PageValues values = lobby_values(listing);
    CHECK(values.at("rows") == PageValue{PageRows{PageFields{{"id", std::string("player-0")},
                                                             {"action", std::string()},
                                                             {"sound", std::string("refused")},
                                                             {"shows", std::string("lobby.about=player")},
                                                             {"nick", std::string("Ola")},
                                                             {"role", std::string("Host · you")},
                                                             {"chip", std::string()},
                                                             {"state", std::string("Not ready")},
                                                             {"right", std::string("#team-0")},
                                                             {"down", std::string("#lobby-ready")}}}});
    CHECK(text(values, "count_note") == "1 here, up to 7");
    CHECK(text(values, "ready_up") == "#player-0");
}

TEST_CASE("a game that didn't open says why, and back goes to the WormNET page", "[app]") {
    LobbyShown failed = shown(HostedStatus::FAILED);
    hosting(failed).error = HostedError::PROXY_UNREACHABLE;
    failed.players = {};
    PageValues values = lobby_values(failed);
    CHECK(text(values, "dot") == "down");
    CHECK(text(values, "status") == "Can't reach the WormNAT2 proxy.");
    CHECK(text(values, "count_note").empty());
    CHECK(text(values, "help") == "Back goes to the WormNET page.");
    CHECK_FALSE(flag(values, "findable"));
    CHECK(text(values, "back_hint") == "Back to WormNET");
    CHECK(std::get<PageRows>(values.at("rows")).empty());
    // With no players, Left from the teams and the Match panel goes nowhere.
    CHECK(std::get<std::string>(std::get<PageRows>(values.at("left_places")).front().at("left")) == "none");
    failed.teams = {};
    CHECK(text(lobby_values(failed), "match_left") == "none");

    // A game closed says so.
    values = lobby_values(shown(HostedStatus::CLOSED));
    CHECK(text(values, "status") == "Closed.");
    CHECK(text(values, "dot") == "down");
}

TEST_CASE("why a game didn't open, in the player's words, or WormNET's own", "[app]") {
    CHECK(hosted_error_text(HostedError::NONE, "").empty());
    CHECK(hosted_error_text(HostedError::PORT_TAKEN, "") == "Another program has the game's port.");
    CHECK(hosted_error_text(HostedError::LIST_PORT_TAKEN, "") ==
          "Another program on this computer already answers the local network's game lists.");
    CHECK(hosted_error_text(HostedError::PROXY_UNREACHABLE, "") == "Can't reach the WormNAT2 proxy.");
    CHECK(hosted_error_text(HostedError::PROXY_REFUSED, "") == "The WormNAT2 proxy gave the game no port.");
    CHECK(hosted_error_text(HostedError::PROXY_TIMED_OUT, "") == "The WormNAT2 proxy didn't answer in time.");
    CHECK(hosted_error_text(HostedError::WORMNET_UNREACHABLE, "") == "Can't reach WormNET.");
    CHECK(hosted_error_text(HostedError::WORMNET_REFUSED, "") == "WormNET didn't list the game.");
    CHECK(hosted_error_text(HostedError::WORMNET_REFUSED, "No games today.") == "No games today.");
    CHECK(hosted_error_text(HostedError::WORMNET_TIMED_OUT, "") == "WormNET didn't list the game in time.");
    CHECK(hosted_error_text(HostedError::NO_ADDRESS, "") ==
          "This computer has no address WormNET can list the game at.");
}

TEST_CASE("a game joined marks the host's row and the player's own, and says it is in the game", "[app]") {
    LobbyShown joined = shown(HostedStatus::OPEN);
    joined.room = std::nullopt;
    joined.side = joined_at(Step::LOBBY);
    const PageValues values = lobby_values(joined);
    const auto& rows = std::get<PageRows>(values.at("rows"));
    REQUIRE(rows.size() == 2);
    CHECK(std::get<std::string>(rows[0].at("role")) == "Host");
    CHECK(std::get<std::string>(rows[1].at("role")) == "You");
    CHECK(text(values, "count_note") == "2 here");
    CHECK(text(values, "status") == "In the game, on your local network");
    CHECK(text(values, "dot") == "up");
    CHECK(text(values, "help") == "What the host and the players set shows here as they set it.");
    CHECK_FALSE(flag(values, "findable"));
    CHECK(text(values, "back_hint") == "Leave the game");
    // START and the teams' controls are the host's alone: another's team
    // asks for nothing, and a press on one of the player's own takes it
    // back. The player's ready switch and Say show, and Down from the last
    // player goes to the switch.
    CHECK_FALSE(flag(values, "hosting"));
    CHECK(flag(values, "ready_shows"));
    CHECK(flag(values, "say_shows"));
    CHECK(std::get<std::string>(rows[1].at("down")) == "#lobby-ready");
    const auto& left = std::get<PageRows>(values.at("left_places"));
    REQUIRE(left.size() == 3);
    CHECK(std::get<std::string>(left[0].at("action")).empty());
    CHECK(std::get<std::string>(left[0].at("about")) == "team");
    CHECK(std::get<std::string>(left[1].at("action")) == "lobby:take-back:1");
    CHECK(std::get<std::string>(left[1].at("about")) == "own-team");
    CHECK(std::get<std::string>(left[2].at("action")) == "lobby:take-back:2");
    const auto& right = std::get<PageRows>(values.at("right_places"));
    CHECK(std::get<std::string>(right[0].at("action")).empty());

    joined.room = "#AnythingGoes";
    CHECK(text(lobby_values(joined), "status") == "In the game, in #AnythingGoes");
}

TEST_CASE(
    "in a game joined, Add your team shows while the player may bring one, and its own teams go back only "
    "from the lobby",
    "[app]") {
    LobbyShown joined = shown(HostedStatus::OPEN);
    joined.side = joined_at(Step::LOBBY);
    joined.can_add = true;
    PageValues values = lobby_values(joined);
    const auto& right = std::get<PageRows>(values.at("right_places"));
    CHECK(std::get<bool>(right[1].at("add")));
    CHECK(std::get<std::string>(right[1].at("action")) == "match:add-team");
    CHECK(std::get<std::string>(right[1].at("about")) == "add-team");

    // Out of the lobby, its own teams only show, and the footer tells of
    // them as of any team.
    joined.side = joined_at(GENERATE(Step::JOINING, Step::END_SCREEN, Step::ENDED));
    joined.can_add = false;
    values = lobby_values(joined);
    for (const PageFields& place : std::get<PageRows>(values.at("left_places"))) {
        CHECK(std::get<std::string>(place.at("action")).empty());
        if (std::get<bool>(place.at("filled"))) {
            CHECK(std::get<std::string>(place.at("about")) == "team");
        }
    }

    // Nor does its ready switch show, nor Say but between rounds, and Down
    // from the last player goes nowhere.
    CHECK_FALSE(flag(values, "ready_shows"));
    CHECK(flag(values, "say_shows") == (std::get<LobbyJoin>(joined.side).step == Step::END_SCREEN));
    CHECK(std::get<std::string>(std::get<PageRows>(values.at("rows")).back().at("down")) == "none");
}

TEST_CASE("in a game joined, the ready switch is the player's row's, and flashes once the host started and waits",
          "[app]") {
    LobbyShown joined = shown(HostedStatus::OPEN);
    LobbyJoin join = joined_at(Step::LOBBY);
    join.typed = "Caf\u00e9?";
    join.ready_takes = true;
    joined.side = join;
    PageValues values = lobby_values(joined);
    CHECK(text(values, "typed") == "Caf\u00e9?");
    CHECK(flag(values, "ready_takes"));
    // Ewa's row isn't ready; Ola's, the host's, is.
    CHECK_FALSE(flag(values, "ready_on"));
    CHECK_FALSE(flag(values, "ready_flash"));
    CHECK(text(values, "start_line").empty());
    CHECK_FALSE(flag(values, "start_on"));

    std::vector<LobbyPlayer> players = PLAYERS;
    players[1].ready = true;
    joined.players = players;
    CHECK(flag(lobby_values(joined), "ready_on"));

    // With no row of the player's nick, nothing is the player's.
    joined.players = PLAYERS;
    joined.side = joined_at(Step::LOBBY, "Zoe");
    CHECK_FALSE(flag(lobby_values(joined), "ready_on"));

    join.start_pending = true;
    joined.side = join;
    values = lobby_values(joined);
    CHECK(flag(values, "ready_flash"));
    CHECK(text(values, "start_line") == "The host started, and waits for you to be ready");
    CHECK_FALSE(flag(values, "start_on"));
}

TEST_CASE("a press on a team of the player's own names its slot", "[app]") {
    using wh::app::team_taken_back;
    CHECK(team_taken_back("lobby:take-back:0") == std::size_t{0});
    CHECK(team_taken_back("lobby:take-back:5") == std::size_t{5});
    for (const std::string_view other :
         {"lobby:take-back:", "lobby:take-back:x", "lobby:take-back:2x", "lobby:team:2:open", "take-back:2"}) {
        CAPTURE(other);
        CHECK_FALSE(team_taken_back(other).has_value());
    }
}

TEST_CASE("a game being joined lists nobody until the host lets the player in", "[app]") {
    LobbyShown joining = shown(HostedStatus::OPEN);
    joining.players = {};
    const Step step = GENERATE(Step::CONNECTING, Step::JOINING);
    joining.side = joined_at(step);
    const PageValues values = lobby_values(joining);
    CHECK(std::get<PageRows>(values.at("rows")).empty());
    CHECK(text(values, "count_note").empty());
    CHECK(text(values, "status") == "Joining Ola's game…");
    CHECK(text(values, "dot") == "waiting");
    CHECK(text(values, "help") == "The game's host lets you in, or says why not.");
    CHECK(text(values, "back_hint") == "Leave the game");
}

TEST_CASE("a game being joined shows no scheme on its Match panel until the host lets the player in", "[app]") {
    LobbyShown joining = shown(HostedStatus::OPEN);
    joining.scheme = std::nullopt;
    joining.map = {};
    joining.side = joined_at(GENERATE(Step::CONNECTING, Step::JOINING, Step::ENDED));
    const PageValues values = lobby_values(joining);
    for (const char* const name : {"scheme_name", "turn_time", "round_time", "wins", "worm_select", "worm_energy",
                                   "placing_worms", "map_name"}) {
        CAPTURE(name);
        CHECK(text(values, name).empty());
    }
    CHECK_FALSE(std::get<bool>(values.at("scheme_builtin")));
}

TEST_CASE("while the host asks for the password, the password window shows the game, the box and the seconds left",
          "[app]") {
    LobbyShown asked = shown(HostedStatus::OPEN);
    asked.players = {};
    LobbyJoin join = joined_at(Step::JOINING);
    PageValues values = lobby_values(asked);
    CHECK_FALSE(flag(values, "asks_password"));

    join.password_asked = true;
    join.password = "Caf\u00e9";
    join.password_left_ms = 28000;
    join.country = "PL";
    asked.side = join;
    values = lobby_values(asked);
    CHECK(flag(values, "asks_password"));
    CHECK(text(values, "password") == "Caf\u00e9");
    CHECK(text(values, "password_time") == "28 s left");
    CHECK(text(values, "country") == "PL");
    CHECK(text(values, "name") == "Ola's game");
    CHECK(text(values, "hosted_by") == ", hosted by Ola in #AnythingGoes");
    // Back is the window's CANCEL.
    CHECK(text(values, "back_hint") == "Cancel");

    // The seconds count as WA.exe's join dialog counts them: 30 as the host
    // asks, 1 in the last.
    for (const auto& [left_ms, time] : {std::pair<std::int64_t, std::string_view>{30000, "30 s left"},
                                        {29500, "30 s left"},
                                        {29000, "29 s left"},
                                        {28999, "29 s left"},
                                        {500, "1 s left"},
                                        {0, "0 s left"}}) {
        CAPTURE(left_ms);
        join.password_left_ms = left_ms;
        asked.side = join;
        CHECK(text(lobby_values(asked), "password_time") == time);
    }

    // An empty password given stops the seconds; the window stays.
    join.password_left_ms = std::nullopt;
    asked.side = join;
    values = lobby_values(asked);
    CHECK(flag(values, "asks_password"));
    CHECK(text(values, "password_time").empty());

    // On the local network, the game has no room.
    asked.room = std::nullopt;
    CHECK(text(lobby_values(asked), "hosted_by") == ", hosted by Ola");

    // Once the password went, the join says it is sending it, as WA.exe's
    // join dialog does, until the host answers.
    join.password_asked = false;
    join.password_sent = true;
    asked.side = join;
    values = lobby_values(asked);
    CHECK(text(values, "status") == "Sending the password to Ola's game…");
    CHECK(flag(values, "password_sent"));
    join.step = Step::LOBBY;
    join.password_sent = false;
    asked.side = join;
    values = lobby_values(asked);
    CHECK(text(values, "status") == "In the game, on your local network");
    CHECK_FALSE(flag(values, "password_sent"));
}

TEST_CASE("the password window's actions carry the box's text as it is typed and as Enter sends it, and JOIN",
          "[app]") {
    const auto typed = password_action("lobby:password:Caf\u00e9");
    REQUIRE(typed);
    CHECK(typed.value().typed == "Caf\u00e9");
    CHECK_FALSE(typed.value().join);

    const auto entered = password_action("lobby:join:Caf\u00e9");
    REQUIRE(entered);
    CHECK(entered.value().typed == "Caf\u00e9");
    CHECK(entered.value().join);

    const auto pressed = password_action("lobby:join");
    REQUIRE(pressed);
    CHECK_FALSE(pressed.value().typed);
    CHECK(pressed.value().join);

    CHECK_FALSE(password_action("lobby:say:secret"));
    CHECK_FALSE(password_action("host:password:secret"));
    CHECK_FALSE(password_action(CANCEL_JOIN_ACTION));
}

TEST_CASE("a join that ended says why, and back goes to the WormNET page", "[app]") {
    LobbyShown ended = shown(HostedStatus::OPEN);
    ended.side = joined_at(Step::ENDED, "Ola", End::NICK_REFUSED);
    PageValues values = lobby_values(ended);
    CHECK(text(values, "status") == "A player there has your name, or the game doesn't take it.");
    CHECK(text(values, "dot") == "down");
    CHECK(text(values, "count_note").empty());
    CHECK(text(values, "help") == "Back goes to the WormNET page.");
    CHECK(text(values, "back_hint") == "Back to WormNET");

    std::get<LobbyJoin>(ended.side).end = End::LEFT;
    values = lobby_values(ended);
    CHECK(text(values, "status") == "You left the game.");
}

TEST_CASE("a game joined sets every value the host's game sets, those of the host's controls off", "[app]") {
    // The page sets only the values that changed, so one a join left out
    // would keep what a game hosted before showed.
    LobbyShown join = shown(HostedStatus::OPEN);
    join.side = joined_at(Step::LOBBY);
    const PageValues host_side = lobby_values(shown(HostedStatus::OPEN));
    const PageValues join_side = lobby_values(join);
    CHECK(std::ranges::equal(host_side | std::views::keys, join_side | std::views::keys));
    CHECK(flag(host_side, "ready_on"));
    CHECK_FALSE(flag(join_side, "ready_on"));
    CHECK(text(join_side, "typed").empty());
    CHECK(text(join_side, "start_line").empty());
    CHECK(flag(host_side, "ready_shows"));
    CHECK(flag(host_side, "say_shows"));
    CHECK_FALSE(flag(host_side, "ready_flash"));
    CHECK_FALSE(flag(host_side, "asks_password"));
    CHECK(text(host_side, "password").empty());
    CHECK(text(host_side, "password_time").empty());
    CHECK(text(host_side, "country").empty());
    CHECK(flag(host_side, "scheme_changes"));
    CHECK_FALSE(flag(join_side, "scheme_changes"));
}

TEST_CASE("the Match panel's scheme controls open only while the host's lobby takes changes, and keep a file's name",
          "[app]") {
    using wh::app::lobby_scheme_step;
    using wh::app::SchemeStep;
    using wh::match_setup::QuickOption;
    using wh::match_setup::StepWay;

    LobbyShown open = shown(HostedStatus::OPEN);
    CHECK(flag(lobby_values(open), "scheme_changes"));

    // A user scheme file's name shows on the host's side even though the wire
    // scheme carries no file name.
    std::get<LobbyHosting>(open.side).scheme_name = "MyShopper";
    CHECK(text(lobby_values(open), "scheme_name") == "MyShopper");

    // Between rounds or before the game opens, the Match panel is read only.
    LobbyShown between = shown(HostedStatus::STARTED);
    between.rounds = wh::app::LobbyRounds{};
    CHECK_FALSE(flag(lobby_values(between), "scheme_changes"));

    CHECK_FALSE(flag(lobby_values(shown(HostedStatus::LISTING)), "scheme_changes"));
    CHECK_FALSE(flag(lobby_values(shown(HostedStatus::FAILED)), "scheme_changes"));

    // Back in the lobby after rounds (status STARTED, stage LOBBY), changes
    // open again.
    LobbyShown back = shown(HostedStatus::STARTED);
    std::get<LobbyHosting>(back.side).stage = HostStage::LOBBY;
    CHECK(flag(lobby_values(back), "scheme_changes"));

    // Match panel stepper actions mirror Match setup's under the "lobby:" prefix.
    CHECK(lobby_scheme_step("lobby:scheme:pick:up") == SchemeStep{.option = std::nullopt, .way = StepWay::UP});
    CHECK(lobby_scheme_step("lobby:scheme:pick:down") == SchemeStep{.option = std::nullopt, .way = StepWay::DOWN});
    CHECK(lobby_scheme_step("lobby:scheme:turn-time:up") ==
          SchemeStep{.option = QuickOption::TURN_TIME, .way = StepWay::UP});
    CHECK(lobby_scheme_step("lobby:scheme:round-time:down") ==
          SchemeStep{.option = QuickOption::ROUND_TIME, .way = StepWay::DOWN});
    CHECK(lobby_scheme_step("lobby:scheme:wins:up") == SchemeStep{.option = QuickOption::WINS, .way = StepWay::UP});
    CHECK(lobby_scheme_step("lobby:scheme:worm-select:down") ==
          SchemeStep{.option = QuickOption::WORM_SELECT, .way = StepWay::DOWN});
    CHECK(lobby_scheme_step("lobby:scheme:worm-energy:up") ==
          SchemeStep{.option = QuickOption::WORM_ENERGY, .way = StepWay::UP});
    CHECK(lobby_scheme_step("lobby:scheme:placing-worms:down") ==
          SchemeStep{.option = QuickOption::PLACING_WORMS, .way = StepWay::DOWN});
    CHECK_FALSE(lobby_scheme_step("scheme:pick:up").has_value());
    CHECK_FALSE(lobby_scheme_step("lobby:team:colour:up").has_value());
}
