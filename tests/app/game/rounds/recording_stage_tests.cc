// SPDX-License-Identifier: GPL-3.0-or-later
#include <resources/match_resources.hh>
#include <rounds/recording_stage.hh>
#include <rounds/round_input.hh>
#include <rounds/round_playback.hh>
#include <world/match_world.hh>
#include <world_ops.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_look.hh>
#include <wh/ids/sound_ids.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/gpu/texture.hh>
#include <wh/sim/state/round_gate.hh>

#include <support/builtin_schemes_program.hh>
#include <support/input_match.hh>
#include <support/installed_schemes.hh>
#include <support/match_access.hh>
#include <support/match_sound_files.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using wh::controls::Devices;
using wh::controls::Key;
using wh::controls::KeyEvent;
using wh::game::LocalChoices;
using wh::game::Match;
using wh::game::MatchScheme;
using wh::game::RoundInput;
using wh::game::RoundInputs;
using wh::game::test::MatchAccess;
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

// Mirrors GPURenderer::reads_held() and texture retirement for one FrameOps.
void apply_gpu_frame(std::set<wh::renderer::gpu::TextureId>& held, const wh::renderer::gpu::FrameOps& frame) {
    const auto is_held = [&](wh::renderer::gpu::TextureId id) {
        return held.contains(id) || std::ranges::contains(frame.textures, id, &wh::renderer::gpu::Texture::id);
    };

    for (const wh::renderer::gpu::Op& op : frame.ops) {
        if (const auto* blit = std::get_if<wh::renderer::gpu::Blit>(&op)) {
            REQUIRE(is_held(blit->source));
            REQUIRE((!blit->table || is_held(*blit->table)));
        } else if (const auto* dither = std::get_if<wh::renderer::gpu::Dither>(&op)) {
            REQUIRE(is_held(dither->source));
        }
    }

    for (const wh::renderer::gpu::Texture& texture : frame.textures) {
        CHECK_FALSE(std::ranges::contains(frame.retired, texture.id));
        held.insert(texture.id);
    }

    for (const wh::renderer::gpu::TextureId id : frame.retired) {
        held.erase(id);
    }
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

    REQUIRE(MatchAccess::rounds(match).start_recording_stage());
    CHECK(match.recording_stage());
    CHECK_FALSE(MatchAccess::rounds(match).start_recording_stage().has_value());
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

    auto recorded = MatchAccess::rounds(match).finish_recording_stage();
    REQUIRE(recorded.has_value());
    CHECK(recorded->team == 1);
    CHECK_FALSE(recorded->frames.empty());
    CHECK_FALSE(match.recording_stage());
    CHECK(match.steps() == 0);
    CHECK(match.checksum() == start_checksum);
    CHECK(match.sound() == real_sound);
    CHECK(frame_pixels(match) == before);
    CHECK_FALSE(MatchAccess::rounds(match).finish_recording_stage().has_value());

    const RoundInputs bad{RoundInput{.team = 7, .frames = {}}};
    CHECK_FALSE(MatchAccess::rounds(match).play_out(bad, 0).has_value());
    REQUIRE(MatchAccess::rounds(match).play_out(RoundInputs{*recorded}, 0).has_value());
    CHECK(MatchAccess::rounds(match).playing_out());
    CHECK_FALSE(MatchAccess::rounds(match).play_out({}, 0).has_value());
    CHECK_FALSE(MatchAccess::rounds(match).start_recording_stage().has_value());

    Devices none;
    for (std::uint64_t now = 0; now < 3000 && MatchAccess::rounds(match).playing_out(); now += FRAME_MS) {
        match.advance(now, none);
    }
    CHECK(MatchAccess::rounds(match).play_out_done());
    CHECK_FALSE(MatchAccess::rounds(match).playing_out());
    CHECK_FALSE(match.end().has_value());
    CHECK(match.sound() == real_sound);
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
    CHECK_FALSE(MatchAccess::rounds(*match).start_recording_stage().has_value());
    CHECK_FALSE(MatchAccess::rounds(*match).play_out(RoundInputs{}, 0).has_value());
    CHECK_FALSE(MatchAccess::rounds(*match).finish_recording_stage().has_value());
    CHECK_FALSE(match->recording_stage());
    CHECK_FALSE(MatchAccess::rounds(*match).playing_out());
    CHECK_FALSE(MatchAccess::rounds(*match).play_out_done());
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
    wh::game::RoundPlayback playback(match.state, inputs, 1);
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
    wh::game::RoundPlayback next(match.state, inputs, 1, {.round = 1});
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
    wh::game::RoundPlayback local_two(match.state, inputs, 2);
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

TEST_CASE("RoundPlayback applies panel_line_height to each team's WeaponPanel", "[game]") {
    using wh::controls::ActionLog;
    using wh::controls::testing::InputMatch;
    namespace sim = wh::sim;
    InputMatch match(2);
    const RoundInputs inputs{RoundInput{.team = 1, .frames = ActionLog{}},
                             RoundInput{.team = 2, .frames = ActionLog{}}};

    wh::game::RoundPlayback zero_height(match.state, inputs, 1);
    wh::game::RoundPlayback with_height(match.state, inputs, 1, {.panel_line_height = 12});
    zero_height.on_event(sim::TurnStarts{.team = 1});
    zero_height.on_event(sim::TurnStarts{.team = 2});
    with_height.on_event(sim::TurnStarts{.team = 1});
    with_height.on_event(sim::TurnStarts{.team = 2});
    // First produce settles TurnStarts and starts each WeaponPanel; open both
    // panels and produce once more so WeaponPanel::update() rebuilds heights.
    static_cast<void>(zero_height.produce(match.state));
    static_cast<void>(with_height.produce(match.state));

    REQUIRE(zero_height.team_input(1) != nullptr);
    REQUIRE(zero_height.team_input(2) != nullptr);
    REQUIRE(with_height.team_input(1) != nullptr);
    REQUIRE(with_height.team_input(2) != nullptr);
    zero_height.team_input(1)->panel().open_panel(zero_height.team_input(1)->focus().pointer);
    zero_height.team_input(2)->panel().open_panel(zero_height.team_input(2)->focus().pointer);
    with_height.team_input(1)->panel().open_panel(with_height.team_input(1)->focus().pointer);
    with_height.team_input(2)->panel().open_panel(with_height.team_input(2)->focus().pointer);
    static_cast<void>(zero_height.produce(match.state));
    static_cast<void>(with_height.produce(match.state));

    CHECK(zero_height.team_input(1)->panel().height() > 0);
    CHECK(zero_height.team_input(2)->panel().height() > 0);
    CHECK(with_height.team_input(1)->panel().height() == zero_height.team_input(1)->panel().height() + 12);
    CHECK(with_height.team_input(2)->panel().height() == zero_height.team_input(2)->panel().height() + 12);
    CHECK(with_height.team_input(9) == nullptr);
}

TEST_CASE("the recording stage copies a lit picture's sky shadows", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings());
    REQUIRE(match.has_value());
    REQUIRE(match->show(WIDTH, HEIGHT, {.lighting = wh::game::LightingLevel::HIGH}));
    REQUIRE(MatchAccess::rounds(*match).start_recording_stage());
    Devices devices;
    match->advance(0, devices);
    auto nothing = MatchAccess::rounds(*match).finish_recording_stage();
    REQUIRE(nothing.has_value());
    CHECK(nothing->frames.empty());
    REQUIRE(MatchAccess::rounds(*match).start_recording_stage());
    match->advance(0, devices);
    match->advance(FRAME_MS, devices);
    static_cast<void>(match->frame());
    auto recorded = MatchAccess::rounds(*match).finish_recording_stage();
    REQUIRE(recorded.has_value());
    CHECK(recorded->frames.size() == 1);
    static_cast<void>(match->frame());
}

