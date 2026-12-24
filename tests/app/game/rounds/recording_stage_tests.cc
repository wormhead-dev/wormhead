// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/recording_stage.hh>
#include <rounds/round_playback.hh>
#include <world_ops.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_look.hh>
#include <wh/ids/sound_ids.hh>

#include <support/builtin_schemes_program.hh>
#include <support/input_match.hh>
#include <support/installed_schemes.hh>
#include <support/match_sound_files.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <format>
#include <memory>
#include <utility>
#include <vector>

using wh::controls::Devices;
using wh::controls::Key;
using wh::controls::KeyEvent;
using wh::game::LocalChoices;
using wh::game::Match;
using wh::game::MatchScheme;
using wh::game::RoundInput;
using wh::game::RoundInputs;
using wh::match_setup::test::SyntheticGame;

namespace {

constexpr std::int32_t WIDTH = 640;
constexpr std::int32_t HEIGHT = 480;
constexpr std::uint64_t FRAME_MS = wh::game::FrameClock::FRAME_MS;

LocalChoices choices(std::int8_t teams) {
    constexpr std::uint32_t MAP_SEED = 1234;
    constexpr std::uint32_t ROLLING_SEED = 0xDEAD'BEEF;

    LocalChoices chosen{.scheme = MatchScheme(wh::assets::test::made_builtin_schemes()),
                        .teams = {},
                        .map = wh::game::seeded_map(MAP_SEED),
                        .rolling_seed = ROLLING_SEED};
    for (std::int8_t team = 0; team < teams; ++team) {
        wh::assets::Team saved;
        saved.name = wh::assets::make_team_name(std::format("Team {}", team));
        REQUIRE(chosen.teams.add(saved, team));
    }

    return chosen;
}

Match started(const SyntheticGame& game) {
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings());
    REQUIRE(match.has_value());
    match->set_backend(wh::game::DrawBackend::CPU);
    REQUIRE(match->show(WIDTH, HEIGHT, {}));
    return std::move(*match);
}

std::vector<std::uint8_t> frame_pixels(Match& match) {
    const wh::game::MatchFrame frame = match.frame();
    const wh::renderer::IndexedSurface& surface = wh::game::testing::pixels_of(frame.drawn);
    return {surface.pixels().begin(), surface.pixels().end()};
}

}  // namespace

TEST_CASE("the recording stage runs a private copy and leaves the real match, picture and sound untouched", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_match_sound(game.folder().root(), wh::ids::EffectSample::CROWD_PART1);
    Match match = started(game);
    const std::uint32_t start_checksum = match.checksum();
    const std::vector<std::uint8_t> before = frame_pixels(match);
    const std::shared_ptr<wh::sound::MatchSound> real_sound = match.sound();
    REQUIRE(real_sound != nullptr);

    REQUIRE(match.start_recording_stage());
    CHECK(match.recording_stage());
    CHECK_FALSE(match.start_recording_stage().has_value());
    CHECK(match.sound() != real_sound);

    Devices devices;
    devices.apply(KeyEvent{.key = Key::LEFT, .down = true});
    for (std::uint64_t now = 0; now < 1500; now += FRAME_MS) {
        match.advance(now, devices);
        if (now % 200 == 0) {
            const std::vector<std::uint8_t> copy = frame_pixels(match);
            CHECK(copy.size() == before.size());
        }
    }
    devices.apply(KeyEvent{.key = Key::LEFT, .down = false});

    auto recorded = match.finish_recording_stage();
    REQUIRE(recorded.has_value());
    CHECK(recorded->team == 1);
    CHECK_FALSE(recorded->frames.empty());
    CHECK_FALSE(match.recording_stage());
    CHECK(match.steps() == 0);
    CHECK(match.checksum() == start_checksum);
    CHECK(match.sound() == real_sound);
    CHECK(frame_pixels(match) == before);
    CHECK_FALSE(match.finish_recording_stage().has_value());

    const RoundInputs bad{RoundInput{.team = 7, .frames = {}}};
    CHECK_FALSE(match.play_out(bad).has_value());
    REQUIRE(match.play_out(RoundInputs{*recorded}).has_value());
    CHECK(match.playing_out());
    CHECK_FALSE(match.play_out({}).has_value());
    CHECK_FALSE(match.start_recording_stage().has_value());

    Devices none;
    for (std::uint64_t now = 0; now < 3000 && !match.end(); now += FRAME_MS) {
        match.advance(now, none);
    }
    CHECK(match.play_out_done());
    CHECK(match.end() == wh::game::MatchEnd::ROUND_ENDED);
    CHECK(match.steps() >= recorded->frames.size());
    static_cast<void>(match.frame());
}

