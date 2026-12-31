// SPDX-License-Identifier: GPL-3.0-or-later
// The recordings of matches, most of them with WORMHEAD rules: what every
// machine saves of one, and that it plays the match again, step by step, whatever
// became of it.
#include <rounds/match_trace.hh>
#include <rounds/restless_player.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/match/match.hh>
#include <wh/game/replays/replay_facts.hh>
#include <wh/game/replays/replay_map.hh>
#include <wh/match_engine/step_feed.hh>
#include <wh/protocol/commands.hh>
#include <wh/protocol/wagame.hh>
#include <wh/sim/command.hh>
#include <wh/sim/state/rules.hh>

#include <support/builtin_schemes_program.hh>
#include <support/installed_schemes.hh>
#include <support/match_access.hh>
#include <support/rounds_rig.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <utility>
#include <vector>

namespace {

namespace wagame = wh::protocol::wagame;

using wh::assets::WormheadRisingWaterRule;
using wh::assets::WormheadTurnEndPolicy;
using wh::assets::WormheadTurnMode;
using wh::controls::Devices;
using wh::game::Match;
using wh::game::MatchEnd;
using wh::game::test::MatchAccess;
using wh::game::test::RoundsRig;
using wh::game::test::RoundsRules;
using wh::game::testing::check_plays_back;
using wh::game::testing::MatchTrace;
using wh::game::testing::recording_file;
using wh::game::testing::RestlessPlayer;
using wh::game::testing::saved_recording;
using wh::protocol::commands::Id;

constexpr std::uint8_t TURN_SECONDS = 6;
constexpr std::uint8_t ROUND_SECONDS = 25;
constexpr WormheadRisingWaterRule RISES_BEFORE_EVERY_TURN{.first_turn = 0, .interval = 1, .rise_pixels = 10};

RoundsRules busy_rules(WormheadTurnMode turn_mode, WormheadTurnEndPolicy turn_end) {
    return {.turn_end = turn_end,
            .retreat_seconds = 3,
            .turn_mode = turn_mode,
            .round_seconds = ROUND_SECONDS,
            .eventful = true,
            .worms_animated = true};
}

// The machines of a match, each with a player who never rests, and what each
// saw its match go through.
class PlayedMatch {
public:
    PlayedMatch(std::size_t peers, const RoundsRules& rules)
        : rig(peers, TURN_SECONDS, std::nullopt, true, rules)
        , devices(peers)
        , traces(peers) {
        constexpr std::uint32_t FIRST_PLAYER = 2'026;
        for (std::size_t slot = 0; slot < peers; ++slot) {
            players.emplace_back(FIRST_PLAYER + static_cast<std::uint32_t>(slot));
            traces[slot].see(*rig.matches[slot]);
        }
    }

    // A frame of each machine that `plays`.
    template <typename F>
    void frame(const F& plays) {
        rig.pump(now_ms);
        for (std::size_t slot = 0; slot < rig.matches.size(); ++slot) {
            if (!plays(slot)) {
                continue;
            }

            players[slot].play(now_ms, devices[slot]);
            rig.step(slot, now_ms, devices[slot]);
            traces[slot].see(*rig.matches[slot]);
        }

        rig.pump(now_ms);
        now_ms += wh::game::test::FRAME_MS;
    }

    void frame() {
        frame([](std::size_t /*slot*/) { return true; });
    }

    void lose_wire_of(std::size_t slot) {
        rig.wires.at(slot - 1).host_end.lost();
        rig.wires.at(slot - 1).client_end.lost();
    }

    [[nodiscard]] std::uint32_t round_of(std::size_t slot) const {
        return MatchAccess::rounds(*rig.matches[slot]).round_number();
    }