TEST_CASE("the stage runs its due engine steps and logs one frame for each", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    Match match = started(game);
    REQUIRE(MatchAccess::rounds(match).start_recording_stage());
    Devices devices;
    devices.apply(KeyEvent{.key = Key::LEFT, .down = true});
    // The same instant makes no frame due, and takes no stage step.
    match.advance(0, devices);
    devices.apply(wh::controls::PointerMotion{.dx = 5, .dy = 0});
    // Three due engine frames (60 ms), all from one displayed frame.
    match.advance(3 * FRAME_MS, devices);
    devices.apply(KeyEvent{.key = Key::LEFT, .down = false});
    const auto recorded = MatchAccess::rounds(match).finish_recording_stage();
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
    REQUIRE(MatchAccess::rounds(match).play_out({}, 0).has_value());
    Devices devices;
    for (std::uint64_t now = 0; now < 10 * FRAME_MS && MatchAccess::rounds(match).playing_out(); now += FRAME_MS) {
        match.advance(now, devices);
    }
    CHECK(MatchAccess::rounds(match).play_out_done());
    CHECK_FALSE(MatchAccess::rounds(match).playing_out());
    CHECK_FALSE(match.end().has_value());
    CHECK(match.sound() != nullptr);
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
    REQUIRE(MatchAccess::rounds(*match).play_out(inputs, 0).has_value());
    Devices devices;
    bool saw_unsettled_after_inputs = false;
    for (std::uint64_t now = 0; now < 5000 && MatchAccess::rounds(*match).playing_out(); now += FRAME_MS) {
        match->advance(now, devices);
        if (MatchAccess::rounds(*match).play_out_done() && MatchAccess::rounds(*match).playing_out()) {
            saw_unsettled_after_inputs = true;
        }
    }
    CHECK(MatchAccess::rounds(*match).play_out_done());
    CHECK(saw_unsettled_after_inputs);
    CHECK_FALSE(MatchAccess::rounds(*match).playing_out());
    CHECK_FALSE(match->end().has_value());
    CHECK(match->sound() != nullptr);

    // A clock jump after the stage does not make the real match replay a
    // huge backlog: FrameClock caps the gap.
    Match resumed = started(game);
    REQUIRE(MatchAccess::rounds(resumed).start_recording_stage());
    Devices idle;
    resumed.advance(0, idle);
    resumed.advance(5 * FRAME_MS, idle);
    REQUIRE(MatchAccess::rounds(resumed).finish_recording_stage().has_value());
    resumed.advance(5000, idle);
    CHECK(resumed.steps() <= 12);
}