TEST_CASE("a match not shown cannot start or play out a recording stage", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings());
    REQUIRE(match.has_value());
    CHECK_FALSE(match->start_recording_stage().has_value());
    CHECK_FALSE(match->play_out(RoundInputs{}).has_value());
    CHECK_FALSE(match->finish_recording_stage().has_value());
    CHECK_FALSE(match->recording_stage());
    CHECK_FALSE(match->playing_out());
    CHECK_FALSE(match->play_out_done());
}

TEST_CASE("RoundPlayback merges teams in one order per round and the local team's cursor", "[game]") {
    using wh::controls::Action;
    using wh::controls::ActionFrame;
    using wh::controls::ActionLog;
    using wh::controls::testing::InputMatch;
    using wh::controls::testing::words;
    namespace sim = wh::sim;

    InputMatch match(2);
    match.team(2).block.has_turn = 1;
    ActionFrame held;
    held.held.set(Action::WALK_LEFT);
    ActionLog log{.frames = {held, held, held}};
    const RoundInputs inputs{RoundInput{.team = 1, .frames = log}, RoundInput{.team = 2, .frames = log}};
    wh::game::RoundPlayback playback(match.state, inputs, 1, 0);
    playback.on_event(sim::TurnStarts{.team = 1});
    playback.on_event(sim::CursorReleased{.team = 1});
    playback.on_event(sim::TurnStarts{.team = 2});
    playback.on_event(sim::CursorReleased{.team = 2});

    for (std::size_t frame = 0; frame < 3; ++frame) {
        const std::vector<sim::Command> commands = playback.produce(match.state);
        REQUIRE(commands.size() == 2);
        CHECK(words(commands[0]) == std::vector<std::int32_t>{1});
        CHECK(words(commands[1]) == std::vector<std::int32_t>{2});
    }
    CHECK(playback.keys(match.state).cursor.has_value());
    CHECK(playback.probes().empty());
    CHECK(playback.frames() == 3);
    CHECK(playback.round() == 0);
    CHECK(playback.done());

    // The next round turns the starting team, and keeps that order for all
    // of its frames.
    wh::game::RoundPlayback next(match.state, inputs, 1, 1);
    next.on_event(sim::TurnStarts{.team = 1});
    next.on_event(sim::CursorReleased{.team = 1});
    next.on_event(sim::TurnStarts{.team = 2});
    next.on_event(sim::CursorReleased{.team = 2});
    for (std::size_t frame = 0; frame < 3; ++frame) {
        const std::vector<sim::Command> commands = next.produce(match.state);
        REQUIRE(commands.size() == 2);
        CHECK(words(commands[0]) == std::vector<std::int32_t>{2});
        CHECK(words(commands[1]) == std::vector<std::int32_t>{1});
    }
    CHECK(next.done());

    // A local team that is not team 1 supplies its own cursor.
    wh::game::RoundPlayback local_two(match.state, inputs, 2, 0);
    local_two.on_event(sim::TurnStarts{.team = 1});
    local_two.on_event(sim::TurnStarts{.team = 2});
    local_two.on_event(sim::CursorTaken{.team = 2, .x = 40 * 0x10000, .y = 50 * 0x10000});
    const auto local_cursor = local_two.keys(match.state).cursor;
    REQUIRE(local_cursor.has_value());
    CHECK(local_cursor.value().x.raw() == 40 * 0x10000);
    CHECK(local_two.produce(match.state).size() == 2);

    // No inputs and no local team: no commands, no cursor.
    wh::game::RoundPlayback empty(match.state, {}, 9);
    CHECK(empty.produce(match.state).empty());
    CHECK_FALSE(empty.keys(match.state).cursor.has_value());
    CHECK(empty.done());
}

TEST_CASE("RecordingStage finds the local player's team, not team 1 by assumption", "[game]") {
    using wh::controls::testing::InputMatch;
    InputMatch match(2);
    match.state.settings.local_player = 1;
    const auto local = wh::game::RecordingStage::local_team(match.state);
    REQUIRE(local.has_value());
    CHECK(local.value() == 2);
    match.state.settings.local_player = 9;
    CHECK_FALSE(wh::game::RecordingStage::local_team(match.state).has_value());
}

