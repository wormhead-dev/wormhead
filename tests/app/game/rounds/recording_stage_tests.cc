// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/round_playback.hh>
#include <world_ops.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/team.hh>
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
    for (std::uint64_t now = 0; now < 2000 && !match.end(); now += FRAME_MS) {
        match.advance(now, none);
        if (match.play_out_done() && now >= 1600) {
            break;
        }
    }
    CHECK(match.play_out_done());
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

TEST_CASE("RoundPlayback merges teams in rotating order and gives the local team's cursor", "[game]") {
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
    ActionLog log{.frames = {held, held}};
    const RoundInputs inputs{RoundInput{.team = 1, .frames = log}, RoundInput{.team = 2, .frames = log}};
    wh::game::RoundPlayback playback(match.state, inputs, 1);
    playback.on_event(sim::TurnStarts{.team = 1});
    playback.on_event(sim::CursorReleased{.team = 1});
    playback.on_event(sim::TurnStarts{.team = 2});
    playback.on_event(sim::CursorReleased{.team = 2});

    const std::vector<sim::Command> first = playback.produce(match.state);
    REQUIRE(first.size() == 2);
    CHECK(words(first[0]) == std::vector<std::int32_t>{1});
    CHECK(words(first[1]) == std::vector<std::int32_t>{2});
    const std::vector<sim::Command> second = playback.produce(match.state);
    REQUIRE(second.size() == 2);
    CHECK(words(second[0]) == std::vector<std::int32_t>{2});
    CHECK(words(second[1]) == std::vector<std::int32_t>{1});
    CHECK(playback.keys(match.state).cursor.has_value());
    CHECK(playback.probes().empty());
    CHECK(playback.frames() == 2);
    CHECK(playback.done());

    // No inputs and no local team: no commands, no cursor.
    wh::game::RoundPlayback empty(match.state, {}, 9);
    CHECK(empty.produce(match.state).empty());
    CHECK_FALSE(empty.keys(match.state).cursor.has_value());
    CHECK(empty.done());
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
    static_cast<void>(match->frame());
    auto recorded = match->finish_recording_stage();
    REQUIRE(recorded.has_value());
    CHECK(recorded->frames.size() == 1);
    static_cast<void>(match->frame());
}
