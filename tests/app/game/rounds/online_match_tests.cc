// SPDX-License-Identifier: GPL-3.0-or-later
// An online round as Match plays it: two machines, the host's and a joined
// player's, each with its own match over the two ends of one connection,
// play a round to its end alike, and their lobbies count it alike.
#include <rounds/online_play.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/map.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_loading.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/replays/replay_list.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/match_engine/tell_loading.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/online_request.hh>
#include <wh/protocol/commands.hh>
#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/version_info.hh>
#include <wh/protocol/session/session.hh>
#include <wh/renderer/match_view/hud/pause_menu.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/messages/player_command.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>
#include <wh/sim/state/settings.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/builtin_schemes_program.hh>
#include <support/installed_schemes.hh>
#include <support/session_links.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace {

namespace lobby = wh::protocol::lobby;

using wh::assets::SchemeOption;
using wh::controls::Devices;
using wh::game::EscapeMenuShown;
using wh::game::FrameClock;
using wh::game::Match;
using wh::game::MatchEnd;
using wh::game::OnlineRound;
using wh::game::OnlineRoundEnd;
using wh::game::PlayedRound;
using wh::match_setup::OnlineChoices;
using wh::match_setup::OnlineTeam;
using wh::match_setup::test::SyntheticGame;
using wh::protocol::framing::Channel;
using wh::protocol::test::Wire;

constexpr std::uint32_t SEED = 0xC0FFEE;
constexpr std::int32_t LOGIC_VERSION = 500;
constexpr std::uint8_t HOST_ROW = 0;
constexpr std::uint8_t GUEST_ROW = 1;
// The random bits the host's next round would pick a library map's seed
// from: the round's map is a file, so they aren't used.
constexpr std::uint32_t RANDOM = 7;
// A map of the map library, and the seed its ImgHoles table (as
// Machines::install_library_map writes it) picks from LIBRARY_RANDOM.
constexpr std::string_view LIBRARY_MAP = "Test";
constexpr std::uint32_t LIBRARY_RANDOM = 0x12345678;
constexpr std::uint32_t LIBRARY_SEED = 0xDED5DA3D;
// The test round's turns.
constexpr std::uint8_t TURN_SECONDS = 1;
// The teams' colours, which the lobby matches a round's winner with: not
// their order, which the sim numbers its alliances by.
constexpr std::uint8_t HOST_COLOUR = 2;
constexpr std::uint8_t GUEST_COLOUR = 0;
// The app's time either machine plays at most.
constexpr std::uint64_t MOST_TIME_MS = 60ULL * 60 * 1000;

// The selector of a human team of row `player`, four worms, of `colour`.
OnlineTeam human_team(std::uint8_t player, std::uint8_t colour, std::string_view name) {
    constexpr std::size_t PLAYER = 0x00;
    constexpr std::size_t ALLIANCE = 0x01;
    constexpr std::size_t NAME = 0x03;
    constexpr std::size_t WORMS = 0x98;
    constexpr std::size_t TAKES_PART = 0x124;

    OnlineTeam selector{};
    selector[PLAYER] = player;
    selector[ALLIANCE] = colour;
    std::ranges::transform(name, std::next(selector.begin(), NAME),
                           [](char c) { return static_cast<std::uint8_t>(c); });
    selector[WORMS] = 4;
    selector[TAKES_PART] = 1;
    return selector;
}

// data\current.thm of a generated map.
std::vector<std::uint8_t> generated_thm() {
    std::vector<std::uint8_t> thm{2, 0, 0, 0};
    wh::assets::MapHeader header;
    header.seed = 1234;
    header.object_seed = 5678;
    header.terrain_word = 3;
    const auto bytes = wh::assets::write_map_header(header);
    thm.insert(thm.end(), bytes.begin(), bytes.end());
    return thm;
}

// The lobby's tables as the host started the round, for the machine of
// `local_slot`: the host's player and one who joined, a team each, on a map
// file, by a scheme of the host's own with no wait before a turn, no
// retreat, one second a turn, two a round and a sudden death that ends the
// round, so that each team plays a turn and the round ends after them;
// `seed` the start message's.
OnlineChoices round_choices(std::uint8_t local_slot, std::uint32_t seed = SEED) {
    constexpr std::uint8_t NO_WAIT = 0;
    // Negative: seconds, not minutes.
    constexpr auto ROUND_SECONDS = static_cast<std::uint8_t>(-2);
    constexpr std::uint8_t ROUND_ENDS = 0;
    constexpr std::int32_t INTERMEDIATE = 2;

    OnlineChoices choices;
    const wh::assets::SchemeBody scheme = wh::assets::test::made_builtin_schemes().load(INTERMEDIATE);
    std::ranges::copy(scheme.bytes, choices.scheme.begin());
    choices.scheme.at(std::to_underlying(SchemeOption::HOT_SEAT_DELAY)) = NO_WAIT;
    choices.scheme.at(std::to_underlying(SchemeOption::RETREAT_TIME)) = NO_WAIT;
    choices.scheme.at(std::to_underlying(SchemeOption::TURN_TIME)) = TURN_SECONDS;
    choices.scheme.at(std::to_underlying(SchemeOption::ROUND_TIME)) = ROUND_SECONDS;
    choices.scheme.at(std::to_underlying(SchemeOption::SUDDEN_DEATH)) = ROUND_ENDS;
    choices.builtin_scheme = -1;
    const lobby::VersionBlob blob = lobby::encode_version_info({});
    for (const auto& [row, nick] :
         {std::pair<std::uint8_t, std::string_view>{HOST_ROW, "Host"}, {GUEST_ROW, "Guest"}}) {
        auto& player = choices.players.at(row);
        std::ranges::transform(nick, std::next(player.begin(), lobby::row::NICK),
                               [](char c) { return static_cast<std::uint8_t>(c); });
        std::ranges::copy(blob, std::next(player.begin(), lobby::row::BLOB));
        player.at(lobby::row::PRESENT) = 1;
    }

    choices.teams[0] = human_team(HOST_ROW, HOST_COLOUR, "Host team");
    choices.teams[1] = human_team(GUEST_ROW, GUEST_COLOUR, "Guest team");
    choices.map_thm = generated_thm();
    choices.seed = seed;
    choices.logic_version = LOGIC_VERSION;
    choices.from_wormnet = true;
    choices.local_slot = local_slot;
    choices.local_name = local_slot == HOST_ROW ? "Host" : "Guest";
    return choices;
}