    RoundsRig rig;
    std::vector<Devices> devices;
    std::vector<MatchTrace> traces;
    std::vector<RestlessPlayer> players;
    std::uint64_t now_ms = 0;
};

constexpr std::uint64_t LONGEST_MS = std::uint64_t{15} * 60 * 1000;

// The most frames a match with turns in sequence waits for its peers at its
// end, which a playback has none of.
constexpr std::uint32_t LONGEST_END = 200;

std::vector<wagame::RecordedCommand> commands_of(const wagame::File& file) {
    const auto summary = wagame::summarize(file);
    REQUIRE(summary.has_value());
    auto body = wagame::decode_body(file.body, wagame::replay_stream(file, *summary));
    REQUIRE(body.has_value());
    return std::move(*body);
}

std::size_t count_of(const std::vector<wagame::RecordedCommand>& commands, Id id) {
    return static_cast<std::size_t>(std::ranges::count_if(
        commands, [id](const wagame::RecordedCommand& recorded) { return recorded.command.id == id; }));
}

// What the match took of them: all but the recording machine's timing reports,
// which only say how late its frames came.
std::vector<wh::sim::Command> match_commands(const std::vector<wagame::RecordedCommand>& commands) {
    std::vector<wh::sim::Command> taken;
    for (const wagame::RecordedCommand& recorded : commands) {
        if (recorded.command.id != Id::TIMING_REPORT) {
            taken.push_back(wh::match_engine::step_command(recorded.command));
        }
    }

    return taken;
}

// What the recording of a match by `rules` says of it.
wagame::WormheadPart part_of(const wh::assets::WormheadRules& rules, bool online) {
    return {.logic_version = wh::sim::WORMHEAD_LOGIC_VERSION,
            .online = online,
            .rules = wh::assets::write_wormhead_rules(rules).value()};
}

// An offline match of `teams` teams by `rules`, over soon.
wh::game::LocalChoices offline_choices(const wh::assets::WormheadRules& rules, std::int8_t teams = 2) {
    constexpr std::uint32_t MAP_SEED = 1234;
    constexpr std::uint32_t ROLLING_SEED = 0xDEAD'BEEF;
    constexpr int NO_ROUND_TIME = 3;
    constexpr int ROUND_ENDS = 2;
    using wh::match_setup::StepEnds;
    using wh::match_setup::StepWay;

    wh::game::LocalChoices chosen{.scheme = wh::game::MatchScheme(wh::assets::test::made_builtin_schemes()),
                                  .teams = {},
                                  .map = wh::game::seeded_map(MAP_SEED),
                                  .rolling_seed = ROLLING_SEED,
                                  .wormhead_rules = wh::assets::write_wormhead_rules(rules).value()};
    for (std::int8_t team = 0; team < teams; ++team) {
        wh::assets::Team saved;
        saved.name = wh::assets::make_team_name(std::format("Team {}", team));
        REQUIRE(chosen.teams.add(saved, team));
    }

    for (int step = 0; step < NO_ROUND_TIME; ++step) {
        chosen.scheme.step_quick_option(wh::match_setup::QuickOption::ROUND_TIME, StepWay::DOWN, StepEnds::STOP);
    }

    for (int step = 0; step < ROUND_ENDS; ++step) {
        chosen.scheme.step_rule(wh::match_setup::SchemeRule::SUDDEN_DEATH, StepWay::DOWN, StepEnds::STOP);
    }

    return chosen;
}

// How a match on one computer is played.
struct Pace {
    std::uint64_t frame_ms = wh::game::test::FRAME_MS;
    // The player thinks for a while after every few moves, else never rests.
    bool thinks = false;
};

// Plays `match` to its end with the player of `seed`, and tells how many instant
// replays it came to.
std::size_t play_out(Match& match, std::uint32_t seed, MatchTrace& trace, const Pace& pace = {}) {
    constexpr std::uint64_t MOVES_MS = 4'000;
    constexpr std::uint64_t MOVES_AND_THINKS_MS = 16'000;
    trace.see(match);
    Devices devices;
    RestlessPlayer player(seed);
    std::size_t instant_replays = 0;
    std::uint32_t frame = 0;
    for (std::uint64_t now_ms = 0; now_ms < LONGEST_MS && !match.end(); now_ms += pace.frame_ms) {
        if (!pace.thinks || now_ms % MOVES_AND_THINKS_MS < MOVES_MS) {
            player.play(now_ms, devices);
        }

        match.advance(now_ms, devices);
        trace.see(match);
        // The match goes back to the turn's start for one.
        const std::uint32_t before = std::exchange(frame, MatchAccess::frame_number(match));
        instant_replays += frame < before ? 1U : 0U;
    }

    REQUIRE(match.end() == MatchEnd::ROUND_ENDED);
    return instant_replays;
}

}  // namespace