TEST_CASE("the recording stage copies a lit picture's sky shadows", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings());
    REQUIRE(match.has_value());
    REQUIRE(match->show(WIDTH, HEIGHT, {.lighting = wh::game::LightingLevel::HIGH}));
    REQUIRE(match->start_recording_stage());
    Devices devices;
    match->advance(0, devices);
    auto nothing = match->finish_recording_stage();
    REQUIRE(nothing.has_value());
    CHECK(nothing->frames.empty());
    REQUIRE(match->start_recording_stage());
    match->advance(0, devices);
    match->advance(FRAME_MS, devices);
    static_cast<void>(match->frame());
    auto recorded = match->finish_recording_stage();
    REQUIRE(recorded.has_value());
    CHECK(recorded->frames.size() == 1);
    static_cast<void>(match->frame());
}

TEST_CASE("the stage runs its due engine steps and logs one frame for each", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    Match match = started(game);
    REQUIRE(match.start_recording_stage());
    Devices devices;
    devices.apply(KeyEvent{.key = Key::LEFT, .down = true});
    // The same instant makes no frame due, and takes no stage step.
    match.advance(0, devices);
    devices.apply(wh::controls::PointerMotion{.dx = 5, .dy = 0});
    // Three due engine frames (60 ms), all from one displayed frame.
    match.advance(3 * FRAME_MS, devices);
    devices.apply(KeyEvent{.key = Key::LEFT, .down = false});
    const auto recorded = match.finish_recording_stage();
    REQUIRE(recorded.has_value());
    REQUIRE(recorded->frames.size() == 3);
    for (const wh::controls::ActionFrame& frame : recorded->frames.frames) {
        CHECK(frame.held.test(wh::controls::Action::WALK_LEFT));
    }
    // The displayed frame's pointer motion belongs to its first step only.
    CHECK(recorded->frames.frames[0].motion == wh::controls::PointerMotion{.dx = 5, .dy = 0});
    CHECK(recorded->frames.frames[1].motion == wh::controls::PointerMotion{});
    CHECK(recorded->frames.frames[2].motion == wh::controls::PointerMotion{});
}

TEST_CASE("an idle play-out ends once its inputs are done and the round is settled", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    Match match = started(game);
    REQUIRE(match.play_out({}).has_value());
    Devices devices;
    for (std::uint64_t now = 0; now < 10 * FRAME_MS && !match.end(); now += FRAME_MS) {
        match.advance(now, devices);
    }
    CHECK(match.play_out_done());
    CHECK(match.end() == wh::game::MatchEnd::ROUND_ENDED);
    CHECK(match.steps() <= 1);
}

TEST_CASE("a simultaneous play-out waits for physics and effects to settle after its inputs end", "[game]") {
    using wh::controls::Action;
    using wh::controls::ActionFrame;
    using wh::controls::ActionLog;
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const auto rules = wh::assets::write_wormhead_rules({.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS,
                                                         .turn_end = wh::assets::WormheadTurnEndPolicy::SETTLE});
    REQUIRE(rules.has_value());
    LocalChoices chosen = choices(2);
    chosen.wormhead_rules = *rules;
    auto match = Match::start(chosen, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                              wh::controls::default_bindings());
    REQUIRE(match.has_value());
    match->set_backend(wh::game::DrawBackend::CPU);
    REQUIRE(match->show(WIDTH, HEIGHT, {}));

    // A stage frame holding FIRE, replayed into the simultaneous window.
    ActionFrame held;
    held.held.set(Action::FIRE);
    ActionLog log{.frames = {held, held, held}};
    const RoundInputs inputs{RoundInput{.team = 1, .frames = log}};
    REQUIRE(match->play_out(inputs).has_value());
    Devices devices;
    bool saw_unsettled_after_inputs = false;
    for (std::uint64_t now = 0; now < 5000 && !match->end(); now += FRAME_MS) {
        match->advance(now, devices);
        if (match->play_out_done() && !match->end()) {
            saw_unsettled_after_inputs = true;
        }
    }
    CHECK(match->play_out_done());
    CHECK(saw_unsettled_after_inputs);
    CHECK(match->end() == wh::game::MatchEnd::ROUND_ENDED);

    // A clock jump after the stage does not make the real match replay a
    // huge backlog: FrameClock caps the gap.
    Match resumed = started(game);
    REQUIRE(resumed.start_recording_stage());
    Devices idle;
    resumed.advance(0, idle);
    resumed.advance(5 * FRAME_MS, idle);
    REQUIRE(resumed.finish_recording_stage().has_value());
    resumed.advance(5000, idle);
    CHECK(resumed.steps() <= 12);
}