TEST_CASE("RecordingStage preserves ObjectIds when removed objects precede live worms and crates", "[game]") {
    namespace sim = wh::sim;
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const LocalChoices chosen = choices(2);
    wh::match_setup::LiveChoices live;
    std::ranges::copy(chosen.scheme.bytes(), live.scheme.begin());
    live.builtin_scheme = static_cast<std::int8_t>(chosen.scheme.builtin());
    live.teams.assign(chosen.teams.teams().begin(), chosen.teams.teams().end());
    live.rolling_seed = chosen.rolling_seed;
    live.map_thm = wh::assets::write_generated_thm(wh::game::map_header(chosen.map).value());
    auto request = wh::match_setup::live_request(live, wh::testing::folder_builtin_schemes(game.folder().root()));
    REQUIRE(request.has_value());
    auto set_up =
        wh::match_setup::set_up_match(request->request, request->land, game.folder(), wh::match_setup::GfxArchive::GFX);
    REQUIRE(set_up.has_value());

    sim::MatchState& state = set_up->built->state;
    // Remove an object created before live worms/crates so sim::read_state
    // would renumber their ObjectIds while MatchView keeps the old IDs.
    const sim::ObjectId doomed = state.objects.add(state.objects.root(), sim::Fire{});
    sim::Worm worm{};
    worm.entity.block.state = 101;
    worm.block.team = 1;
    worm.block.slot = 1;
    const sim::ObjectId worm_id = state.objects.add(state.objects.root(), worm);
    const sim::ObjectId crate_id = state.objects.add(state.objects.root(), sim::Crate{});
    state.objects.remove(doomed);
    state.objects.sweep();

    auto resources = wh::game::MatchResources::load(game.folder(), wh::assets::BASE_LANGUAGE,
                                                    std::move(set_up->land_dat), set_up->built->settings, WIDTH);
    REQUIRE(resources.has_value());
    wh::game::MatchWorld world(**resources, set_up->built->settings, state, WIDTH, HEIGHT, {},
                               wh::game::DrawBackend::CPU);
    world.after_step(state);
    world.display_tick(state);
    static_cast<void>(world.frame(state, {}));

    wh::controls::MatchInput live_input(
        wh::controls::ActionReader(wh::controls::EdgeModel::WA, wh::controls::default_bindings()));
    auto stage =
        wh::game::RecordingStage::start(state, set_up->built->settings, set_up->start_checksum, live_input, **resources,
                                        world, nullptr, [] { return std::uint64_t{0}; }, WIDTH, HEIGHT, {});
    REQUIRE(stage.has_value());
    CHECK(stage->get()->match().objects.find(worm_id) != nullptr);
    CHECK(stage->get()->match().objects.find(crate_id) != nullptr);

    Devices devices;
    stage->get()->begin_frame(devices, {});
    static_cast<void>(stage->get()->step());
    stage->get()->world()->display_tick(stage->get()->match());
    static_cast<void>(stage->get()->world()->frame(stage->get()->match(), {}));
}