TEST_CASE("every machine's recording of a match with simultaneous turns plays the same match, a leaver's too",
          "[game][online][simultaneous]") {
    const auto turn_end = GENERATE(WormheadTurnEndPolicy::SETTLE, WormheadTurnEndPolicy::IMMEDIATE);
    CAPTURE(turn_end);
    constexpr std::size_t PEERS = 3;
    constexpr std::size_t LEAVER = 1;
    constexpr std::uint32_t LEAVES_IN = 2;
    PlayedMatch played(PEERS, busy_rules(WormheadTurnMode::SIMULTANEOUS, turn_end));
    RoundsRig& rig = played.rig;
    bool left = false;
    while (played.now_ms < LONGEST_MS && (!rig.matches[0]->end() || !rig.matches[2]->end())) {
        played.frame([&](std::size_t slot) { return slot != LEAVER || !left; });
        if (!left && played.round_of(0) == LEAVES_IN) {
            played.lose_wire_of(LEAVER);
            left = true;
        }
    }

    REQUIRE(left);
    std::vector<std::vector<wh::sim::Command>> played_out;
    for (const std::size_t slot : {std::size_t{0}, std::size_t{2}}) {
        CAPTURE(slot);
        Match& match = *rig.matches[slot];
        REQUIRE(match.end() == MatchEnd::ROUND_ENDED);
        CHECK(match.checksum() == rig.matches[0]->checksum());
        const auto file = saved_recording(rig.game, match);
        const wagame::File recorded = recording_file(rig.game, file);
        CHECK(recorded.container_format == wagame::WORMHEAD_FORMAT);
        CHECK(recorded.wormhead == part_of({.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = turn_end}, true));
        const auto commands = commands_of(recorded);
        CHECK(count_of(commands, Id::PLAYER_LEFT) == 1);
        // Under Immediate alone a round opens, and a team's time is its own.
        CHECK((count_of(commands, Id::OPEN_ROUND) > LEAVES_IN) == (turn_end == WormheadTurnEndPolicy::IMMEDIATE));
        played_out.push_back(match_commands(commands));
        CHECK(check_plays_back(rig.game, file, played.traces[slot]) == played.traces[slot].last_frame());
    }

    // The machines played the same match, so they recorded the same one.
    CHECK((played_out.at(0) == played_out.at(1)));

    // The leaver's holds what it saw.
    const auto file = saved_recording(rig.game, *rig.matches[LEAVER]);
    CHECK(check_plays_back(rig.game, file, played.traces[LEAVER]) == played.traces[LEAVER].last_frame());
}

TEST_CASE("a recording of a host who played alone plays the same match", "[game][online][simultaneous]") {
    PlayedMatch played(1, busy_rules(WormheadTurnMode::SIMULTANEOUS, WormheadTurnEndPolicy::IMMEDIATE));
    Match& match = *played.rig.matches[0];
    while (played.now_ms < LONGEST_MS && !match.end()) {
        played.frame();
    }

    REQUIRE(match.end() == MatchEnd::ROUND_ENDED);
    const auto file = saved_recording(played.rig.game, match);
    const wagame::File recorded = recording_file(played.rig.game, file);
    REQUIRE(recorded.wormhead.has_value());
    CHECK(recorded.wormhead.value().online);
    CHECK(count_of(commands_of(recorded), Id::OPEN_ROUND) > 1);
    CHECK(check_plays_back(played.rig.game, file, played.traces[0]) == played.traces[0].last_frame());
}

