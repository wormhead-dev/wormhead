// SPDX-License-Identifier: GPL-3.0-or-later
// The bots of a game hosted on this machine, which join it over real
// connections of the machine's own, and the matches they play.
#include <bots/bot_hands.hh>
#include <bots/bot_place.hh>
#include <bots/bots.hh>
#include <online/game_schemes.hh>
#include <online/lobby_start.hh>
#include <online/online_match.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/assets/maps/map.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/game/teams/new_team.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/round_over.hh>
#include <wh/wormnet/hosted_game.hh>
#include <wh/wormnet/lobby/hosted_lobby.hh>
#include <wh/wormnet/lobby/lobby_round.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <support/installed_schemes.hh>
#include <support/match_access.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace lobby = wh::protocol::lobby;

using wh::app::BotPlace;
using wh::app::Bots;
using wh::assets::SchemeOption;
using wh::assets::WormheadRules;
using wh::assets::WormheadTurnEndPolicy;
using wh::assets::WormheadTurnMode;
using wh::game::Match;
using wh::game::test::MatchAccess;
using wh::wormnet::HostedLobby;
using wh::wormnet::LobbyPlayer;
using wh::wormnet::LobbyTeamRow;

constexpr std::string_view LIBRARY_MAP = "Arena";
constexpr std::uint64_t FRAME_MS = wh::game::FrameClock::FRAME_MS;
constexpr std::uint32_t SEED = 0x5A17;
constexpr std::size_t MOST_PLAYERS = 7;
constexpr WormheadRules AT_ONCE{.turn_mode = WormheadTurnMode::SIMULTANEOUS,
                                .turn_end = WormheadTurnEndPolicy::IMMEDIATE};

std::vector<std::uint8_t> block(const WormheadRules& rules) { return wh::assets::write_wormhead_rules(rules).value(); }

// A game hosted on this machine alone, with its bots, and the match its host
// plays, unseen as theirs are.
struct Garden {
    explicit Garden(const WormheadRules& rules = AT_ONCE, std::optional<std::string>&& asked = std::nullopt)
        : password(std::move(asked)) {
        constexpr std::size_t TABLE_SIZE = 1840;
        constexpr std::uint8_t SPAWN_POINTS = 18;
        wh::testing::install_match_files(game, wh::testing::Sky::PAINTED, wh::testing::WindArrows::DRAWN,
                                         wh::testing::animated_worm_sprites());
        wh::testing::install_library_map(game, LIBRARY_MAP);
        game.write(wh::assets::imgholes_path(LIBRARY_MAP), std::vector<std::uint8_t>(TABLE_SIZE, SPAWN_POINTS));

        wh::wormnet::HostedLobbyOptions options;
        options.game.name = "Garden";
        options.game.player = "Ola";
        options.lobby = wh::app::lobby_start(schemes, 0);
        options.lobby.map = wh::app::hosted_library_map(LIBRARY_MAP);
        options.lobby.password = password;
        options.lobby.wormhead_rules = block(rules);
        hosted = std::make_unique<HostedLobby>(std::move(options), schemes, now());
        bots.use(game.folder().root(), builtins);
        frame();
    }

    [[nodiscard]] std::int64_t now() const { return static_cast<std::int64_t>(now_ms); }

    std::string add() { return bots.add(*hosted, std::optional(password), SEED + ++added, now_ms); }

    [[nodiscard]] BotPlace place() const { return bots.place(*hosted, MOST_PLAYERS); }

    void frame() {
        hosted->update(now());
        bots.follow(*hosted, now_ms);
        now_ms += FRAME_MS;
    }

    [[nodiscard]] bool run(const std::function<bool()>& done) {
        return wh::test::until([&] {
            frame();
            return done();
        });
    }

    // The host's own team.
    void bring_team() {
        wh::assets::Team team = wh::game::new_team(game.folder());
        team.name = wh::assets::make_team_name("Ola");
        REQUIRE(hosted->bring_team(0, wh::assets::loaded_team(team)).has_value());
    }

    // Whether `count` bots are in, each with its team, and ready.
    [[nodiscard]] bool ready(std::size_t count) const {
        const std::vector<LobbyPlayer> players = hosted->players();
        return players.size() == count + 1 && hosted->teams().size() >= count &&
               std::ranges::all_of(players.begin() + 1, players.end(), &LobbyPlayer::ready);
    }