// The same on the map library's LIBRARY_MAP.
OnlineChoices on_library_map(OnlineChoices choices) {
    choices.map_thm.clear();
    choices.map_name = LIBRARY_MAP;
    choices.map_flag = wh::assets::named_map_cavern(LIBRARY_MAP);
    return choices;
}

// The same after the guest left: the host alone, with its team.
OnlineChoices host_alone(OnlineChoices choices) {
    choices.players.at(GUEST_ROW) = {};
    choices.teams[1] = {};
    return choices;
}

// The lobby's tables after the round `over` tells of: each team of a counted
// winner's colour has one more win in its selector, as both ends' lobbies
// count it (Host::round_played and Client::round_played).
OnlineChoices counted_by_lobby(OnlineChoices choices, const lobby::RoundOver& over) {
    for (OnlineTeam& team : choices.teams) {
        if (over.counted && team[lobby::team::ACTIVE] != 0 &&
            std::int32_t{team[lobby::team::COLOUR]} == over.winner_alliance) {
            ++team[lobby::team::WINS];
        }
    }

    return choices;
}

// Two machines on the game's files, the host's and the guest's, joined by
// one connection.
struct Machines {
    Machines() { wh::testing::install_match_files(game); }

    // The map library's LIBRARY_MAP, its theme, and its ImgHoles table.
    void install_library_map() const {
        constexpr std::size_t TABLE_SIZE = 1840;
        constexpr std::uint8_t TABLE_BYTE = 18;
        wh::testing::install_library_map(game, LIBRARY_MAP);
        game.write(wh::assets::imgholes_path(LIBRARY_MAP), std::vector<std::uint8_t>(TABLE_SIZE, TABLE_BYTE));
    }

    [[nodiscard]] std::expected<Match, std::string> start(const OnlineChoices& choices,
                                                          std::optional<PlayedRound> before = std::nullopt) {
        auto& end = choices.local_slot == HOST_ROW ? wire.host_end : wire.client_end;
        return Match::start_online(
            OnlineRound{
                .choices = choices, .links = {&end}, .before = std::move(before), .rounds_before = rounds_before},
            game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
            wh::controls::default_bindings());
    }

    [[nodiscard]] Match started(std::uint8_t local_slot, std::uint32_t seed = SEED,
                                std::optional<PlayedRound> before = std::nullopt) {
        OnlineChoices choices = round_choices(local_slot, seed);
        if (library_rounds) {
            choices = on_library_map(std::move(choices));
        }

        if (counted_before) {
            choices = counted_by_lobby(std::move(choices), *counted_before);
        }

        auto match = start(choices, std::move(before));
        REQUIRE(match);
        return std::move(match).value();
    }

    SyntheticGame game;
    Wire wire;
    // Whether started() rounds are on LIBRARY_MAP, installed, which sets up
    // much quicker than the map file's generated land.
    bool library_rounds = false;
    // The round before started() rounds, as the lobbies counted it.
    std::optional<lobby::RoundOver> counted_before;
    // The match's rounds played before start() rounds.
    std::int32_t rounds_before = 0;
};

// A machine's state's checksum after the steps it was seen at.
using Checksums = std::map<std::size_t, std::uint32_t>;

// Both machines' frames, a frame of the app's time apart, until both
// rounds ended. With `every`, a number of steps, both machines' states are
// compared after each step of that many both were seen at: alike, as the
// machines stay in step, and the host's go to `seen_on_host`. How many states
// unlike each other were compared, or none when the rounds didn't end within
// an hour.
std::optional<std::size_t> play_both(Match& host, Match& guest, std::size_t every = 0,
                                     Checksums* seen_on_host = nullptr) {
    Devices devices;
    Checksums host_states;
    Checksums guest_states;
    const auto see = [every](const Match& match, Checksums& states) {
        if (every != 0 && match.steps() % every == 0) {
            states.try_emplace(match.steps(), match.checksum());
        }
    };

    for (std::uint64_t now = 0; now <= MOST_TIME_MS; now += FrameClock::FRAME_MS) {
        host.advance(now, devices);
        guest.advance(now, devices);
        see(host, host_states);
        see(guest, guest_states);
        if (host.end() && guest.end()) {
            std::set<std::uint32_t> compared;
            for (const auto& [step, checksum] : host_states) {
                if (const auto guest_state = guest_states.find(step); guest_state != guest_states.end()) {
                    CHECK(guest_state->second == checksum);
                    compared.insert(checksum);
                }
            }

            if (seen_on_host != nullptr) {
                *seen_on_host = std::move(host_states);
            }

            return compared.size();
        }
    }

    return std::nullopt;
}