TEST_CASE("a recording of an online match by WA's rules plays the same match, a host's alone too", "[game][online]") {
    const auto peers = GENERATE(std::size_t{1}, std::size_t{2});
    CAPTURE(peers);
    PlayedMatch played(peers, busy_rules(WormheadTurnMode::SEQUENTIAL, WormheadTurnEndPolicy::SETTLE));
    RoundsRig& rig = played.rig;
    const auto plays = [](const auto& match) { return !match->end(); };
    std::uint32_t frame = 0;
    bool replayed = false;
    while (played.now_ms < LONGEST_MS && std::ranges::any_of(rig.matches, plays)) {
        played.frame();
        const std::uint32_t before = std::exchange(frame, MatchAccess::frame_number(*rig.matches[0]));
        replayed = replayed || frame < before;
    }

    // An instant replay takes the match back to its turn's start. Over a
    // network there is none; a host alone has no network.
    CHECK(replayed == (peers == 1));
    for (std::size_t slot = 0; slot < peers; ++slot) {
        CAPTURE(slot);
        Match& match = *rig.matches[slot];
        REQUIRE(match.end() == MatchEnd::ROUND_ENDED);
        const auto file = saved_recording(rig.game, match);
        const wagame::File recorded = recording_file(rig.game, file);
        CHECK(recorded.container_format == wagame::NEWEST_FORMAT);
        CHECK_FALSE(recorded.wormhead.has_value());
        // The match's end waits for the peers, which a playback has none of.
        const std::uint32_t longest_wait = peers == 1 ? 0 : 200;
        CHECK(check_plays_back(rig.game, file, played.traces[slot]) + longest_wait >= played.traces[slot].last_frame());
    }
}

TEST_CASE("a recording of an online match whose turns end at once plays the same match", "[game][online]") {
    constexpr std::size_t PEERS = 2;
    PlayedMatch played(PEERS, busy_rules(WormheadTurnMode::SEQUENTIAL, WormheadTurnEndPolicy::IMMEDIATE));
    RoundsRig& rig = played.rig;
    while (played.now_ms < LONGEST_MS && (!rig.matches[0]->end() || !rig.matches[1]->end())) {
        played.frame();
    }

    for (std::size_t slot = 0; slot < PEERS; ++slot) {
        CAPTURE(slot);
        Match& match = *rig.matches[slot];
        REQUIRE(match.end() == MatchEnd::ROUND_ENDED);
        const auto file = saved_recording(rig.game, match);
        CHECK(recording_file(rig.game, file).wormhead ==
              part_of({.turn_mode = WormheadTurnMode::SEQUENTIAL, .turn_end = WormheadTurnEndPolicy::IMMEDIATE}, true));
        CHECK(check_plays_back(rig.game, file, played.traces[slot]) + LONGEST_END > played.traces[slot].last_frame());
    }
}

TEST_CASE("the water rises on every machine of a match alike, and in the match's recordings", "[game][online]") {
    const auto turn_mode = GENERATE(WormheadTurnMode::SEQUENTIAL, WormheadTurnMode::SIMULTANEOUS);
    const auto turn_end = GENERATE(WormheadTurnEndPolicy::SETTLE, WormheadTurnEndPolicy::IMMEDIATE);
    CAPTURE(turn_mode, turn_end);
    constexpr std::size_t PEERS = 2;
    constexpr std::uint8_t NUCLEAR_TEST = 1;
    RoundsRules rules = busy_rules(turn_mode, turn_end);
    rules.sudden_death = NUCLEAR_TEST;
    rules.rising_water = RISES_BEFORE_EVERY_TURN;
    PlayedMatch played(PEERS, rules);
    RoundsRig& rig = played.rig;
    const std::int32_t start_level = MatchAccess::water_level(*rig.matches[0]);
    while (played.now_ms < LONGEST_MS && (!rig.matches[0]->end() || !rig.matches[1]->end())) {
        played.frame();
    }

    CHECK(start_level - MatchAccess::water_level(*rig.matches[0]) >= 2 * RISES_BEFORE_EVERY_TURN.rise_pixels);
    for (std::size_t slot = 0; slot < PEERS; ++slot) {
        CAPTURE(slot);
        Match& match = *rig.matches[slot];
        REQUIRE(match.end() == MatchEnd::ROUND_ENDED);
        CHECK(MatchAccess::water_level(match) == MatchAccess::water_level(*rig.matches[0]));
        const auto file = saved_recording(rig.game, match);
        CHECK(recording_file(rig.game, file).wormhead == part_of(wh::game::test::wormhead_rules_of(rules), true));
        const std::uint32_t played_to = check_plays_back(rig.game, file, played.traces[slot]);
        const std::uint32_t last_frame = played.traces[slot].last_frame();
        if (turn_mode == WormheadTurnMode::SIMULTANEOUS) {
            CHECK(played_to == last_frame);
        } else {
            CHECK(played_to + LONGEST_END > last_frame);
        }
    }
}