TEST_CASE("a Match destroyed with an active recording stage releases stage resources cleanly", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    Match match = started(game);
    REQUIRE(MatchAccess::rounds(match).start_recording_stage());
    Devices devices;
    match.advance(0, devices);
    match.advance(FRAME_MS, devices);
    static_cast<void>(frame_pixels(match));
    CHECK(match.recording_stage());
}

TEST_CASE("SDL TextureIds stay held across pre-stage, stage and post-stage frames and match forwards stage calls",
          "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings());
    REQUIRE(match.has_value());
    match->set_backend(wh::game::DrawBackend::SDL);
    REQUIRE(match->show(WIDTH, HEIGHT, {}));

    std::set<wh::renderer::gpu::TextureId> held;
    const auto render_and_check = [&] {
        const wh::game::MatchFrame frame = match->frame();
        apply_gpu_frame(held, wh::game::testing::ops_of(frame.drawn));
    };

    Devices devices;
    match->advance(0, devices);
    render_and_check();
    match->resize({.world = {.width = 800, .height = 600}, .hud = std::nullopt});

    REQUIRE(MatchAccess::rounds(*match).start_recording_stage());
    match->skip_fade_in();
    match->pan_camera(10, -5);
    match->resize({.world = {.width = 640, .height = 480}, .hud = std::nullopt});
    match->forget();
    for (std::uint64_t now = 0; now < 4 * FRAME_MS; now += FRAME_MS) {
        match->advance(now, devices);
        render_and_check();
    }
    match->set_backend(wh::game::DrawBackend::CPU);
    CHECK(match->backend() == wh::game::DrawBackend::CPU);
    static_cast<void>(frame_pixels(*match));
    match->set_backend(wh::game::DrawBackend::SDL);
    held.clear();
    render_and_check();

    REQUIRE(MatchAccess::rounds(*match).finish_recording_stage().has_value());
    render_and_check();
    match->advance(FRAME_MS, devices);
    render_and_check();
}