// A recording played on its own, a frame of the app's time at a time, until
// it ended: its state's checksum after each step of `every` many, or none
// when it didn't end within an hour.
std::optional<Checksums> played_alone(Match& match, std::size_t every) {
    Devices devices;
    Checksums states;
    for (std::uint64_t now = 0; now <= MOST_TIME_MS; now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
        if (match.steps() % every == 0) {
            states.try_emplace(match.steps(), match.checksum());
        }

        if (match.end()) {
            return states;
        }
    }

    return std::nullopt;
}

// How a round both machines played ended on each.
struct BothEnds {
    OnlineRoundEnd hosted;
    OnlineRoundEnd joined;
};

BothEnds play_round(Machines& machines, std::uint32_t seed = SEED,
                    std::optional<PlayedRound> host_before = std::nullopt,
                    std::optional<PlayedRound> guest_before = std::nullopt) {
    Match host = machines.started(HOST_ROW, seed, std::move(host_before));
    Match guest = machines.started(GUEST_ROW, seed, std::move(guest_before));
    REQUIRE(play_both(host, guest));
    CHECK(host.end() == MatchEnd::ROUND_ENDED);
    CHECK(guest.end() == MatchEnd::ROUND_ENDED);
    return {.hosted = host.finish_online(RANDOM).value(), .joined = guest.finish_online(RANDOM).value()};
}

// A machine's player at the Escape menu of its shown match, `frame` a frame of
// the app's time with the player's `keys`.
struct MenuPlayer {
    Match& match;
    Devices& keys;
    std::function<void()> frame;
    // What Minimise did, pressed on the way down: whether the app was asked to
    // minimise, and whether the menu closed.
    bool minimised = false;
    bool minimise_closes = false;

    void press(wh::controls::Key key) {
        keys.apply(wh::controls::KeyEvent{.key = key, .down = true});
        frame();
        keys.apply(wh::controls::KeyEvent{.key = key, .down = false});
    }

    // The pointer moved by `dy`, and its button pressed for a frame.
    void click(std::int32_t dy) {
        keys.apply(wh::controls::PointerMotion{.dx = 0, .dy = dy});
        keys.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = true});
        frame();
        keys.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = false});
        frame();
    }

    // Escape opens the menu; the pointer goes up past its lines and comes down
    // a step a frame, pressing, until a press asks to confirm: Quit, the one
    // choice to confirm in an online round. A menu that Minimise closed is
    // opened again, where it was.
    void ask_to_quit() {
        constexpr std::int32_t PAST_THE_TOP = -1000;
        constexpr std::int32_t STEP = 2;
        press(wh::controls::Key::ESCAPE);
        REQUIRE(match.escape_menu() == EscapeMenuShown::MENU);
        keys.apply(wh::controls::PointerMotion{.dx = 0, .dy = PAST_THE_TOP});
        frame();
        for (std::int32_t moved = 0; moved < wh::renderer::match_view::PAUSE_MENU_HEIGHT &&
                                     match.escape_menu() != EscapeMenuShown::CONFIRMATION;
             moved += STEP) {
            click(STEP);
            minimised = match.take_minimise() || minimised;
            if (match.escape_menu() == EscapeMenuShown::NONE) {
                minimise_closes = true;
                press(wh::controls::Key::ESCAPE);
            }
        }

        REQUIRE(match.escape_menu() == EscapeMenuShown::CONFIRMATION);
    }

    // The confirmation opens pointing at "Yes".
    void confirm() {
        click(0);
        CHECK(match.escape_menu() == EscapeMenuShown::NONE);
    }
};

// What both machines' results have alike: not the match's time, which counts
// how long each waited for the other at the round's end.
wh::sim::RoundResults alike(wh::sim::RoundResults results) {
    results.match_time_ms = 0;
    return results;
}

std::int32_t wins_of(const PlayedRound& played, std::size_t slot) { return played.counted.teams.at(slot).value().wins; }

}  // namespace

TEST_CASE("an online round plays alike on the host's machine and a joined player's, over their connection",
          "[game][online]") {
    Machines machines;
    Match host = machines.started(HOST_ROW);
    Match guest = machines.started(GUEST_ROW);
    CHECK(machines.wire.host_end.channel == Channel::GAME);
    CHECK(machines.wire.client_end.channel == Channel::GAME);
    // A checksum of the whole state is slow to take: every tenth step.
    constexpr std::size_t COMPARED_EVERY = 10;
    const std::size_t compared = play_both(host, guest, COMPARED_EVERY).value();
    // The machines had the same state all through the round.
    CHECK(compared >= host.steps() / COMPARED_EVERY / 2);
    CHECK(host.end() == MatchEnd::ROUND_ENDED);
    CHECK(guest.end() == MatchEnd::ROUND_ENDED);
    // Both machines sent: the host its turn's steps, the guest at least its
    // start checksum.
    CHECK_FALSE(machines.wire.host_end.sent.empty());
    CHECK_FALSE(machines.wire.client_end.sent.empty());

    const OnlineRoundEnd hosted = host.finish_online(RANDOM).value();
    const OnlineRoundEnd joined = guest.finish_online(RANDOM).value();
    // The host's team won: had either machine lost the other, its own would
    // have.
    CHECK(hosted.over ==
          lobby::RoundOver{.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = HOST_COLOUR, .counted = true});
    CHECK(joined.over == hosted.over);
    CHECK(hosted.rolling_seed == joined.rolling_seed);
    const PlayedRound& host_played = hosted.played.value();
    const PlayedRound& guest_played = joined.played.value();
    CHECK(alike(host_played.results) == alike(guest_played.results));
    // Each team played its turn on both machines: the guest's came to the
    // host over the connection, and the host's to the guest.
    for (const wh::sim::TeamResults& team : host_played.results.teams) {
        CHECK(team.worms.at(0).turn_seconds == TURN_SECONDS);
    }

    CHECK(wins_of(host_played, 0) == 1);
    CHECK(wins_of(guest_played, 0) == 1);
    CHECK(wins_of(host_played, 1) == 0);
    // The session let the links go back to the lobby, and the match's sounds
    // are gone with it.
    CHECK(machines.wire.host_end.channel == Channel::LOBBY);
    CHECK(machines.wire.client_end.channel == Channel::LOBBY);
    CHECK(host.sound() == nullptr);
    CHECK_FALSE(host.finish_online(RANDOM));
}