TEST_CASE("a recording of an offline match with WORMHEAD rules plays the same match", "[game]") {
    using Rules = wh::assets::WormheadRules;
    const auto rules =
        GENERATE(Rules{.turn_mode = WormheadTurnMode::SEQUENTIAL, .turn_end = WormheadTurnEndPolicy::IMMEDIATE},
                 Rules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::SETTLE},
                 Rules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::IMMEDIATE},
                 Rules{.rising_water = RISES_BEFORE_EVERY_TURN});
    CAPTURE(rules.turn_mode, rules.turn_end, rules.rising_water.has_value());
    wh::match_setup::test::SyntheticGame game;
    wh::testing::install_match_files(game, wh::testing::Sky::PAINTED, wh::testing::WindArrows::DRAWN,
                                     wh::testing::animated_worm_sprites());
    auto match =
        Match::start(offline_choices(rules), game.folder().root(),
                     wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings());
    REQUIRE(match.has_value());
    MatchTrace trace;
    play_out(*match, 7, trace);
    const auto file = saved_recording(game, *match);
    CHECK(recording_file(game, file).wormhead == part_of(rules, false));
    CHECK(check_plays_back(game, file, trace) == trace.last_frame());

    // The Replays page tells whose rules it was played by, and shows its map.
    const auto facts = wh::game::read_replay_facts(file);
    REQUIRE(facts.has_value());
    CHECK(facts.value().wormhead);
    CHECK(facts.value().teams.size() == 2);
    CHECK(facts.value().length_ms.has_value());
    CHECK(wh::game::read_logic_version(file) == facts.value().logic_version);
    CHECK(
        wh::game::read_replay_map(file, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()))
            .has_value());
}

TEST_CASE("a match goes on after an instant replay as its recording plays it", "[game]") {
    // The players of matches that come to an instant replay of a turn whose
    // snapshot was taken while the standings still moved, or other worms waited
    // with their turns.
    struct Played {
        WormheadTurnMode turn_mode = WormheadTurnMode::SEQUENTIAL;
        std::uint32_t player = 0;
    };

    const auto played = GENERATE(Played{WormheadTurnMode::SEQUENTIAL, 410}, Played{WormheadTurnMode::SIMULTANEOUS, 23});
    CAPTURE(played.turn_mode, played.player);
    constexpr std::int8_t TEAMS = 4;
    const wh::assets::WormheadRules rules{.turn_mode = played.turn_mode,
                                          .turn_end = WormheadTurnEndPolicy::IMMEDIATE,
                                          .rising_water = RISES_BEFORE_EVERY_TURN};
    wh::match_setup::test::SyntheticGame game;
    wh::testing::install_match_files(game, wh::testing::Sky::PAINTED, wh::testing::WindArrows::DRAWN,
                                     wh::testing::animated_worm_sprites());
    auto match =
        Match::start(offline_choices(rules, TEAMS), game.folder().root(),
                     wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings());
    REQUIRE(match.has_value());
    MatchTrace trace;
    CHECK(play_out(*match, played.player, trace) > 0);
    CHECK(check_plays_back(game, saved_recording(game, *match), trace) == trace.last_frame());
}