TEST_CASE("the stage preserves motion, repeats and elapsed across due==0 frames and puts elapsed on step 0 only",
          "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    Match match = started(game);
    REQUIRE(MatchAccess::rounds(match).start_recording_stage());

    Devices devices;
    devices.apply(KeyEvent{.key = Key::LEFT, .down = true});
    match.advance(0, devices);

    // 10 ms (< 20 ms): due == 0, but motion, repeat stroke and elapsed must
    // survive into the next logged step.
    devices.apply(wh::controls::PointerMotion{.dx = 7, .dy = -2});
    devices.apply(KeyEvent{.key = Key::LEFT, .down = true});
    match.advance(10, devices);

    devices.apply(wh::controls::PointerMotion{.dx = 3, .dy = 4});
    match.advance(FRAME_MS, devices);

    // 60 ms jump: due == 3, elapsed belongs to step 0 of the burst only.
    match.advance(4 * FRAME_MS, devices);
    devices.apply(KeyEvent{.key = Key::LEFT, .down = false});

    const auto recorded = MatchAccess::rounds(match).finish_recording_stage();
    REQUIRE(recorded.has_value());
    REQUIRE(recorded->frames.size() == 4);
    CHECK(recorded->frames.frames[0].motion == wh::controls::PointerMotion{.dx = 10, .dy = 2});
    CHECK(recorded->frames.frames[0].repeated.test(wh::controls::Action::WALK_LEFT));
    CHECK(recorded->frames.frames[0].engine.elapsed == wh::math::Fixed::ONE_RAW);

    CHECK(recorded->frames.frames[1].engine.elapsed == 3 * wh::math::Fixed::ONE_RAW);
    CHECK(recorded->frames.frames[2].engine.elapsed == 0);
    CHECK(recorded->frames.frames[3].engine.elapsed == 0);
    CHECK(recorded->frames.frames[2].motion == wh::controls::PointerMotion{});
    CHECK(recorded->frames.frames[3].motion == wh::controls::PointerMotion{});
}

TEST_CASE("a second recording stage resets its clock and runs zero frames on its first advance", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    Match match = started(game);
    Devices devices;

    REQUIRE(MatchAccess::rounds(match).start_recording_stage());
    match.advance(0, devices);
    match.advance(5 * FRAME_MS, devices);
    const auto first = MatchAccess::rounds(match).finish_recording_stage();
    REQUIRE(first.has_value());
    CHECK(first->frames.size() == 5);

    match.advance(100 * FRAME_MS, devices);
    REQUIRE(MatchAccess::rounds(match).start_recording_stage());
    match.advance(100 * FRAME_MS, devices);
    const auto second = MatchAccess::rounds(match).finish_recording_stage();
    REQUIRE(second.has_value());
    CHECK(second->frames.empty());
}

TEST_CASE("play-out keeps the match and sound alive so a second round records and plays out", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_match_sound(game.folder().root(), wh::ids::EffectSample::CROWD_PART1);
    Match match = started(game);
    const std::shared_ptr<wh::sound::MatchSound> real_sound = match.sound();
    REQUIRE(real_sound != nullptr);
    Devices devices;

    // Round 0.
    REQUIRE(MatchAccess::rounds(match).start_recording_stage());
    devices.apply(KeyEvent{.key = Key::LEFT, .down = true});
    match.advance(0, devices);
    match.advance(3 * FRAME_MS, devices);
    devices.apply(KeyEvent{.key = Key::LEFT, .down = false});
    const auto round0 = MatchAccess::rounds(match).finish_recording_stage();
    REQUIRE(round0.has_value());
    REQUIRE(round0->frames.size() == 3);

    REQUIRE(MatchAccess::rounds(match).play_out(RoundInputs{*round0}, 0).has_value());
    for (std::uint64_t now = 0; now < 1000 && MatchAccess::rounds(match).playing_out(); now += FRAME_MS) {
        match.advance(now, devices);
    }
    CHECK(MatchAccess::rounds(match).play_out_done());
    CHECK_FALSE(MatchAccess::rounds(match).playing_out());
    CHECK_FALSE(match.end().has_value());
    CHECK(match.sound() == real_sound);
    const std::size_t after_round0 = match.steps();
    const std::uint32_t checksum_after_round0 = match.checksum();
    CHECK(after_round0 >= 3);

    // Round 1 from the settled state left by round 0.
    REQUIRE(MatchAccess::rounds(match).start_recording_stage());
    devices.apply(KeyEvent{.key = Key::RIGHT, .down = true});
    match.advance(200, devices);
    match.advance(200 + 3 * FRAME_MS, devices);
    devices.apply(KeyEvent{.key = Key::RIGHT, .down = false});
    const auto round1 = MatchAccess::rounds(match).finish_recording_stage();
    REQUIRE(round1.has_value());
    REQUIRE(round1->frames.size() == 3);

    REQUIRE(MatchAccess::rounds(match).play_out(RoundInputs{*round1}, 1).has_value());
    for (std::uint64_t now = 200; now < 1200 && MatchAccess::rounds(match).playing_out(); now += FRAME_MS) {
        match.advance(now, devices);
    }
    CHECK(MatchAccess::rounds(match).play_out_done());
    CHECK_FALSE(MatchAccess::rounds(match).playing_out());
    CHECK_FALSE(match.end().has_value());
    CHECK(match.sound() == real_sound);
    CHECK(match.steps() >= after_round0 + 3);
    CHECK(match.checksum() != checksum_after_round0);
}