TEST_CASE("each machine saves an online round's recording as WA does, its own player marked, and it plays back",
          "[game][online]") {
    Machines machines;
    Match host = machines.started(HOST_ROW);
    Match guest = machines.started(GUEST_ROW);
    constexpr std::size_t COMPARED_EVERY = 10;
    Checksums seen_on_host;
    REQUIRE(play_both(host, guest, COMPARED_EVERY, &seen_on_host));
    const auto hosted = host.save_recording();
    const auto joined = guest.save_recording();
    REQUIRE(hosted.has_value());
    REQUIRE(joined.has_value());
    REQUIRE(hosted->has_value());
    REQUIRE(joined->has_value());
    CHECK(hosted->value().name.ends_with(" [Online] @Host, Guest.WAgame"));
    CHECK(joined->value().name.ends_with(" [Online] Host, @Guest.WAgame"));
    CHECK(hosted->value().first_round_name.value_or("").ends_with(" [Online Round 1] @Host, Guest.WAgame"));

    const auto saved = wh::game::list_replays(machines.game.folder().root());
    REQUIRE(saved.size() == 2);
    for (const wh::game::ReplayEntry& entry : saved) {
        CHECK(entry.kind == "Online");
        auto replay = Match::load(entry.file, machines.game.folder().root(),
                                  wh::testing::folder_builtin_schemes(machines.game.folder().root()),
                                  wh::controls::default_bindings());
        REQUIRE(replay.has_value());
        const Checksums seen = played_alone(*replay, COMPARED_EVERY).value_or(Checksums{});
        CHECK(replay->end() == MatchEnd::ROUND_ENDED);
        // Each recording plays as the round was played, all through it.
        std::size_t compared = 0;
        for (const auto& [step, checksum] : seen) {
            if (const auto live = seen_on_host.find(step); live != seen_on_host.end()) {
                CHECK(live->second == checksum);
                ++compared;
            }
        }

        CHECK(compared >= replay->steps() / COMPARED_EVERY);
    }
}

TEST_CASE("a later round of an online match is saved with its round in its name", "[game][online]") {
    Machines machines;
    machines.rounds_before = 1;
    Match host = machines.started(HOST_ROW);
    Match guest = machines.started(GUEST_ROW);
    REQUIRE(play_both(host, guest));
    const auto hosted = host.save_recording();
    REQUIRE(hosted.has_value());
    REQUIRE(hosted->has_value());
    CHECK(hosted->value().name.ends_with(" [Online Round 2] @Host, Guest.WAgame"));
    CHECK_FALSE(hosted->value().first_round_name.has_value());
    const auto saved = wh::game::list_replays(machines.game.folder().root());
    REQUIRE(saved.size() == 1);
    CHECK(saved[0].kind == "Online Round 2");
}

TEST_CASE("an online match's next round goes on from the round before, with the seed the host's left",
          "[game][online]") {
    Machines machines;
    machines.install_library_map();
    machines.library_rounds = true;
    BothEnds first = play_round(machines);
    REQUIRE(first.hosted.played);
    REQUIRE(first.joined.played);

    Machines next_machines;
    next_machines.install_library_map();
    next_machines.library_rounds = true;
    next_machines.counted_before = first.hosted.over;
    BothEnds second = play_round(next_machines, first.hosted.rolling_seed, std::move(first.hosted.played),
                                 std::move(first.joined.played));
    // The host's team won again, its second win: the match is over.
    CHECK(second.hosted.over ==
          lobby::RoundOver{.end = lobby::RoundEnd::MATCH_OVER, .winner_alliance = HOST_COLOUR, .counted = true});
    CHECK(second.joined.over == second.hosted.over);
    // The round is counted on both machines, for their teams' statistics:
    // the host's team with its two wins.
    REQUIRE(second.hosted.played);
    REQUIRE(second.joined.played);
    for (const PlayedRound& played : {second.hosted.played.value(), second.joined.played.value()}) {
        const auto& teams = played.counted.teams;
        CHECK(std::ranges::max(teams | std::views::transform(
                                           [](const auto& team) { return team ? team->wins : std::uint8_t{0}; })) == 2);
    }
}

TEST_CASE("an online match's next round is the lobby's map, seed, version and teams, with the wins it counted",
          "[game][online]") {
    constexpr std::uint32_t NEXT_SEED = 0x5EED;
    constexpr std::int32_t NEXT_VERSION = LOGIC_VERSION - 1;

    Machines machines;
    BothEnds first = play_round(machines);
    REQUIRE(first.hosted.played);
    OnlineChoices next = counted_by_lobby(on_library_map(round_choices(HOST_ROW, NEXT_SEED)), first.hosted.over);
    next.logic_version = NEXT_VERSION;
    const auto launch =
        wh::game::online_launch(OnlineRound{.choices = next, .links = {}, .before = first.hosted.played},
                                wh::assets::test::made_builtin_schemes());
    REQUIRE(launch);
    const wh::sim::setup::MatchRequest& request = launch->live.request;
    // On a library map the start's seed is rolled once, in a later round as
    // in the first: WA.exe's recording of a second round on one records the
    // map seed and, as the rolling seed, that seed rolled once.
    CHECK(request.rolling_seed == wh::assets::roll_seed(NEXT_SEED));
    CHECK(request.rolling_seed == wh::match_setup::online_request(next, wh::assets::test::made_builtin_schemes())
                                      .value()
                                      .live.request.rolling_seed);
    CHECK(request.map.seed == NEXT_SEED);
    CHECK(request.logic_version == NEXT_VERSION);
    CHECK(request.map ==
          wh::match_setup::online_request(next, wh::assets::test::made_builtin_schemes()).value().live.request.map);
    CHECK(request.map != first.hosted.played.value().counted.map);
    CHECK(std::holds_alternative<wh::assets::NamedMap>(launch->live.land));
    CHECK(request.teams.at(0).value().wins == 1);
    CHECK(request.teams.at(1).value().wins == 0);
}