    // A scheme of short turns and rounds, whose match takes two wins.
    void play_short_turns() {
        constexpr std::uint8_t TURN_SECONDS = 5;
        constexpr std::uint8_t ROUND_SECONDS = 25;
        constexpr std::uint8_t ROUND_ENDS = 0;
        lobby::HostedScheme scheme = hosted->scheme();
        const auto set = [&scheme](SchemeOption option, std::uint8_t value) {
            scheme.body.at(std::to_underlying(option)) = value;
        };
        set(SchemeOption::HOT_SEAT_DELAY, 0);
        set(SchemeOption::RETREAT_TIME, 1);
        set(SchemeOption::TURN_TIME, TURN_SECONDS);
        // Negative: seconds, not minutes.
        set(SchemeOption::ROUND_TIME, static_cast<std::uint8_t>(-ROUND_SECONDS));
        set(SchemeOption::SUDDEN_DEATH, ROUND_ENDS);
        set(SchemeOption::NUMBER_OF_WINS, 2);
        scheme.builtin = -1;
        REQUIRE(hosted->lobby()->set_scheme(scheme));
    }

    // Plays the round that started to its end, and tells how it ended.
    lobby::RoundOver play_round() {
        const wh::wormnet::LobbyRound& round = *hosted->round();
        auto made = Match::start_online({.choices = round.choices,
                                         .links = round.links,
                                         .before = online.start_round(round.next_round),
                                         .rounds_before = round.rounds_before},
                                        game.folder().root(), builtins, wh::controls::default_bindings());
        REQUIRE(made.has_value());
        std::optional<Match> match(std::move(*made));
        REQUIRE(match->play_unseen());

        wh::app::BotHands hands(SEED);
        wh::controls::Devices devices;
        const auto play = [&] {
            hands.play(now_ms, match->recording_left_ms().has_value(), devices);
            match->advance(now_ms, devices);
            frame();
            REQUIRE(MatchAccess::rounds(*match).last_round_faults().empty());
            REQUIRE(match->take_parted_peers().empty());
        };
        // The bots' matches are set up in the machine's time, not the test's,
        // which goes slowly until everybody has played a turn.
        constexpr int MOST_FRAMES_TO_A_TURN = 5000;
        wh::test::FramePace slow_pace(std::chrono::milliseconds(1));
        for (int count = 0; count < MOST_FRAMES_TO_A_TURN && MatchAccess::rounds(*match).round_number() == 0; ++count) {
            play();
            slow_pace.frame();
        }

        REQUIRE(MatchAccess::rounds(*match).round_number() > 0);
        constexpr int MOST_FRAMES = 100'000;
        wh::test::FramePace pace;
        for (int count = 0; count < MOST_FRAMES && !match->end(); ++count) {
            play();
            pace.frame();
        }

        rounds = MatchAccess::rounds(*match).round_number();
        auto end = match->finish_online(SEED);
        match.reset();
        REQUIRE(end.has_value());
        static_cast<void>(online.count(end.value().over, std::move(end.value().played)));
        hosted->round_played(end.value().over, end.value().rolling_seed, now());
        return end.value().over;
    }

    const wh::match_setup::test::SyntheticGame game;
    const wh::assets::BuiltinSchemes builtins = wh::testing::folder_builtin_schemes(game.folder().root());
    const wh::app::GameSchemes schemes{builtins};
    std::optional<std::string> password;
    std::uint64_t now_ms = 1000;
    std::uint32_t added = 0;
    std::uint32_t rounds = 0;
    std::unique_ptr<HostedLobby> hosted;
    Bots bots;
    wh::app::OnlineMatch online;
};

}  // namespace

TEST_CASE("a bot joins the game hosted on this machine, brings its team and is ready", "[app]") {
    Garden garden(AT_ONCE, "frog");
    REQUIRE(garden.place() == BotPlace::FREE);
    CHECK_FALSE(garden.bots.any());
    CHECK(garden.add() == "Bot1");
    CHECK(garden.add() == "Bot2");
    CHECK(garden.bots.any());
    REQUIRE(garden.run([&] { return garden.ready(2); }));

    const std::vector<LobbyTeamRow> teams = garden.hosted->teams();
    REQUIRE(teams.size() == 2);
    CHECK(teams[0].name == "Bot 1");
    CHECK(teams[0].owner == "Bot1");
    CHECK(teams[1].name == "Bot 2");
    CHECK(teams[1].owner == "Bot2");

    // The host changes something, which clears every ready: they are ready
    // again.
    REQUIRE(garden.hosted->step_worms(teams[0].slot, 1));
    CHECK_FALSE(garden.ready(2));
    CHECK(garden.run([&] { return garden.ready(2); }));
}