TEST_CASE("the recording takes the pointer's motion once and keeps it over held steps", "[game]") {
    namespace sim = wh::sim;
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const LocalChoices chosen = choices(2);
    wh::match_setup::LiveChoices live;
    std::ranges::copy(chosen.scheme.bytes(), live.scheme.begin());
    live.builtin_scheme = static_cast<std::int8_t>(chosen.scheme.builtin());
    live.teams.assign(chosen.teams.teams().begin(), chosen.teams.teams().end());
    live.rolling_seed = chosen.rolling_seed;
    live.map_thm = wh::assets::write_generated_thm(wh::game::map_header(chosen.map).value());
    auto request = wh::match_setup::live_request(live, wh::testing::folder_builtin_schemes(game.folder().root()));
    REQUIRE(request.has_value());
    auto set_up =
        wh::match_setup::set_up_match(request->request, request->land, game.folder(), wh::match_setup::GfxArchive::GFX);
    REQUIRE(set_up.has_value());

    sim::MatchState& state = set_up->built->state;
    auto resources = wh::game::MatchResources::load(game.folder(), wh::assets::BASE_LANGUAGE,
                                                    std::move(set_up->land_dat), set_up->built->settings, WIDTH);
    REQUIRE(resources.has_value());
    wh::game::MatchWorld world(**resources, set_up->built->settings, state, WIDTH, HEIGHT, {},
                               wh::game::DrawBackend::CPU);
    wh::controls::MatchInput live_input(
        wh::controls::ActionReader(wh::controls::EdgeModel::WA, wh::controls::default_bindings()));
    auto stage =
        wh::game::RecordingStage::start(state, set_up->built->settings, set_up->start_checksum, live_input, **resources,
                                        world, nullptr, [] { return std::uint64_t{0}; }, WIDTH, HEIGHT, {});
    REQUIRE(stage.has_value());

    // begin_frame() takes the motion, so what the devices give next is new.
    Devices devices;
    devices.apply(wh::controls::PointerMotion{.dx = 5, .dy = -3});
    stage->get()->begin_frame(devices, {.elapsed = wh::math::Fixed::ONE_RAW});
    REQUIRE(devices.motion() == wh::controls::PointerMotion{});
    REQUIRE(stage->get()->step().steps == 1);
    stage->get()->begin_frame(devices, {.elapsed = wh::math::Fixed::ONE_RAW});
    REQUIRE(devices.motion() == wh::controls::PointerMotion{});
    REQUIRE(stage->get()->step().steps == 1);
    devices.apply(wh::controls::PointerMotion{.dx = 2, .dy = 1});
    stage->get()->begin_frame(devices, {.elapsed = wh::math::Fixed::ONE_RAW});
    REQUIRE(devices.motion() == wh::controls::PointerMotion{});
    REQUIRE(stage->get()->step().steps == 1);

    // Held step 0 preserves motion, repeated stroke and elapsed for step 1.
    devices.apply(KeyEvent{.key = Key::LEFT, .down = true});
    stage->get()->begin_frame(devices, {.elapsed = wh::math::Fixed::ONE_RAW});
    static_cast<void>(stage->get()->step());
    devices.apply(KeyEvent{.key = Key::LEFT, .down = true});
    devices.apply(wh::controls::PointerMotion{.dx = 4, .dy = 6});
    stage->get()->begin_frame(devices, {.elapsed = wh::math::Fixed::ONE_RAW});
    stage->get()->engine().suspend_display(true);
    const auto held = stage->get()->step();
    CHECK(held.steps == 0);
    CHECK(held.outcome == wh::match_engine::FrameOutcome::HELD);
    stage->get()->engine().suspend_display(false);
    REQUIRE(stage->get()->step().steps == 1);
    REQUIRE(stage->get()->step().steps == 1);

    const auto& frames = stage->get()->log().frames;
    REQUIRE(frames.size() == 6);
    CHECK(frames[0].motion == wh::controls::PointerMotion{.dx = 5, .dy = -3});
    CHECK(frames[1].motion == wh::controls::PointerMotion{});
    CHECK(frames[2].motion == wh::controls::PointerMotion{.dx = 2, .dy = 1});
    CHECK(frames[4].motion == wh::controls::PointerMotion{.dx = 4, .dy = 6});
    CHECK(frames[4].repeated.test(wh::controls::Action::WALK_LEFT));
    CHECK(frames[4].engine.elapsed == wh::math::Fixed::ONE_RAW);
    CHECK(frames[5].motion == wh::controls::PointerMotion{});
    CHECK_FALSE(frames[5].repeated.test(wh::controls::Action::WALK_LEFT));
    CHECK(frames[5].engine.elapsed == 0);
}