TEST_CASE("an online match's next round on a map file starts from the lobby's seed as it came", "[game][online]") {
    constexpr std::uint32_t NEXT_SEED = 0x5EED;

    Machines machines;
    BothEnds first = play_round(machines);
    REQUIRE(first.hosted.played);
    const OnlineChoices next = counted_by_lobby(round_choices(HOST_ROW, NEXT_SEED), first.hosted.over);
    const auto launch =
        wh::game::online_launch(OnlineRound{.choices = next, .links = {}, .before = first.hosted.played},
                                wh::assets::test::made_builtin_schemes());
    REQUIRE(launch);
    CHECK(launch->live.request.rolling_seed == NEXT_SEED);
}

TEST_CASE("an online match's next round after a player left is the players and teams left, with the wins counted",
          "[game][online]") {
    Machines machines;
    machines.install_library_map();
    machines.library_rounds = true;
    BothEnds first = play_round(machines);
    REQUIRE(first.hosted.played);

    // The guest left with its team: the host's lobby has its own row and
    // team, with the win its tables counted.
    const OnlineChoices next = host_alone(
        counted_by_lobby(on_library_map(round_choices(HOST_ROW, first.hosted.rolling_seed)), first.hosted.over));
    const OnlineRound round{.choices = next, .links = {}, .before = first.hosted.played};
    const auto launch = wh::game::online_launch(round, wh::assets::test::made_builtin_schemes());
    REQUIRE(launch);
    const wh::sim::setup::MatchRequest& request = launch->live.request;
    CHECK(request.players.at(HOST_ROW).has_value());
    CHECK_FALSE(request.players.at(GUEST_ROW).has_value());
    CHECK(request.teams.at(0).value().wins == 1);
    CHECK_FALSE(request.teams.at(1).has_value());

    // The host plays the round alone, and so without a network.
    CHECK_FALSE(request.host.network);
    auto host = Match::start_online(round, machines.game.folder().root(),
                                    wh::testing::folder_builtin_schemes(machines.game.folder().root()),
                                    wh::controls::default_bindings());
    REQUIRE(host);
    Devices devices;
    for (std::uint64_t now = 0; now <= MOST_TIME_MS && !host->end(); now += FrameClock::FRAME_MS) {
        host->advance(now, devices);
    }

    CHECK(host->end() == MatchEnd::ROUND_ENDED);
}

TEST_CASE("the host's next round on a library map starts with the seed the map's table picks", "[game][online]") {
    Machines machines;
    machines.install_library_map();
    auto host = machines.start(on_library_map(round_choices(HOST_ROW)));
    REQUIRE(host);
    CHECK(host->finish_online(LIBRARY_RANDOM).value().rolling_seed == LIBRARY_SEED);

    // On a map file, the seed is the one the round's setup rolled on to.
    auto on_file = machines.started(HOST_ROW);
    CHECK(on_file.finish_online(LIBRARY_RANDOM).value().rolling_seed != LIBRARY_SEED);
}

TEST_CASE("an online round's Escape menu is the lobby's, which the start checksum doesn't cover", "[game][online]") {
    Machines machines;
    auto launch = wh::game::online_launch(OnlineRound{.choices = round_choices(HOST_ROW), .links = {}, .before = {}},
                                          wh::assets::test::made_builtin_schemes());
    REQUIRE(launch);
    const auto set_up_with = [&](const wh::match_setup::OnlineMenu& menu) {
        launch->menu = menu;
        wh::match_setup::SetupTrace trace;
        auto set_up = wh::game::set_up_online(launch.value(), machines.game.folder(), trace);
        REQUIRE(set_up);
        // The pre-match as the land left it, for counting the round.
        CHECK(trace.launched != nullptr);
        CHECK(wh::sim::match_checksum(set_up->built->state) == set_up->start_checksum);
        return std::move(set_up).value();
    };

    // As the lobby starts a round: neither a draw nor sudden death, and the
    // wins shown.
    const auto lobby = set_up_with({});
    CHECK(lobby.built->settings.menu_without_draw == 1);
    CHECK(lobby.built->settings.menu_without_sudden_death == 1);
    CHECK(lobby.built->settings.menu_without_wins == 0);
    CHECK(lobby.built->state.settings.menu_without_draw);
    CHECK(lobby.built->state.settings.menu_without_sudden_death);

    const auto other = set_up_with({.without_draw = false, .without_sudden_death = false, .without_wins = true});
    CHECK(other.built->settings.menu_without_draw == 0);
    CHECK(other.built->settings.menu_without_sudden_death == 0);
    CHECK(other.built->settings.menu_without_wins == 1);
    CHECK_FALSE(other.built->state.settings.menu_without_draw);
    CHECK_FALSE(other.built->state.settings.menu_without_sudden_death);
    CHECK(other.start_checksum == lobby.start_checksum);
}