TEST_CASE("a match by the original's rules goes on after an instant replay as its recording plays it", "[game]") {
    // A match whose players collect crates in turns that are played again. A crate
    // falls before every turn, as long as the map has room for one.
    constexpr std::uint32_t PLAYER = 2'000;
    constexpr std::int8_t TEAMS = 4;
    constexpr int PERCENT = 100;
    using wh::match_setup::SchemeRule;
    using wh::match_setup::StepEnds;
    using wh::match_setup::StepWay;
    wh::game::LocalChoices chosen = offline_choices({}, TEAMS);
    chosen.wormhead_rules.clear();
    chosen.scheme.step_rule(SchemeRule::SET_NO_CRATE_CHANCE, StepWay::UP, StepEnds::STOP);
    for (int step = 0; step < PERCENT; ++step) {
        chosen.scheme.step_rule(SchemeRule::NO_CRATE_CHANCE, StepWay::DOWN, StepEnds::STOP);
    }

    wh::match_setup::test::SyntheticGame game;
    wh::testing::install_match_files(game, wh::testing::Sky::PAINTED, wh::testing::WindArrows::DRAWN,
                                     wh::testing::animated_worm_sprites());
    auto match = Match::start(chosen, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                              wh::controls::default_bindings());
    REQUIRE(match.has_value());
    MatchTrace trace;
    CHECK(play_out(*match, PLAYER, trace) > 0);
    const auto file = saved_recording(game, *match);
    CHECK_FALSE(recording_file(game, file).wormhead.has_value());
    CHECK(check_plays_back(game, file, trace) == trace.last_frame());
}

TEST_CASE("a match with WORMHEAD rules plays as its recording does at 30 frames a second", "[game]") {
    // A worm left alone for ten seconds calls out, and the match counts them by the
    // display's ticks, of which a slow display has two before some of the steps.
    struct Played {
        wh::assets::WormheadRules rules;
        std::uint32_t player = 0;
    };

    const auto played =
        GENERATE(Played{{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::IMMEDIATE}, 1},
                 Played{{.rising_water = RISES_BEFORE_EVERY_TURN}, 2});
    CAPTURE(played.rules.turn_mode, played.player);
    constexpr Pace THIRTY_A_SECOND{.frame_ms = 33, .thinks = true};
    wh::match_setup::test::SyntheticGame game;
    wh::testing::install_match_files(game, wh::testing::Sky::PAINTED, wh::testing::WindArrows::DRAWN,
                                     wh::testing::animated_worm_sprites());
    auto match =
        Match::start(offline_choices(played.rules), game.folder().root(),
                     wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings());
    REQUIRE(match.has_value());
    MatchTrace trace;
    play_out(*match, played.player, trace, THIRTY_A_SECOND);
    CHECK(check_plays_back(game, saved_recording(game, *match), trace) == trace.last_frame());
}

TEST_CASE("a machine that loses its host saves the match up to there", "[game][online][simultaneous]") {
    const auto turn_end = GENERATE(WormheadTurnEndPolicy::SETTLE, WormheadTurnEndPolicy::IMMEDIATE);
    CAPTURE(turn_end);
    PlayedMatch played(2, busy_rules(WormheadTurnMode::SIMULTANEOUS, turn_end));
    Match& match = *played.rig.matches[1];
    while (played.now_ms < LONGEST_MS && played.round_of(1) < 1) {
        played.frame();
    }

    played.lose_wire_of(1);
    while (played.now_ms < LONGEST_MS && !match.end()) {
        played.frame([](std::size_t slot) { return slot == 1; });
    }

    REQUIRE(match.end() == MatchEnd::HOST_LOST);
    REQUIRE(match.steps() > 0);
    const auto file = saved_recording(played.rig.game, match);
    CHECK(check_plays_back(played.rig.game, file, played.traces[1]) == played.traces[1].last_frame());
}