TEST_CASE("post-stage SDL frames retire every stage texture id across rounds", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings());
    REQUIRE(match.has_value());
    match->set_backend(wh::game::DrawBackend::SDL);
    REQUIRE(match->show(WIDTH, HEIGHT, {}));

    std::set<wh::renderer::gpu::TextureId> held;
    const auto render = [&]() -> wh::renderer::gpu::FrameOps {
        const wh::game::MatchFrame frame = match->frame();
        const wh::renderer::gpu::FrameOps& ops = wh::game::testing::ops_of(frame.drawn);
        apply_gpu_frame(held, ops);
        return ops;
    };

    Devices devices;
    match->advance(0, devices);
    static_cast<void>(render());

    for (std::uint64_t round = 0; round < 2; ++round) {
        const std::uint64_t base_ms = round * 1000;
        REQUIRE(MatchAccess::rounds(*match).start_recording_stage());
        std::set<wh::renderer::gpu::TextureId> stage_uploaded;
        for (std::uint64_t offset = 0; offset < 4 * FRAME_MS; offset += FRAME_MS) {
            match->advance(base_ms + offset, devices);
            const wh::renderer::gpu::FrameOps ops = render();
            for (const auto& texture : ops.textures) {
                stage_uploaded.insert(texture.id);
            }
        }
        REQUIRE_FALSE(stage_uploaded.empty());

        const auto recorded = MatchAccess::rounds(*match).finish_recording_stage();
        REQUIRE(recorded.has_value());

        const wh::renderer::gpu::FrameOps post_ops = render();
        std::set<wh::renderer::gpu::TextureId> post_uploaded;
        for (const auto& texture : post_ops.textures) {
            post_uploaded.insert(texture.id);
        }
        CHECK(held == post_uploaded);
        for (const auto id : stage_uploaded) {
            CHECK_FALSE(held.contains(id));
        }

        REQUIRE(
            MatchAccess::rounds(*match).play_out(RoundInputs{*recorded}, static_cast<std::size_t>(round)).has_value());
        // A multi-second gap before play-out's first advance runs zero catch-up
        // frames because play_out() resets the clock and timing carry.
        const std::size_t steps_before = match->steps();
        match->advance(base_ms + 5000, devices);
        CHECK(match->steps() == steps_before);
        for (std::uint64_t offset = FRAME_MS; offset < 500 && MatchAccess::rounds(*match).playing_out();
             offset += FRAME_MS) {
            match->advance(base_ms + 5000 + offset, devices);
        }
        CHECK(MatchAccess::rounds(*match).play_out_done());
        CHECK_FALSE(MatchAccess::rounds(*match).playing_out());
    }
}