TEST_CASE("an online round finished before its end is unfinished, and plays no more", "[game][online]") {
    Machines machines;
    Match host = machines.started(HOST_ROW);
    Match guest = machines.started(GUEST_ROW);
    Devices devices;
    constexpr std::uint64_t A_WHILE_MS = 1000;
    for (std::uint64_t now = 0; now <= A_WHILE_MS; now += FrameClock::FRAME_MS) {
        host.advance(now, devices);
        guest.advance(now, devices);
    }

    REQUIRE_FALSE(host.end());
    const std::size_t steps = host.steps();
    const OnlineRoundEnd hosted = host.finish_online(RANDOM).value();
    CHECK(hosted.over == lobby::RoundOver{});
    CHECK_FALSE(hosted.played);
    CHECK(machines.wire.host_end.channel == Channel::LOBBY);
    CHECK(host.sound() == nullptr);
    CHECK_FALSE(host.finish_online(RANDOM));

    const std::size_t sent = machines.wire.host_end.sent.size();
    for (std::uint64_t now = A_WHILE_MS; now <= 2 * A_WHILE_MS; now += FrameClock::FRAME_MS) {
        host.advance(now, devices);
    }

    CHECK(host.steps() == steps);
    CHECK(machines.wire.host_end.sent.size() == sent);
    // The guest's round goes on, its session still on the game channel.
    CHECK(machines.wire.client_end.channel == Channel::GAME);
}

TEST_CASE("Quit in an online round's Escape menu ends the round here uncounted, and the other machine's goes on",
          "[game][online]") {
    Machines machines;
    Match host = machines.started(HOST_ROW);
    Match guest = machines.started(GUEST_ROW);
    CHECK(host.online());
    constexpr std::int32_t WIDTH = 640;
    constexpr std::int32_t HEIGHT = 480;
    // A round shown with nothing loaded behind a loading screen loads its
    // sound there.
    CHECK(guest.sound() == nullptr);
    REQUIRE(guest.show(WIDTH, HEIGHT, {}));
    CHECK(guest.sound() != nullptr);
    Devices host_keys;
    Devices guest_keys;
    std::uint64_t now = 0;
    const auto both = [&] {
        host.advance(now, host_keys);
        guest.advance(now, guest_keys);
        now += FrameClock::FRAME_MS;
    };
    constexpr std::uint64_t A_WHILE_MS = 1000;
    while (now < A_WHILE_MS) {
        both();
    }

    // Over a network Minimise closes the menu, and the match plays on.
    MenuPlayer player{.match = guest, .keys = guest_keys, .frame = both};
    player.ask_to_quit();
    CHECK(player.minimised);
    CHECK(player.minimise_closes);
    player.confirm();
    while (now <= MOST_TIME_MS && !(host.end() && guest.end())) {
        both();
    }

    REQUIRE(guest.end() == MatchEnd::ROUND_ENDED);
    REQUIRE(host.end() == MatchEnd::ROUND_ENDED);
    const OnlineRoundEnd joined = guest.finish_online(RANDOM).value();
    CHECK(joined.over == lobby::RoundOver{});
    CHECK_FALSE(joined.played);
    // The host's team is the one left: it wins, and the match goes on.
    const OnlineRoundEnd hosted = host.finish_online(RANDOM).value();
    CHECK(hosted.over ==
          lobby::RoundOver{.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = HOST_COLOUR, .counted = true});
}

TEST_CASE("an online round of a host who plays alone waits for its player as an offline one does, and counts",
          "[game][online]") {
    Machines machines;
    machines.install_library_map();
    auto started = Match::start_online(
        OnlineRound{.choices = host_alone(on_library_map(round_choices(HOST_ROW))), .links = {}, .before = {}},
        machines.game.folder().root(), wh::testing::folder_builtin_schemes(machines.game.folder().root()),
        wh::controls::default_bindings());
    REQUIRE(started);
    Match host = std::move(started).value();
    CHECK(host.online());
    CHECK(host.online_host());
    constexpr std::int32_t WIDTH = 640;
    constexpr std::int32_t HEIGHT = 480;
    REQUIRE(host.show(WIDTH, HEIGHT, {}));
    Devices keys;
    std::uint64_t now = 0;
    const auto frame = [&] {
        host.advance(now, keys);
        now += FrameClock::FRAME_MS;
    };
    constexpr std::uint64_t A_WHILE_MS = 1000;
    while (now < A_WHILE_MS) {
        frame();
    }

    // Nobody else plays on: the match waits while a line is typed, and while
    // the Escape menu is open, which Minimise leaves open.
    MenuPlayer player{.match = host, .keys = keys, .frame = frame};
    player.press(wh::controls::Key::PAGE_DOWN);
    REQUIRE(host.typing());
    std::size_t steps = host.steps();
    for (const std::uint64_t until = now + A_WHILE_MS; now < until;) {
        frame();
    }

    CHECK(host.steps() == steps);
    player.press(wh::controls::Key::PAGE_UP);
    REQUIRE_FALSE(host.typing());
    steps = host.steps();
    player.ask_to_quit();
    CHECK(player.minimised);
    CHECK_FALSE(player.minimise_closes);
    CHECK(host.steps() == steps);

    const auto play_to_end = [&] {
        while (now <= MOST_TIME_MS && !host.end()) {
            frame();
        }
    };
    lobby::RoundOver over;
    SECTION("played to its end") {
        // Back to the menu, and to the match.
        player.press(wh::controls::Key::ESCAPE);
        player.press(wh::controls::Key::ESCAPE);
        REQUIRE(host.escape_menu() == EscapeMenuShown::NONE);
        play_to_end();
        CHECK(host.steps() > steps);
        over = {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = HOST_COLOUR, .counted = true};
    }

    SECTION("left with Quit") {
        player.confirm();
        play_to_end();
    }

    REQUIRE(host.end() == MatchEnd::ROUND_ENDED);
    const OnlineRoundEnd ended = host.finish_online(RANDOM).value();
    CHECK(ended.over == over);
    CHECK(ended.played.has_value() == over.counted);
}