TEST_CASE("the recordings of machines whose matches differ say from which round on", "[game][online][simultaneous]") {
    RoundsRules rules = busy_rules(WormheadTurnMode::SIMULTANEOUS, WormheadTurnEndPolicy::IMMEDIATE);
    rules.other_seed_slot = std::uint8_t{1};
    PlayedMatch played(2, rules);
    RoundsRig& rig = played.rig;
    while (played.now_ms < LONGEST_MS && (played.round_of(0) < 2 || played.round_of(1) < 2)) {
        played.frame();
    }

    REQUIRE(played.round_of(0) == 2);
    for (std::size_t slot = 0; slot < 2; ++slot) {
        CAPTURE(slot);
        const auto other = static_cast<std::int32_t>(1 - slot);
        const auto file = saved_recording(rig.game, *rig.matches[slot]);
        const auto commands = commands_of(recording_file(rig.game, file));
        // Each round played out says so, right where it starts, with the
        // checksum the other had there.
        CHECK(count_of(commands, Id::CHECKSUM_DISAGREED) == count_of(commands, Id::OPEN_ROUND));
        const auto differs = std::ranges::find_if(commands, [](const wagame::RecordedCommand& recorded) {
            return recorded.command.id == Id::CHECKSUM_DISAGREED;
        });
        REQUIRE(differs != commands.end());
        const auto theirs = static_cast<std::uint32_t>(differs->command.payload.word(0));
        CHECK(differs->command.payload.word(1) == other);
        CHECK(std::ranges::any_of(played.traces[1 - slot].checksums(),
                                  [&](const auto& seen) { return seen.second == theirs; }));
        // Its own match plays back all the same.
        CHECK(check_plays_back(rig.game, file, played.traces[slot]) == played.traces[slot].last_frame());
    }
}

TEST_CASE("a recording of WORMHEAD's own that can't be played says why", "[game]") {
    wh::match_setup::test::SyntheticGame game;
    wh::testing::install_match_files(game);
    auto match =
        Match::start(offline_choices({.turn_mode = WormheadTurnMode::SIMULTANEOUS}), game.folder().root(),
                     wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings());
    REQUIRE(match.has_value());
    const wagame::File saved = recording_file(game, saved_recording(game, *match));
    REQUIRE(saved.wormhead.has_value());
    const auto refusal = [&game](const std::vector<std::uint8_t>& bytes) {
        const auto changed = game.folder().root() / "changed.WAgame";
        std::ofstream(changed, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        const auto loaded =
            Match::load(changed, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                        wh::controls::default_bindings());
        return loaded.error_or("");
    };
    const auto refusal_of = [&](const wagame::WormheadPart& part) {
        wagame::File file = saved;
        file.wormhead = part;
        return refusal(wagame::write(file));
    };
    const wagame::WormheadPart part = saved.wormhead.value();
    CHECK(refusal_of(part).empty());

    // A friend's WORMHEAD may be newer than the player's.
    constexpr const char* NEWER = "it needs a newer version of WORMHEAD";
    wagame::WormheadPart changed = part;
    ++changed.logic_version;
    CHECK(refusal_of(changed) == NEWER);
    changed = part;
    ++changed.rules.at(0);
    CHECK(refusal_of(changed) == NEWER);
    changed.rules = wh::assets::write_wormhead_rules({.ghost_worms = true}).value();
    CHECK(refusal_of(changed) == "WORMHEAD doesn't play these rules yet");
    std::vector<std::uint8_t> bytes = wagame::write(saved);
    constexpr std::size_t FORMAT_AT = 2;
    bytes.at(FORMAT_AT) = std::uint8_t{21};
    bytes.at(FORMAT_AT + 1) = std::uint8_t{0};
    CHECK(refusal(bytes) == "this version of WORMHEAD doesn't know its file format, a newer one may");

    // Rules that change nothing are no match of WORMHEAD's own.
    changed.rules = wh::assets::write_wormhead_rules({}).value();
    CHECK(refusal_of(changed) == "the WORMHEAD rules don't read");

    // Cut off inside WORMHEAD's part.
    constexpr const char* DAMAGED = "it's cut off or damaged";
    bytes = wagame::write(saved);
    bytes.resize(bytes.size() - saved.body.size() - 1);
    CHECK(refusal(bytes) == DAMAGED);

    // Cut off inside the header chunk, and inside the map.
    bytes.resize(saved.map_descriptor.size() + saved.header.size());
    CHECK(refusal(bytes) == DAMAGED);
    bytes.resize(saved.map_descriptor.size());
    CHECK(refusal(bytes) == DAMAGED);

    // Marked as one of the original game's online recordings.
    constexpr std::size_t ONLINE_BYTE = 2;
    wagame::File online = saved;
    online.header.at(ONLINE_BYTE) = std::uint8_t{1};
    CHECK(refusal(wagame::write(online)) == DAMAGED);
}