TEST_CASE("RecordingStage skips eliminated local teams when selecting the team to record", "[game][recording]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const LocalChoices chosen = choices(2);
    const wh::assets::BuiltinSchemes builtins = wh::testing::folder_builtin_schemes(game.folder().root());
    wh::match_setup::LiveChoices live;
    std::ranges::copy(chosen.scheme.bytes(), live.scheme.begin());
    live.builtin_scheme = static_cast<std::int8_t>(chosen.scheme.builtin());
    live.teams.assign(chosen.teams.teams().begin(), chosen.teams.teams().end());
    live.map_thm = wh::assets::write_generated_thm(wh::game::map_header(chosen.map).value());
    live.rolling_seed = chosen.rolling_seed;
    auto request = wh::match_setup::live_request(live, builtins);
    REQUIRE(request.has_value());
    auto set_up =
        wh::match_setup::set_up_match(request->request, request->land, game.folder(), wh::match_setup::GfxArchive::GFX);
    REQUIRE(set_up.has_value());

    wh::sim::MatchState& state = set_up->built->state;
    for (auto& node : state.objects) {
        if (auto* team = std::get_if<wh::sim::Team>(&node.kind)) {
            team->block.player = state.settings.local_player;
        }
    }
    for (std::size_t slot = 0; slot < 2; ++slot) {
        state.settings.roster.at(slot).player = static_cast<std::int8_t>(state.settings.local_player);
    }
    REQUIRE(wh::sim::round_team(state, state.settings.local_player) == 1U);

    // Team 1 is out while team 2 stays alive, whether it was eliminated or all
    // of its worms have died: RecordingStage selects and records team 2.
    if (GENERATE(true, false)) {
        state.data.teams.teams.at(0).eliminated = 1;
    } else {
        for (wh::sim::WormRecord& worm : state.data.teams.teams.at(0).worms) {
            worm.health = 0;
        }
    }
    CHECK(wh::sim::round_team(state, state.settings.local_player) == 2U);

    auto resources = wh::game::MatchResources::load(game.folder(), wh::assets::BASE_LANGUAGE,
                                                    std::move(set_up->land_dat), set_up->built->settings, WIDTH);
    REQUIRE(resources.has_value());
    wh::game::MatchWorld world(**resources, set_up->built->settings, state, WIDTH, HEIGHT, {},
                               wh::game::DrawBackend::CPU);
    wh::controls::MatchInput live_input(
        wh::controls::ActionReader(wh::controls::EdgeModel::WA, wh::controls::default_bindings()));
    auto stage =
        wh::game::RecordingStage::start(state, set_up->built->settings, set_up->start_checksum, live_input, **resources,
                                        world, nullptr, [] { return std::uint64_t{0}; }, WIDTH, HEIGHT, {});
    REQUIRE(stage.has_value());
    CHECK(stage.value()->team() == 2);

    // When every local team is eliminated, no team is selected.
    state.data.teams.teams.at(1).eliminated = 1;
    CHECK(wh::sim::round_team(state, state.settings.local_player) == 0U);
    CHECK_FALSE(wh::game::RecordingStage::start(state, set_up->built->settings, set_up->start_checksum, live_input,
                                                **resources, world, nullptr, [] { return std::uint64_t{0}; }, WIDTH,
                                                HEIGHT, {})
                    .has_value());
}