TEST_CASE("a match that isn't online has no online round to finish", "[game][online]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::game::LocalChoices choices;
    choices.map = wh::game::seeded_map(1234);
    for (std::int8_t team = 0; team < 2; ++team) {
        wh::assets::Team saved;
        saved.name = wh::assets::make_team_name(std::format("Team {}", team));
        REQUIRE(choices.teams.add(saved, team));
    }

    auto match = Match::start(choices, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                              wh::controls::default_bindings());
    REQUIRE(match);
    CHECK_FALSE(match->online());
    CHECK_FALSE(match->finish_online(RANDOM));
}

TEST_CASE("an online round that doesn't start says why in the player's words", "[game][online]") {
    Machines machines;
    OnlineChoices choices = round_choices(HOST_ROW);
    SECTION("a computer team") {
        constexpr auto COMPUTER = static_cast<std::uint8_t>(-3);
        choices.teams[1][0] = COMPUTER;
        CHECK(machines.start(choices).error() == "computer teams don't play online yet");
    }

    SECTION("no team") {
        choices.teams = {};
        CHECK(machines.start(choices).error() == "WORMHEAD doesn't play a round set up like this yet");
    }

    SECTION("no game files") {
        const SyntheticGame empty;
        CHECK(Match::start_online(OnlineRound{.choices = choices, .links = {&machines.wire.host_end}, .before = {}},
                                  empty.folder().root(), wh::testing::folder_builtin_schemes(empty.folder().root()),
                                  wh::controls::default_bindings())
                  .error() == "the game's files don't set the round up");
    }

    SECTION("no connection for the guest") {
        CHECK(Match::start_online(
                  OnlineRound{.choices = choices, .links = {}, .before = {}}, machines.game.folder().root(),
                  wh::testing::folder_builtin_schemes(machines.game.folder().root()), wh::controls::default_bindings())
                  .error() == "the round's connections don't make a session");
    }

    CHECK(machines.wire.host_end.channel == Channel::LOBBY);
}

TEST_CASE("an online round whose WORMHEAD rules don't read or can't be played says which", "[game][online]") {
    Machines machines;
    OnlineChoices choices = round_choices(HOST_ROW);
    choices.wormhead_rules = {1, 1};
    const auto unreadable = machines.start(choices);
    REQUIRE_FALSE(unreadable.has_value());
    CHECK(unreadable.error() == "the WORMHEAD rules don't read");
    choices.wormhead_rules = {1, 1, 4, 0, 1, 0, 1};
    const auto unsupported = machines.start(choices);
    REQUIRE_FALSE(unsupported.has_value());
    CHECK(unsupported.error() == "WORMHEAD doesn't play these rules yet");
}

TEST_CASE("an online later round inheriting unsupported WORMHEAD rules says so", "[game][online]") {
    Machines machines;
    const OnlineChoices choices = round_choices(HOST_ROW);
    const auto first = wh::match_setup::online_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(first.has_value());
    PlayedRound before{};
    before.counted = first->live.request;
    before.counted.wormhead_rules =
        wh::sim::WormheadRules{.turn_mode = wh::sim::WormheadTurnMode::SIMULTANEOUS, .ghost_worms = true};
    const auto started = machines.start(choices, before);
    REQUIRE_FALSE(started.has_value());
    CHECK(started.error() == "WORMHEAD doesn't play these rules yet");
}

TEST_CASE("an online round's session takes 50 ticks a second of the app's time, at most five behind",
          "[game][online]") {
    wh::protocol::test::ScriptedLink link;
    wh::sim::Settings settings;
    settings.participant_count = 2;
    settings.local_player = 1;
    settings.participant_versions = {LOGIC_VERSION, LOGIC_VERSION};
    settings.logic_version = LOGIC_VERSION;
    auto session = wh::game::round_session(settings, {&link});
    REQUIRE(session);
    wh::game::OnlinePlay play(std::move(*session), {}, std::make_unique<const wh::sim::setup::PreMatch>(),
                              std::nullopt);
    // Each tick reads the idle link once.
    const auto ticks = [&link] { return link.capacities.size(); };

    // The first tick is at the first call, whenever the app's time is then.
    constexpr std::uint64_t START_MS = 1000;
    play.service(START_MS);
    CHECK(ticks() == 1);
    play.service(START_MS + FrameClock::FRAME_MS - 1);
    CHECK(ticks() == 1);
    play.service(START_MS + FrameClock::FRAME_MS);
    CHECK(ticks() == 2);
    play.service(START_MS + (3 * FrameClock::FRAME_MS));
    CHECK(ticks() == 4);
    // A second late: five ticks, not the 50 missed.
    play.service(START_MS + (53 * FrameClock::FRAME_MS));
    CHECK(ticks() == 9);
    play.service(START_MS + (54 * FrameClock::FRAME_MS));
    CHECK(ticks() == 10);
}

TEST_CASE("a round's session is only for a machine with a player in it", "[game][online]") {
    wh::protocol::test::ScriptedLink link;
    wh::sim::Settings settings;
    settings.participant_count = 2;
    settings.participant_versions = {LOGIC_VERSION, LOGIC_VERSION};
    settings.local_player = -1;
    CHECK(wh::game::round_session(settings, {&link}).error() == "this machine has no player in the round");
    settings.local_player = 0;
    CHECK(wh::game::round_session(settings, {}).error().starts_with("the round's session doesn't set up"));
}