TEST_CASE("bots take the team places the players leave, and one sent away gives its number to the next", "[app]") {
    Garden garden;
    for (std::size_t bot = 0; bot < lobby::TEAM_SLOTS; ++bot) {
        REQUIRE(garden.place() == BotPlace::FREE);
        garden.add();
    }

    // They are on their way still.
    CHECK(garden.place() == BotPlace::FULL);
    REQUIRE(garden.run([&] { return garden.ready(lobby::TEAM_SLOTS); }));
    CHECK(garden.place() == BotPlace::FULL);

    REQUIRE(garden.hosted->kick("Bot3"));
    REQUIRE(garden.run([&] { return garden.place() == BotPlace::FREE; }));
    CHECK(garden.add() == "Bot3");
    CHECK(garden.run([&] { return garden.ready(lobby::TEAM_SLOTS); }));
}

TEST_CASE("bots are ready for a map file too big for one message, picked before they join or after", "[app]") {
    // The first goes in a few pieces, the second in enough that a bot has its
    // team in before the last.
    const std::size_t size = GENERATE(std::size_t{20'000}, std::size_t{150'000});
    const bool before = GENERATE(true, false);
    CAPTURE(size, before);
    Garden garden;
    const auto pick_a_picture = [&] {
        garden.hosted->lobby()->set_map(
            {.named = std::nullopt, .file = std::vector<std::uint8_t>(size), .oldest_version = 0, .fallback = {}});
    };
    if (before) {
        pick_a_picture();
    }

    garden.add();
    garden.add();
    REQUIRE(garden.run([&] { return garden.ready(2); }));
    if (!before) {
        pick_a_picture();
        REQUIRE_FALSE(garden.ready(2));
        REQUIRE(garden.run([&] { return garden.ready(2); }));
    }
}

TEST_CASE("a bot whose team the host takes out leaves the game", "[app]") {
    Garden garden;
    garden.add();
    REQUIRE(garden.run([&] { return garden.ready(1); }));
    REQUIRE(garden.hosted->take_out_team(garden.hosted->teams().front().slot));
    CHECK(garden.run([&] { return garden.hosted->players().size() == 1 && !garden.bots.any(); }));
}

TEST_CASE("the bots go as the game closes, and one that finds no game goes too", "[app]") {
    Garden garden;
    garden.add();
    garden.hosted->close();
    CHECK(garden.run([&] { return !garden.bots.any(); }));
}

TEST_CASE("a bot is ready for simultaneous turns alone, and none finds a place where turns take turns", "[app]") {
    Garden garden(WormheadRules{});
    CHECK(garden.place() == BotPlace::TURNS);
    REQUIRE(garden.hosted->set_wormhead_rules(block(AT_ONCE)));
    CHECK(garden.place() == BotPlace::FREE);
    garden.add();
    REQUIRE(garden.run([&] { return garden.ready(1); }));

    REQUIRE(garden.hosted->set_wormhead_rules(block(WormheadRules{})));
    constexpr int A_WHILE = 100;
    for (int frame = 0; frame < A_WHILE; ++frame) {
        garden.frame();
        CHECK_FALSE(garden.ready(1));
    }

    REQUIRE(garden.hosted->set_wormhead_rules(block(AT_ONCE)));
    CHECK(garden.run([&] { return garden.ready(1); }));
}

TEST_CASE("bots play rounds of simultaneous turns, and are ready for the next round and back in the lobby", "[app]") {
    constexpr std::size_t BOTS = 2;
    Garden garden;
    garden.play_short_turns();
    garden.bring_team();
    for (std::size_t bot = 0; bot < BOTS; ++bot) {
        garden.add();
    }

    REQUIRE(garden.run([&] { return garden.ready(BOTS); }));
    REQUIRE(garden.hosted->press_ready());
    REQUIRE(garden.hosted->start(SEED));
    REQUIRE(garden.run([&] { return garden.hosted->round() != nullptr; }));
    // Nobody more joins a match.
    CHECK(garden.place() == BotPlace::CLOSED);
    REQUIRE(garden.play_round().end == lobby::RoundEnd::NEXT_ROUND);
    CHECK(garden.rounds > 1);

    REQUIRE(garden.run([&] { return garden.hosted->everyone_back() && garden.ready(BOTS); }));
    REQUIRE(garden.hosted->press_ready());
    REQUIRE(garden.hosted->start_next_round());
    REQUIRE(garden.run([&] { return garden.hosted->round() != nullptr; }));
    CHECK(garden.play_round().end != lobby::RoundEnd::UNFINISHED);

    REQUIRE(garden.run([&] { return garden.hosted->can_go_back_to_lobby(); }));
    REQUIRE(garden.hosted->back_to_lobby());
    CHECK(garden.run([&] { return garden.ready(BOTS); }));
}