TEST_CASE("an online round with no winner counts no win and goes on, and one ended by a quit is unfinished",
          "[game][online]") {
    Machines machines;
    BothEnds ends = play_round(machines);
    const PlayedRound played = std::move(ends.hosted.played).value();
    // The round finished again from what the host's played, with `results`.
    const auto finished = [&](const wh::sim::RoundResults& results) {
        wh::game::OnlinePlay play(nullptr, played.counted,
                                  std::make_unique<const wh::sim::setup::PreMatch>(played.launched), std::nullopt);
        return play.finish(results, wh::filesystem::GameFolder(machines.game.folder().root()), RANDOM);
    };

    // No team came out on top: nobody wins, and the match goes on.
    wh::sim::RoundResults drawn = played.results;
    drawn.top_team = 0;
    const OnlineRoundEnd draw = finished(drawn);
    CHECK(draw.over == lobby::RoundOver{.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false});
    CHECK(draw.played.has_value());

    // A quit: the round didn't end, and nothing goes on from it.
    wh::sim::RoundResults quit = played.results;
    quit.end_state = wh::sim::EndState::QUIT;
    const OnlineRoundEnd quitted = finished(quit);
    CHECK(quitted.over == lobby::RoundOver{});
    CHECK_FALSE(quitted.played.has_value());
}

TEST_CASE("a round's session has a peer for each of its players, the host on a link to each guest", "[game][online]") {
    constexpr std::int32_t OLDER_VERSION = 480;

    wh::protocol::test::ScriptedLink to_first;
    wh::protocol::test::ScriptedLink to_second;
    wh::sim::Settings settings;
    settings.participant_count = 3;
    settings.participant_versions = {LOGIC_VERSION, OLDER_VERSION, LOGIC_VERSION};
    settings.logic_version = LOGIC_VERSION;

    // The host: the first peer, on a link to each of the two guests.
    settings.local_player = 0;
    const auto hosted = wh::game::round_session(settings, {&to_first, &to_second});
    REQUIRE(hosted.has_value());
    CHECK(hosted.value()->peers() == 3);
    CHECK(hosted.value()->local() == 0);
    CHECK(hosted.value()->host());
    CHECK(hosted.value()->logic_version() == LOGIC_VERSION);
    // A guest less, or one more, has no peer to play.
    CHECK_FALSE(wh::game::round_session(settings, {&to_first}).has_value());

    // The second guest: the third peer, on its link to the host.
    settings.local_player = 2;
    const auto joined = wh::game::round_session(settings, {&to_first});
    REQUIRE(joined.has_value());
    CHECK(joined.value()->peers() == 3);
    CHECK(joined.value()->local() == 2);
    CHECK_FALSE(joined.value()->host());
    CHECK_FALSE(wh::game::round_session(settings, {&to_first, &to_second}).has_value());
}

TEST_CASE(
    "an online round's sound and art load behind its loading screen, each percent told to its peers at once "
    "until its match is taken",
    "[game][online]") {
    constexpr std::int32_t WIDTH = 640;
    constexpr std::int32_t PUBLISH_DISTANCE = 4;
    namespace session = wh::protocol::session;
    Machines machines;
    machines.library_rounds = true;
    machines.install_library_map();
    Match guest = machines.started(GUEST_ROW);
    // The host's end of the connection, heard by a session of its own.
    session::Session host(session::Setup::make({.peers = 2,
                                                .local = HOST_ROW,
                                                .logic_version = LOGIC_VERSION,
                                                .peer_versions = {LOGIC_VERSION, LOGIC_VERSION}},
                                               {&machines.wire.host_end})
                              .value());

    // The host sends before the guest's loading starts: only the loading's
    // service of the session takes it in.
    wh::match_engine::tell_loading(host, 0);
    REQUIRE(machines.wire.client_end.inbox.size() == 1);

    // Set up already: the loading screen shows from the start.
    wh::game::MatchLoading loading(std::move(guest), WIDTH, 0);
    CHECK(loading.set_up());
    CHECK(loading.tells_peers());
    std::uint64_t now = 0;
    std::size_t sent = machines.wire.client_end.sent.size();
    bool sent_while_loading = false;
    while (!loading.done()) {
        static_cast<void>(loading.follow(true, now));
        now += FrameClock::FRAME_MS;
        sent_while_loading = sent_while_loading || machines.wire.client_end.sent.size() > sent;
        sent = machines.wire.client_end.sent.size();
    }

    static_cast<void>(loading.follow(true, now));
    auto loaded = loading.take();
    REQUIRE(loaded);
    CHECK_FALSE(loading.tells_peers());
    CHECK(loaded->sound() != nullptr);
    CHECK(sent_while_loading);
    CHECK(machines.wire.client_end.inbox.empty());

    // The percents, each 4 or more past the one before, from the first
    // step's 0.
    host.service();
    std::vector<std::int32_t> percents;
    for (const session::BlockQueue& from = host.inbound(GUEST_ROW); from.count() != 0; host.pop_inbound(GUEST_ROW)) {
        const session::InboundCommand told = session::inbound_command(from.front());
        if (told.id == static_cast<std::uint32_t>(wh::protocol::commands::Id::LOADING_PERCENT)) {
            REQUIRE(told.payload.size() == 4);
            percents.push_back(told.payload[0]);
        }
    }

    REQUIRE(percents.size() > 1);
    CHECK(percents.front() == 0);
    for (std::size_t index = 1; index < percents.size(); ++index) {
        CHECK(percents[index] - percents[index - 1] >= PUBLISH_DISTANCE);
    }

    // Its session goes before the connection.
    CHECK(loaded->finish_online(RANDOM).has_value());
}
