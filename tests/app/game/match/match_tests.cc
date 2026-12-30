// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/restless_player.hh>
#include <world_ops.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/map.hh>
#include <wh/controls/actions/action.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/gamepad_button.hh>
#include <wh/controls/events/gamepad_button_event.hh>
#include <wh/controls/events/gamepad_event.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/controls/events/text_event.hh>
#include <wh/controls/panel/weapon_panel.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/replays/replay_list.hh>
#include <wh/ids/sound_ids.hh>
#include <wh/match_engine/replay_steps.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/replay_map.hh>
#include <wh/match_setup/scheme_rules.hh>
#include <wh/math/fixed.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/gpu/texture.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/clock.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/setup/next_round.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>
#include <wh/sim/state/wormhead_rules.hh>
#include <wh/sound/match_sound.hh>
#include <wh/sound/sound_rate.hh>
#include <wh/sound/volume.hh>

#include <support/builtin_schemes_folder.hh>
#include <support/builtin_schemes_program.hh>
#include <support/bytes_builder.hh>
#include <support/captured_logs.hh>
#include <support/dataset_files.hh>
#include <support/installed_schemes.hh>
#include <support/level_archive_builder.hh>
#include <support/match_access.hh>
#include <support/match_sound_files.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#ifndef WA_GAME_DIR
#error "WA_GAME_DIR must name the installed game"
#endif

namespace {

namespace wagame = wh::protocol::wagame;

using wh::controls::Devices;
using wh::game::FrameClock;
using wh::game::LocalChoices;
using wh::game::Match;
using wh::game::MatchEnd;
using wh::game::test::MatchAccess;
using wh::ids::EffectSample;
using wh::match_setup::QuickOption;
using wh::match_setup::SchemeRule;
using wh::match_setup::StepEnds;
using wh::match_setup::StepWay;
using wh::match_setup::test::SyntheticGame;
using wh::testing::TempFolder;

// An offline match WA recorded, which the match engine's tests play through.
constexpr std::string_view RECORDING = "User\\Games\\2026-07-03 22.34.53 [Offline] 2-UP, 3-UP.WAgame";
// It plays whole, to its round's end, as WA played it.
constexpr MatchEnd RECORDING_END = MatchEnd::ROUND_ENDED;
constexpr std::size_t RECORDING_STEPS = 287;
// The same cut short, in 97 steps: the engine plays on after it as WA does,
// for a minute at most.
constexpr std::size_t CUT_COMMANDS = 100;
constexpr std::size_t CUT_STEPS = 97 + wh::match_engine::ReplaySteps::MOST_STEPS_PAST_END;

// The weapon panel's picture, which the frames upload once it is drawn.
constexpr std::int32_t PANEL_WIDTH = 256;
constexpr std::int32_t PANEL_HEIGHT = 480;

// The app's time, as much as gives the clock's most frames at once, in whole
// frames so the next gap starts on one.
constexpr std::uint64_t BIG_STEP_MS = FrameClock::MOST_GAP_MS / FrameClock::FRAME_MS * FrameClock::FRAME_MS;
constexpr std::uint64_t MOST_TIME_MS = 60ULL * 60 * 1000;

std::optional<std::vector<std::uint8_t>> recording() {
    const wh::filesystem::GameFolder folder(WA_GAME_DIR);
    if (!folder.read("DATA\\Gfx\\Gfx.dir")) {
        return std::nullopt;
    }

    return folder.read(RECORDING);
}

std::filesystem::path write(const TempFolder& temp, std::string_view name, const std::vector<std::uint8_t>& bytes) {
    std::string text(bytes.size(), '\0');
    std::ranges::transform(bytes, text.begin(), [](std::uint8_t byte) { return static_cast<char>(byte); });
    const std::filesystem::path file = temp.root() / name;
    std::ofstream(file, std::ios::binary) << text;
    return file;
}

// The recording with a part of it replaced.
std::filesystem::path changed(const TempFolder& temp, const std::vector<std::uint8_t>& bytes,
                              void (*change)(wagame::File&)) {
    auto file = wagame::parse(bytes).value();
    change(file);
    return write(temp, "changed.WAgame", wagame::write(file));
}

// The app's time the match took to end, or none within an hour of it.
std::optional<std::uint64_t> play_to_end(Match& match) {
    Devices devices;
    for (std::uint64_t now = 0; now <= MOST_TIME_MS; now += BIG_STEP_MS) {
        match.advance(now, devices);
        if (match.end()) {
            return now;
        }
    }

    return std::nullopt;
}

// What Match setup chose: `teams` teams on a seed's map, by the scheme it
// opens on.
LocalChoices choices(std::int8_t teams) {
    constexpr std::uint32_t MAP_SEED = 1234;
    constexpr std::uint32_t ROLLING_SEED = 0xDEAD'BEEF;

    LocalChoices chosen{.scheme = wh::game::MatchScheme(wh::assets::test::made_builtin_schemes()),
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

// The same with no round time and a sudden death that ends the round: it
// ends within the first turn.
LocalChoices ending_soon() {
    constexpr int NO_ROUND_TIME = 3;
    constexpr int ROUND_ENDS = 2;

    LocalChoices chosen = choices(2);
    for (int step = 0; step < NO_ROUND_TIME; ++step) {
        chosen.scheme.step_quick_option(QuickOption::ROUND_TIME, StepWay::DOWN, StepEnds::STOP);
    }

    for (int step = 0; step < ROUND_ENDS; ++step) {
        chosen.scheme.step_rule(SchemeRule::SUDDEN_DEATH, StepWay::DOWN, StepEnds::STOP);
    }

    return chosen;
}

// A frame's worth of the match's sounds, left, right, left, ...
constexpr std::size_t VALUES_A_FRAME = 2 * wh::sound::SOUND_RATE / 50;

// How many of the frames the match's sounds gave over `played_ms` of the
// app's time, a frame's worth after each frame, weren't silence.
std::size_t heard_frames(Match& match, std::uint64_t played_ms) {
    Devices devices;
    std::size_t heard = 0;
    for (std::uint64_t now = 0; now <= played_ms; now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
        const std::shared_ptr<wh::sound::MatchSound> sound = match.sound();
        if (!sound) {
            break;
        }

        std::array<std::int16_t, VALUES_A_FRAME> frames{};
        sound->mix_into(frames);
        heard += static_cast<std::size_t>(std::ranges::count_if(frames, [](std::int16_t value) { return value != 0; }));
    }

    return heard / 2;
}

// The loudest of the values the match's sounds gave a frame's worth of after
// each frame of the app's time, until they stopped with the match.
std::vector<std::int16_t> loudest_frames(Match& match) {
    Devices devices;
    std::vector<std::int16_t> loudest;
    for (std::uint64_t now = 0; now <= MOST_TIME_MS; now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
        const std::shared_ptr<wh::sound::MatchSound> sound = match.sound();
        if (!sound) {
            break;
        }

        std::array<std::int16_t, VALUES_A_FRAME> frames{};
        sound->mix_into(frames);
        loudest.push_back(std::ranges::max(frames));
    }

    return loudest;
}

// Whether the match's sounds gave anything but silence, a frame's worth after
// each frame of the app's time, before they stopped with the match; played
// only until they did.
bool heard_before_end(Match& match) {
    Devices devices;
    for (std::uint64_t now = 0; now <= MOST_TIME_MS; now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
        const std::shared_ptr<wh::sound::MatchSound> sound = match.sound();
        if (!sound) {
            return false;
        }

        std::array<std::int16_t, VALUES_A_FRAME> frames{};
        sound->mix_into(frames);
        if (std::ranges::any_of(frames, [](std::int16_t value) { return value != 0; })) {
            return true;
        }
    }

    return false;
}

// The match ending soon with the crowd's sounds alone: they play from the
// first turn's end to the round's.
std::vector<std::int16_t> crowd_heard() {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    for (const EffectSample crowd : {EffectSample::CROWD_PART1, EffectSample::CROWD_PART2}) {
        wh::test::write_match_sound(game.folder().root(), crowd);
    }

    auto match =
        Match::start(ending_soon(), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    return loudest_frames(match);
}

// A match ending soon, an explosion started at each of its pairs of engine
// frames: how loud its sounds are after each pair, played in the app's frames
// of `engine_frames` engine frames each. An app's frame stops running its
// engine frames once they took longer than the game allows, as a slow
// machine's may (a sanitizer's build); the frame left out is played in a
// frame of its own, so that each pair is the same two engine frames.
std::vector<std::int16_t> explosions_heard(std::uint64_t engine_frames) {
    constexpr std::uint64_t PAIR = 2;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_match_sound(game.folder().root(), EffectSample::EXPLOSION1);
    auto match =
        Match::start(ending_soon(), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    Devices devices;
    std::uint64_t now = 0;
    // The clock starts.
    match.advance(now, devices);
    std::vector<std::int16_t> loudest;
    for (std::shared_ptr<wh::sound::MatchSound> sound = match.sound(); sound != nullptr && now <= MOST_TIME_MS;
         sound = match.sound()) {
        // Played at the pair's first step's end.
        sound->on_event(wh::sim::SoundStarted{.sound = EffectSample::EXPLOSION1});
        std::array<std::int16_t, VALUES_A_FRAME> frames{};
        for (std::uint64_t played = 0; played < PAIR;) {
            const std::uint64_t due = std::min(engine_frames, PAIR - played);
            const std::size_t steps = match.steps();
            now += due * FrameClock::FRAME_MS;
            match.advance(now, devices);
            // Each engine frame of the round takes a step; once the match
            // has ended, none does.
            const std::uint64_t run = match.end() ? due : match.steps() - steps;
            REQUIRE(run > 0);
            for (std::uint64_t frame = 0; frame < run; ++frame) {
                frames.fill(0);
                sound->mix_into(frames);
            }

            played += run;
        }

        loudest.push_back(std::ranges::max(frames));
    }

    return loudest;
}

}  // namespace

TEST_CASE("a match Match setup chose starts on the game's files and plays on WA.exe's engine timing", "[game]") {
    // Two seconds of the app's time: the match's first steps.
    constexpr std::uint64_t PLAYED_MS = 2000;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    const wh::testing::CapturedLogs logs;
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings());
    REQUIRE(match.has_value());
    CHECK(match->live());
    CHECK(match->steps() == 0);

    Devices devices;
    for (std::uint64_t now = 0; now <= PLAYED_MS; now += FrameClock::FRAME_MS) {
        match->advance(now, devices);
    }

    // An engine frame a step, as the match starts.
    CHECK(match->steps() == PLAYED_MS / FrameClock::FRAME_MS);
    CHECK_FALSE(match->end());
    CHECK(match->escape_menu() == wh::game::EscapeMenuShown::NONE);
    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

namespace {

// The checksum a match set up from `choices` starts with, as the match
// library sets it up.
std::uint32_t set_up_checksum(const wh::match_setup::LiveChoices& choices, const SyntheticGame& game) {
    const auto request = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(request.has_value());
    const auto set_up =
        wh::match_setup::set_up_match(request->request, request->land, game.folder(), wh::match_setup::GfxArchive::GFX);
    REQUIRE(set_up.has_value());
    return set_up->start_checksum;
}

// Whether a message logged holds `text`.
bool logged(const wh::testing::CapturedLogs& logs, std::string_view text) {
    return std::ranges::any_of(logs.logged(),
                               [text](const wh::testing::Logged& entry) { return entry.text.contains(text); });
}

// What WA's offline screen would hand the match for `chosen`, but its map.
wh::match_setup::LiveChoices screen_choices(const LocalChoices& chosen) {
    wh::match_setup::LiveChoices choices;
    std::ranges::copy(chosen.scheme.bytes(), choices.scheme.begin());
    choices.builtin_scheme = static_cast<std::int8_t>(chosen.scheme.builtin());
    choices.teams.assign(chosen.teams.teams().begin(), chosen.teams.teams().end());
    choices.rolling_seed = chosen.rolling_seed;
    return choices;
}

}  // namespace

TEST_CASE("a match on a map of the map library starts from the seed picked for the map", "[game]") {
    constexpr std::string_view LIBRARY_MAP = "Bridge";
    constexpr std::uint32_t MAP_SEED = 0x0BAD'CAFE;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::testing::install_library_map(game, LIBRARY_MAP);
    LocalChoices chosen = choices(2);
    chosen.map = wh::game::LibraryMap{.name = std::string(LIBRARY_MAP), .seed = MAP_SEED};

    const wh::testing::CapturedLogs logs;
    const auto match =
        Match::start(chosen, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings());
    REQUIRE(match.has_value());
    CHECK(logged(logs, "starts on the library's map Bridge seeded with 195939070"));

    // The map's seed is the match's rolling seed, as WA's screen hands the seed
    // it picked for the map to the match.
    wh::match_setup::LiveChoices expected = screen_choices(chosen);
    expected.named_map = std::string(LIBRARY_MAP);
    expected.rolling_seed = MAP_SEED;
    CHECK(match->checksum() == set_up_checksum(expected, game));
}

TEST_CASE("a match on a map file starts on that file, as data\\current.thm", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::assets::MapHeader header;
    header.seed = 1234;
    header.object_seed = 5678;
    header.terrain_word = 3;
    wh::assets::test::BytesBuilder thm;
    thm.u32(static_cast<std::uint32_t>(wh::assets::ThmType::GENERATED)).bytes(wh::assets::write_map_header(header));
    LocalChoices chosen = choices(2);
    chosen.map = wh::game::MapFile{.thm = thm.get()};

    const wh::testing::CapturedLogs logs;
    const auto match =
        Match::start(chosen, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings());
    REQUIRE(match.has_value());
    CHECK(logged(logs, "starts on a map file"));

    wh::match_setup::LiveChoices expected = screen_choices(chosen);
    expected.map_thm = thm.get();
    CHECK(match->checksum() == set_up_checksum(expected, game));
}

TEST_CASE("a match's loading tells the steps WA's loading screen counts: its sound's, then its art's", "[game]") {
    constexpr std::int32_t WIDTH = 640;
    constexpr std::int32_t HEIGHT = 480;
    // WA's total for two teams with sound, the effects' steps and the art's
    // (match_engine::LoadProgress).
    constexpr std::int32_t TWO_TEAMS_TOTAL = 685 + (2 * 56) + 126;
    constexpr std::int32_t EFFECT_STEPS = 126;
    constexpr std::int32_t ART_STEPS = 694;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    std::vector<std::int32_t> totals;
    std::shared_ptr<wh::sound::MatchSound> heard;
    std::int32_t steps = 0;
    const wh::game::MatchLoadSteps told{
        .set_up = [&totals](std::int32_t total) { totals.push_back(total); },
        .heard = [&heard](const std::shared_ptr<wh::sound::MatchSound>& sound) { heard = sound; },
        .step = [&steps] { ++steps; }};
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings(), told)
            .value();
    CHECK(totals == std::vector<std::int32_t>{TWO_TEAMS_TOTAL});
    REQUIRE(heard != nullptr);
    CHECK(heard == match.sound());
    // Each effect a step whether it loads or not; a team's line only when it
    // does.
    CHECK(steps >= EFFECT_STEPS);
    CHECK(steps < TWO_TEAMS_TOTAL - ART_STEPS);

    const std::int32_t sound_steps = steps;
    REQUIRE(match.load_art(WIDTH, [&steps] { ++steps; }));
    CHECK(steps == sound_steps + ART_STEPS);
    CHECK_FALSE(match.load_art(WIDTH));
    // Shown with the art it loaded: no step more.
    REQUIRE(match.show(WIDTH, HEIGHT, {}));
    CHECK(steps == sound_steps + ART_STEPS);
    CHECK_FALSE(match.load_art(WIDTH));

    // A recording tells them too.
    totals.clear();
    steps = 0;
    const auto recorded =
        Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame", game.folder().root(),
                    wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings(), told);
    REQUIRE(recorded);
    CHECK(totals == std::vector<std::int32_t>{TWO_TEAMS_TOTAL});
    CHECK(steps >= EFFECT_STEPS);
}

TEST_CASE("a match started on the CPU and switched to SDL gains its sky terrain mask", "[game]") {
    constexpr std::int32_t VIEW_WIDTH = 640;
    constexpr std::int32_t VIEW_HEIGHT = 480;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    match.set_backend(wh::game::DrawBackend::CPU);
    wh::game::MatchLook look;
    look.lighting = wh::game::LightingLevel::HIGH;
    REQUIRE(match.show(VIEW_WIDTH, VIEW_HEIGHT, look));
    const wh::game::MatchFrame on_cpu = match.frame();
    CHECK(on_cpu.effects.sky.pixels.empty());
    match.set_backend(wh::game::DrawBackend::SDL);
    const wh::game::MatchFrame on_sdl = match.frame();
    REQUIRE_FALSE(on_sdl.effects.sky.pixels.empty());
    CHECK(on_sdl.effects.sky.width > 0);
    CHECK(std::ranges::any_of(on_sdl.effects.sky.pixels, [](std::uint8_t value) { return value != 0; }));
}

TEST_CASE("a match Match setup chose is heard, its sounds from the game's files", "[game]") {
    constexpr std::uint64_t PLAYED_MS = 2000;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    auto silent =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    REQUIRE(silent.sound() != nullptr);
    CHECK(heard_frames(silent, PLAYED_MS) == 0);

    wh::test::write_match_sounds(game.folder().root());
    auto heard =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    CHECK(heard_frames(heard, PLAYED_MS) > 0);
}

TEST_CASE("a match and a recording play their music from the game's files once shown", "[game]") {
    constexpr std::uint64_t PLAYED_MS = 1000;
    constexpr std::int32_t WIDTH = 640;
    constexpr std::int32_t HEIGHT = 480;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_match_music(game.folder().root());
    // Not while it loads, as WA's music starts after its loading screen.
    auto loading =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    CHECK(heard_frames(loading, PLAYED_MS) == 0);

    auto played =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    REQUIRE(played.show(WIDTH, HEIGHT, {}));
    CHECK(heard_frames(played, PLAYED_MS) > 0);
    auto recorded =
        Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame", game.folder().root(),
                    wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings())
            .value();
    REQUIRE(recorded.show(WIDTH, HEIGHT, {}));
    CHECK(heard_frames(recorded, PLAYED_MS) > 0);
}

TEST_CASE("a shown recording's embers sizzle as they fall into the water", "[game]") {
    constexpr std::int32_t WIDTH = 640;
    constexpr std::int32_t HEIGHT = 480;

    // Its sizzles are all its view's: the embers its explosions throw.
    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_match_sound(game.folder().root(), EffectSample::SIZZLE);
    auto match =
        Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-long.WAgame", game.folder().root(),
                    wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings())
            .value();
    REQUIRE(match.show(WIDTH, HEIGHT, {}));
    CHECK(heard_before_end(match));
}

TEST_CASE("a match's sounds stop once it has ended", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_match_sounds(game.folder().root());
    auto match =
        Match::start(ending_soon(), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    const std::shared_ptr<wh::sound::MatchSound> sound = match.sound();
    REQUIRE(sound != nullptr);
    REQUIRE(play_to_end(match));
    CHECK(match.sound() == nullptr);
    // Stopped, not only faded out with the round.
    sound->set_fade(0);
    std::array<std::int16_t, 2> frame{};
    sound->mix_into(frame);
    CHECK(frame == std::array<std::int16_t, 2>{});
}

TEST_CASE("a match's ambience is heard: the crowd, as the round runs out", "[game]") {
    const std::vector<std::int16_t> loudest = crowd_heard();
    CHECK(std::ranges::any_of(loudest, [](std::int16_t level) { return level > 0; }));
}

TEST_CASE("the round's end fades a match's sounds out", "[game]") {
    // The crowd is called to the round's end; as the screen fades out, so
    // does it, to a tenth of its level at most by the match's last frame.
    constexpr std::int16_t FADED = 10;

    const std::vector<std::int16_t> loudest = crowd_heard();
    REQUIRE_FALSE(loudest.empty());
    CHECK(loudest.back() < std::ranges::max(loudest) / FADED);
}

TEST_CASE("the round's end fades a match's sounds as each engine frame starts, two in one of the app's frames too",
          "[game]") {
    const std::vector<std::int16_t> one_at_a_time = explosions_heard(1);
    REQUIRE_FALSE(one_at_a_time.empty());
    // Faded out by the end.
    REQUIRE(one_at_a_time.back() < std::ranges::max(one_at_a_time));
    CHECK(explosions_heard(2) == one_at_a_time);
}

TEST_CASE("a shown match's sounds are heard from where its camera is", "[game]") {
    constexpr std::int32_t WIDTH = 640;
    constexpr std::int32_t HEIGHT = 480;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_match_sound(game.folder().root(), EffectSample::EXPLOSION1);
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    REQUIRE(match.show(WIDTH, HEIGHT, {}));
    Devices devices;
    match.advance(0, devices);

    // A sound at the map's left edge, left of the camera, is heard on the left.
    const std::shared_ptr<wh::sound::MatchSound> sound = match.sound();
    REQUIRE(sound != nullptr);
    wh::sim::MatchState told{};
    told.data.frame.frame = 1;
    sound->on_event(wh::sim::SoundStarted{
        .sound = EffectSample::EXPLOSION1,
        .source = {.from = wh::sim::Heard::POINT, .x = wh::math::Fixed{}, .y = wh::math::Fixed{}}});
    sound->end_step(told);
    std::array<std::int16_t, 2> frame{};
    sound->mix_into(frame);
    CHECK(frame[0] > frame[1]);
}

TEST_CASE("a gamepad's START in a match this machine plays opens the Escape menu", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    Devices devices;
    match.advance(0, devices);
    match.advance(FrameClock::FRAME_MS, devices);
    CHECK(match.escape_menu() == wh::game::EscapeMenuShown::NONE);

    devices.apply(wh::controls::GamepadEvent{.gamepad = 0, .connected = true});
    devices.apply(
        wh::controls::GamepadButtonEvent{.gamepad = 0, .button = wh::controls::GamepadButton::START, .down = true});
    match.advance(FrameClock::FRAME_MS * 2, devices);
    CHECK(match.escape_menu() == wh::game::EscapeMenuShown::MENU);
}

namespace {

// The width a match played here is shown at, unless it says otherwise.
constexpr std::int32_t PLAYED_WIDTH = 640;

// The height it is shown at, unless it says otherwise.
constexpr std::int32_t PLAYED_HEIGHT = 480;

// How a match is played here and shown: with `bindings`, with `heard` the
// one sound in the game's files, `width` by `height`.
struct PlayedHereOptions {
    wh::controls::BindingSet bindings = wh::controls::default_bindings();
    std::optional<EffectSample> heard{};
    std::int32_t width = PLAYED_WIDTH;
    std::int32_t height = PLAYED_HEIGHT;
};

// A match Match setup chose, played here with a gamepad connected and shown,
// and how its frames draw the weapon panel.
struct PlayedHere {
    static constexpr std::int32_t WIDTH = PLAYED_WIDTH;
    static constexpr std::int32_t HEIGHT = PLAYED_HEIGHT;
    // The chat's cell: 12 rows, or 16 from 720.
    static constexpr std::int32_t SHORT_CELL = 12;
    static constexpr std::int32_t TALL_CELL = 16;
    static constexpr std::int32_t TALL_HEIGHT = 720;

    explicit PlayedHere(const PlayedHereOptions& options = {})
        : match(started(game, options.bindings, options.heard))
        , chat_cell(options.height >= TALL_HEIGHT ? TALL_CELL : SHORT_CELL)
        // The chat band's picture on the screen: 33 cells, and 6.
        , chat_band_height((33 * chat_cell) + 6) {
        REQUIRE(match.show(options.width, options.height, {}));
        devices.apply(wh::controls::GamepadEvent{.gamepad = 0, .connected = true});
    }

    // `text` typed, a character a key, and the frame it is typed in.
    void type(std::u32string_view text) {
        for (const char32_t typed : text) {
            devices.apply(wh::controls::TextEvent{.code_point = typed});
        }

        static_cast<void>(play_until(now + FrameClock::FRAME_MS));
    }

    // Return, typed too, as Windows types it (GameInput).
    void send() {
        devices.apply(wh::controls::TextEvent{.code_point = U'\r'});
        press(wh::controls::Key::RETURN);
    }

    // The frames until `until`, the pointer moved by `moved` before each:
    // how many sent the panel's picture, which they send again once it
    // changes, how many drew it, and the height the last drew it at.
    struct Panel {
        std::size_t sent = 0;
        std::size_t drawn = 0;
        std::optional<std::int32_t> height;
    };

    Panel play_until(std::uint64_t until, wh::controls::PointerMotion moved = {}) {
        Panel panel;
        for (; now < until; now += FrameClock::FRAME_MS) {
            devices.apply(moved);
            match.advance(now, devices);
            const auto frame = match.frame();
            const wh::renderer::gpu::FrameOps& ops = wh::game::testing::ops_of(frame.drawn);
            for (const wh::renderer::gpu::Texture& texture : ops.textures) {
                if (texture.width == PANEL_WIDTH && texture.height == PANEL_HEIGHT) {
                    panel_textures.push_back(texture.id);
                    ++panel.sent;
                } else if (texture.height == chat_band_height) {
                    band_textures.push_back(texture.id);
                    band_pixels = texture.pixels;
                    band_width = texture.width;
                    band_stride = texture.stride;
                }
            }

            panel.height.reset();
            for (const wh::renderer::gpu::Op& op : ops.ops) {
                const auto* blit = std::get_if<wh::renderer::gpu::Blit>(&op);
                if (blit != nullptr && std::ranges::contains(panel_textures, blit->source)) {
                    panel.height = blit->area.bottom - blit->area.top;
                } else if (blit != nullptr && std::ranges::contains(band_textures, blit->source)) {
                    band_depths.push_back(blit->area.bottom);
                }
            }

            if (panel.height.has_value()) {
                ++panel.drawn;
            }
        }

        return panel;
    }

    // The keyboard's `key` pressed for a frame.
    void press(wh::controls::Key key) {
        devices.apply(wh::controls::KeyEvent{.key = key, .down = true});
        static_cast<void>(play_until(now + FrameClock::FRAME_MS));
        devices.apply(wh::controls::KeyEvent{.key = key, .down = false});
    }

    // The mouse's `button` pressed for a frame.
    void press(wh::controls::MouseButton button) {
        devices.apply(wh::controls::PointerButtonEvent{.button = button, .down = true});
        static_cast<void>(play_until(now + FrameClock::FRAME_MS));
        devices.apply(wh::controls::PointerButtonEvent{.button = button, .down = false});
    }

    // The pointer moved by `dy`, and its left button pressed for a frame and
    // let go for one.
    void click(std::int32_t dy) {
        devices.apply(wh::controls::PointerMotion{.dx = 0, .dy = dy});
        press(wh::controls::MouseButton::LEFT);
        static_cast<void>(play_until(now + FrameClock::FRAME_MS));
    }

    // The gamepad's `button` pressed for a frame.
    void press(wh::controls::GamepadButton button) {
        devices.apply(wh::controls::GamepadButtonEvent{.gamepad = 0, .button = button, .down = true});
        static_cast<void>(play_until(now + FrameClock::FRAME_MS));
        devices.apply(wh::controls::GamepadButtonEvent{.gamepad = 0, .button = button, .down = false});
    }

    static Match started(const SyntheticGame& game, const wh::controls::BindingSet& bindings,
                         std::optional<EffectSample> heard) {
        wh::testing::install_match_files(game);
        if (heard) {
            wh::test::write_match_sound(game.folder().root(), *heard);
        }

        return Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                            bindings)
            .value();
    }

    // Whether the match's sounds give anything over a frame's worth.
    [[nodiscard]] bool heard() const {
        const std::shared_ptr<wh::sound::MatchSound> sound = match.sound();
        REQUIRE(sound != nullptr);
        std::array<std::int16_t, VALUES_A_FRAME> frames{};
        sound->mix_into(frames);
        return std::ranges::any_of(frames, [](std::int16_t value) { return value != 0; });
    }

    // The match's sounds mixed until a frame's worth is silent.
    void hush() {
        constexpr int MOST_FRAMES = 100;
        for (int frames = 0; frames < MOST_FRAMES && heard(); ++frames) {
        }

        REQUIRE_FALSE(heard());
    }

    SyntheticGame game;
    Match match;
    Devices devices;
    std::uint64_t now = 0;
    std::vector<wh::renderer::gpu::TextureId> panel_textures;
    std::vector<wh::renderer::gpu::TextureId> band_textures;
    // How far down the screen each frame drew the chat band.
    std::vector<std::int32_t> band_depths;
    std::int32_t chat_cell;
    std::int32_t chat_band_height;
    // The chat band's picture as it was last sent.
    std::vector<std::uint8_t> band_pixels;
    std::int32_t band_width = 0;
    std::int32_t band_stride = 0;
};

// Into the first turn, when the panel opens, and when a weapon may be
// chosen from it; long enough for the panel to slide in or out.
constexpr std::uint64_t TURN_STARTED_MS = 1000;
constexpr std::uint64_t CHOOSING_MS = 3500;
constexpr std::uint64_t SLIDE_MS = 500;

}  // namespace

TEST_CASE("this machine's weapon panel, opened on its turn, is drawn on the match's frames", "[game]") {
    constexpr std::int32_t POINTER_STEP = 2;

    const wh::testing::CapturedLogs logs;
    PlayedHere played;
    CHECK(played.play_until(TURN_STARTED_MS).sent == 0);
    // The gamepad's NORTH is the pointer's second button, which opens it.
    played.press(wh::controls::GamepadButton::NORTH);
    const PlayedHere::Panel opened = played.play_until(played.now + SLIDE_MS);
    CHECK(opened.drawn > 0);
    // Slid in, it is as tall as WA makes it: the scheme's thirteen rows of
    // weapons (the made-up built-in gives every weapon some), the alliances'
    // row's room under them, and the line naming the weapon pointed at, in
    // font 15, whose cells are 8 high here.
    constexpr std::int32_t ROWS = 13;
    constexpr std::int32_t ALLIANCES_ROOM = 27;
    constexpr std::int32_t FONT_15_LINE = 8;
    CHECK(opened.height == (ROWS * wh::controls::WeaponPanel::CELL_SIZE) + ALLIANCES_ROOM + FONT_15_LINE);
    // The pointer moved over its cells frames them and names their weapons,
    // as WA redraws the picture, with nothing refused.
    CHECK(played.play_until(played.now + SLIDE_MS, {.dx = POINTER_STEP, .dy = POINTER_STEP}).drawn > 0);
    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE("the time a played match's frame reads is capped: the open panel stays open after a long stall", "[game]") {
    // Long enough that the time passed, in 16.16 of a frame, is past what
    // 32 bits hold: over ten minutes.
    constexpr std::uint64_t STALL_MS = 700'000;

    PlayedHere played;
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::GamepadButton::NORTH);
    const PlayedHere::Panel opened = played.play_until(played.now + SLIDE_MS);
    REQUIRE(opened.height.has_value());

    played.now += STALL_MS;
    const PlayedHere::Panel stalled = played.play_until(played.now + FrameClock::FRAME_MS);
    CHECK(stalled.height == opened.height);
}

namespace {

// Whether `button` closes the gamepad's open weapon panel.
void check_panel_closed_by(wh::controls::GamepadButton button) {
    PlayedHere played;
    static_cast<void>(played.play_until(CHOOSING_MS));
    played.press(wh::controls::GamepadButton::NORTH);
    REQUIRE(played.play_until(played.now + SLIDE_MS).drawn > 0);
    // The D-pad moves the lit cell, which the panel keeps open: two rows
    // down and one back up lights a weapon this turn may choose.
    played.press(wh::controls::GamepadButton::DPAD_DOWN);
    played.press(wh::controls::GamepadButton::DPAD_DOWN);
    played.press(wh::controls::GamepadButton::DPAD_UP);
    REQUIRE(played.play_until(played.now + SLIDE_MS).drawn > 0);

    played.press(button);
    static_cast<void>(played.play_until(played.now + SLIDE_MS));
    CHECK(played.play_until(played.now + SLIDE_MS).drawn == 0);
}

}  // namespace

// A test a button, each quick.
TEST_CASE("the open weapon panel is the gamepad's: EAST closes it", "[game]") {
    check_panel_closed_by(wh::controls::GamepadButton::EAST);
}

TEST_CASE("the open weapon panel is the gamepad's: SOUTH picks the weapon lit", "[game]") {
    check_panel_closed_by(wh::controls::GamepadButton::SOUTH);
}

namespace {

// The pointer's walk down the open Escape menu, from above its top a step a
// frame, pressing, until the slider sets the volume: the steps whose press
// asked to confirm, each confirmation closed again with Escape.
int confirming_steps(PlayedHere& played) {
    constexpr std::int32_t PAST_THE_TOP = -1000;
    constexpr std::int32_t STEP = 2;
    constexpr int MOST_STEPS = 500;
    played.click(PAST_THE_TOP);
    int confirmations = 0;
    bool volume_set = false;
    for (int step = 0; step < MOST_STEPS && !volume_set; ++step) {
        played.click(STEP);
        static_cast<void>(played.match.take_minimise());
        volume_set = played.match.take_volume().has_value();
        if (played.match.escape_menu() == wh::game::EscapeMenuShown::CONFIRMATION) {
            ++confirmations;
            played.press(wh::controls::Key::ESCAPE);
        }
    }

    REQUIRE(volume_set);
    return confirmations;
}

}  // namespace

TEST_CASE("the open weapon panel leaves the keyboard to WA's keys: Escape opens the menu", "[game]") {
    PlayedHere played;
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::GamepadButton::NORTH);
    REQUIRE(played.play_until(played.now + SLIDE_MS).drawn > 0);
    REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::NONE);
    played.press(wh::controls::Key::ESCAPE);
    REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::MENU);
    // The menu's place in the pointer's stack is above the panel's: the
    // pointer presses its lines.
    CHECK(confirming_steps(played) > 0);
}

TEST_CASE("Page Down in a match played here opens its chat line, whose band slides down, and Page Up shuts it",
          "[game]") {
    PlayedHere played;
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    CHECK_FALSE(played.match.typing());
    played.press(wh::controls::Key::PAGE_DOWN);
    CHECK(played.match.typing());
    // The match, which is recorded, waits while its line is open.
    const std::size_t steps = played.match.steps();

    // The frames draw the band, deeper as it slides down.
    played.band_depths.clear();
    static_cast<void>(played.play_until(played.now + SLIDE_MS));
    const std::vector<std::int32_t> depths = played.band_depths;
    REQUIRE(depths.size() > 2);
    CHECK(depths.front() < depths.back());
    CHECK(std::ranges::is_sorted(depths));
    CHECK(played.match.steps() == steps);

    played.press(wh::controls::Key::PAGE_UP);
    CHECK_FALSE(played.match.typing());
    static_cast<void>(played.play_until(played.now + SLIDE_MS));
    CHECK(played.match.steps() > steps);
}

TEST_CASE("a match played here opens and shuts its chat line on the keys the player gave them", "[game]") {
    using wh::controls::Key;
    PlayedHereOptions options;
    using wh::controls::Modifier;
    options.bindings.bind(wh::controls::Action::OPEN_CHAT, {{.control = Key::INSERT, .ctrl = Modifier::DOWN}});
    options.bindings.bind(wh::controls::Action::CLOSE_CHAT, {{.control = Key::END, .ctrl = Modifier::DOWN}});
    PlayedHere played(options);
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(Key::PAGE_DOWN);
    CHECK_FALSE(played.match.typing());
    played.press(Key::INSERT);
    CHECK_FALSE(played.match.typing());
    played.devices.apply(wh::controls::KeyEvent{.key = Key::LEFT_CTRL, .down = true});
    played.press(Key::INSERT);
    CHECK(played.match.typing());
    played.press(Key::END);
    CHECK_FALSE(played.match.typing());
}

TEST_CASE("the Escape menu of a match played here pauses it, holds its pointer and keys, and Escape closes it",
          "[game]") {
    PlayedHere played;
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::Key::ESCAPE);
    REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::MENU);
    // Offline the match waits under the menu.
    const std::size_t steps = played.match.steps();
    static_cast<void>(played.play_until(played.now + SLIDE_MS));
    CHECK(played.match.steps() == steps);
    // The pointer is the menu's: its second button doesn't open the weapon
    // panel.
    played.press(wh::controls::GamepadButton::NORTH);
    CHECK(played.play_until(played.now + SLIDE_MS).drawn == 0);
    played.press(wh::controls::Key::ESCAPE);
    CHECK(played.match.escape_menu() == wh::game::EscapeMenuShown::NONE);
    static_cast<void>(played.play_until(played.now + SLIDE_MS));
    CHECK(played.match.steps() > steps);
    // Closed, the pointer is the match's again.
    played.press(wh::controls::GamepadButton::NORTH);
    CHECK(played.play_until(played.now + SLIDE_MS).drawn > 0);
}

TEST_CASE("the Escape menu's lines, pressed from the top down: Minimise, choices to confirm, and the volume",
          "[game]") {
    PlayedHere played;
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::Key::ESCAPE);
    REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::MENU);
    // The pointer goes up past the menu's lines and comes down a step a
    // frame, pressing. A choice to confirm opens the confirmation, and Escape
    // goes back to the menu; the slider, at the bottom, sets the volume.
    constexpr std::int32_t PAST_THE_TOP = -1000;
    constexpr std::int32_t STEP = 2;
    constexpr int MOST_STEPS = 500;
    played.click(PAST_THE_TOP);
    bool minimised = false;
    int confirmations = 0;
    std::optional<std::int32_t> volume;
    for (int step = 0; step < MOST_STEPS && !volume; ++step) {
        played.click(STEP);
        minimised = played.match.take_minimise() || minimised;
        volume = played.match.take_volume();
        if (played.match.escape_menu() == wh::game::EscapeMenuShown::CONFIRMATION) {
            ++confirmations;
            played.press(wh::controls::Key::ESCAPE);
        }

        // Offline, Minimise leaves the menu open, and Escape in the
        // confirmation goes back to it.
        REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::MENU);
    }

    CHECK(minimised);
    CHECK(confirmations > 0);
    CHECK(volume.value_or(-1) >= 0);
    CHECK(volume.value_or(-1) <= wh::sound::FULL_VOLUME);
    CHECK(played.match.sound()->volume() == volume);

    // Held and dragged to its ends, the slider is silence and the full
    // volume, which the match hears at once.
    constexpr std::int32_t PAST_THE_ENDS = 1000;
    played.devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = true});
    static_cast<void>(played.play_until(played.now + FrameClock::FRAME_MS));
    for (const auto& [dx, end_volume] :
         {std::pair{-PAST_THE_ENDS, std::int32_t{0}}, std::pair{2 * PAST_THE_ENDS, wh::sound::FULL_VOLUME}}) {
        played.devices.apply(wh::controls::PointerMotion{.dx = dx, .dy = 0});
        static_cast<void>(played.play_until(played.now + FrameClock::FRAME_MS));
        CHECK(played.match.take_volume() == end_volume);
        CHECK(played.match.sound()->volume() == end_volume);
    }

    played.devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = false});
}

TEST_CASE("once Sudden Death is confirmed, the Escape menu offers neither it nor Draw: Quit is left to confirm",
          "[game]") {
    PlayedHere played;
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::Key::ESCAPE);
    REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::MENU);
    // Force Sudden Death, Draw This Round and Quit The Game, a line each.
    const int three_lines = confirming_steps(played);

    // The first choice to confirm below Minimise is Force Sudden Death: "Yes",
    // where the confirmation opens pointing, asks for it.
    constexpr std::int32_t PAST_THE_TOP = -1000;
    constexpr std::int32_t STEP = 2;
    constexpr int MOST_STEPS = 500;
    played.click(PAST_THE_TOP);
    for (int step = 0; step < MOST_STEPS && played.match.escape_menu() == wh::game::EscapeMenuShown::MENU; ++step) {
        played.click(STEP);
    }

    REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::CONFIRMATION);
    played.click(0);
    REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::NONE);

    // Opened again, Quit's line is the only one to confirm.
    played.press(wh::controls::Key::ESCAPE);
    REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::MENU);
    const int one_line = confirming_steps(played);
    CHECK(one_line > 0);
    CHECK(one_line * 2 < three_lines);
}

namespace {

// The open Escape menu's Quit pressed: the last choice to confirm above the
// slider, so the pointer comes up from the bottom a step a frame, pressing,
// until a press asks to confirm.
void ask_to_quit(PlayedHere& played) {
    constexpr std::int32_t PAST_THE_BOTTOM = 1000;
    constexpr std::int32_t STEP = -2;
    constexpr int MOST_STEPS = 500;
    played.click(PAST_THE_BOTTOM);
    static_cast<void>(played.match.take_volume());
    for (int step = 0; step < MOST_STEPS && played.match.escape_menu() == wh::game::EscapeMenuShown::MENU; ++step) {
        played.click(STEP);
    }

    REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::CONFIRMATION);
}

}  // namespace

TEST_CASE("Quit in the Escape menu of a match played here, confirmed, ends the round", "[game]") {
    PlayedHere played;
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::Key::ESCAPE);
    // The confirmation opens pointing at "Yes".
    ask_to_quit(played);
    played.click(0);
    CHECK(played.match.escape_menu() == wh::game::EscapeMenuShown::NONE);
    constexpr std::uint64_t A_WHILE_MS = 20000;
    for (const std::uint64_t until = played.now + A_WHILE_MS; played.now < until && !played.match.end();) {
        static_cast<void>(played.play_until(played.now + FrameClock::FRAME_MS));
    }

    CHECK(played.match.end().has_value());
}

namespace {

// The recordings of a game folder's User\Games.
std::vector<wh::game::ReplayEntry> recordings(const SyntheticGame& game) {
    return wh::game::list_replays(game.folder().root());
}

// The recording `entry` played to its end: its steps, or none when it
// doesn't load or end.
std::optional<std::size_t> played_back(const SyntheticGame& game, const wh::game::ReplayEntry& entry) {
    auto replay =
        Match::load(entry.file, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                    wh::controls::default_bindings());
    if (!replay || !play_to_end(*replay) || replay->end() != MatchEnd::ROUND_ENDED) {
        return std::nullopt;
    }

    return replay->steps();
}

}  // namespace

TEST_CASE("a match played here and shown goes through an instant replay and plays on", "[game]") {
    constexpr std::int32_t WIDTH = 320;
    constexpr std::int32_t HEIGHT = 240;
    // A player whose keys soon hurt worms enough for an instant replay.
    constexpr std::uint32_t PLAYER_SEED = 13;
    constexpr std::uint64_t MOST_PLAYED_MS = 5ULL * 60 * 1000;
    SyntheticGame game;
    wh::testing::install_match_files(game, wh::testing::Sky::PAINTED, wh::testing::WindArrows::DRAWN,
                                     wh::testing::animated_worm_sprites());
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    match.set_backend(wh::game::DrawBackend::CPU);
    REQUIRE(match.show(WIDTH, HEIGHT, {}));
    Devices devices;
    wh::game::testing::RestlessPlayer player(PLAYER_SEED);
    std::uint64_t now = 0;
    const auto play_frame = [&] {
        player.play(now, devices);
        match.advance(now, devices);
        static_cast<void>(match.frame());
        now += FrameClock::FRAME_MS;
    };
    // The replay takes the match back to the turn's start.
    std::uint32_t reached = 0;
    while (MatchAccess::frame_number(match) >= reached && now < MOST_PLAYED_MS) {
        reached = MatchAccess::frame_number(match);
        play_frame();
    }

    REQUIRE(MatchAccess::frame_number(match) < reached);
    // The turn is played again from there, and the match goes on after it.
    while (MatchAccess::frame_number(match) <= reached && now < MOST_PLAYED_MS) {
        play_frame();
    }

    CHECK(MatchAccess::frame_number(match) > reached);
}

TEST_CASE("a match played here is saved as WA saves its round's recording, which plays back as it was played",
          "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const std::int64_t before = wh::sdl::utc_seconds().value();
    auto match =
        Match::start(ending_soon(), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    const std::int64_t after = wh::sdl::utc_seconds().value();
    REQUIRE(play_to_end(match).has_value());
    const auto saved_as = match.save_recording();
    REQUIRE(saved_as.has_value());
    REQUIRE(saved_as->has_value());

    const auto saved = recordings(game);
    REQUIRE(saved.size() == 1);
    CHECK(saved[0].kind == "Offline");
    CHECK(saved[0].title == "Team 0, Team 1");
    CHECK(played_back(game, saved[0]) == match.steps());
    CHECK(saved_as->value().name == saved[0].file.filename().string());
    // Were a second round played, the first's name would say so.
    CHECK(saved_as->value().first_round_name.value_or("").contains("[Offline Round 1] Team 0, Team 1.WAgame"));

    // The header holds when the match started, as time() counts it.
    const auto bytes = game.folder().read(std::format("User\\Games\\{}", saved[0].file.filename().string()));
    REQUIRE(bytes.has_value());
    const auto file = wagame::parse(bytes.value()).value();
    const auto header = wagame::parse_header(file).value();
    REQUIRE(header.prefix.times.size() == 1);
    CHECK(header.prefix.times[0].time >= static_cast<std::uint32_t>(before));
    CHECK(header.prefix.times[0].time <= static_cast<std::uint32_t>(after));

    // A recording played saves none.
    auto replay =
        Match::load(saved[0].file, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                    wh::controls::default_bindings())
            .value();
    CHECK(replay.save_recording().value() == std::nullopt);
    CHECK(recordings(game).size() == 1);

    // Once: a second save writes nothing.
    REQUIRE(std::filesystem::remove(saved[0].file));
    CHECK(match.save_recording().value() == std::nullopt);
    CHECK(recordings(game).empty());
}

TEST_CASE("an offline round that ended goes on to the next round, which plays and is recorded as round 2", "[game]") {
    constexpr std::uint32_t RANDOM = 7;
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const LocalChoices chosen = ending_soon();
    auto first = Match::start(chosen, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                              wh::controls::default_bindings())
                     .value();
    REQUIRE(play_to_end(first).has_value());
    REQUIRE(first.end() == MatchEnd::ROUND_ENDED);

    // Team 0 tops the standings as the sudden death ends the round: the win
    // is its colour's, and the match goes on, as the scheme needs more.
    const auto ended = first.finish_offline(RANDOM).value();
    CHECK(ended.outcome == wh::sim::setup::RoundOutcome::NEXT_ROUND);
    CHECK(ended.winner == chosen.teams.teams()[0].alliance);
    REQUIRE(ended.played.has_value());
    CHECK(ended.played.value().counted.teams[0].value().wins == 1);
    CHECK(ended.played.value().counted.teams[1].value().wins == 0);
    CHECK_FALSE(first.finish_offline(RANDOM).has_value());

    const LocalChoices next = wh::game::next_round_choices(chosen, ended.rolling_seed);
    CHECK(next.rolling_seed == ended.rolling_seed);
    CHECK(next.map == chosen.map);
    auto second =
        Match::start_next(next, ended.played.value(), 1, game.folder().root(),
                          wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings())
            .value();
    REQUIRE(play_to_end(second).has_value());
    REQUIRE(second.save_recording().has_value());

    const auto saved = recordings(game);
    REQUIRE(saved.size() == 1);
    CHECK(saved[0].file.filename().string().contains("[Offline Round 2] Team 0, Team 1"));
    CHECK(played_back(game, saved[0]) == second.steps());
}

TEST_CASE("an offline round's win is its winner's colour, not the number of its alliance in the match", "[game]") {
    // Green and yellow, the match's alliances 0 and 1.
    constexpr std::int8_t GREEN = 2;
    constexpr std::int8_t YELLOW = 3;
    SyntheticGame game;
    wh::testing::install_match_files(game);
    LocalChoices chosen = ending_soon();
    for (const std::size_t team : {std::size_t{1}, std::size_t{0}}) {
        chosen.teams.step_colour(team, StepWay::UP);
        chosen.teams.step_colour(team, StepWay::UP);
    }

    REQUIRE(chosen.teams.teams()[0].alliance == GREEN);
    REQUIRE(chosen.teams.teams()[1].alliance == YELLOW);
    auto match = Match::start(chosen, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                              wh::controls::default_bindings())
                     .value();
    REQUIRE(play_to_end(match).has_value());
    const auto ended = match.finish_offline(0).value();
    REQUIRE(ended.played.has_value());
    const auto& counted = ended.played.value().counted.teams;
    const std::size_t won = counted[0].value().wins == 1 ? 0 : 1;
    REQUIRE(counted[won].value().wins == 1);
    CHECK(ended.winner == chosen.teams.teams()[won].alliance);
    CHECK(ended.winner >= GREEN);
}

TEST_CASE("an offline match's next round on a map of the library plays the land of the seed picked after the last",
          "[game]") {
    constexpr std::string_view LIBRARY_MAP = "Bridge";
    constexpr std::uint32_t MAP_SEED = 0x0BAD'CAFE;
    constexpr std::uint32_t RANDOM = 7;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::testing::install_library_map(game, LIBRARY_MAP);
    LocalChoices chosen = ending_soon();
    chosen.map = wh::game::LibraryMap{.name = std::string(LIBRARY_MAP), .seed = MAP_SEED};
    auto first = Match::start(chosen, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                              wh::controls::default_bindings())
                     .value();
    REQUIRE(play_to_end(first).has_value());
    const auto ended = first.finish_offline(RANDOM).value();
    REQUIRE(ended.played.has_value());
    REQUIRE(ended.rolling_seed != MAP_SEED);

    // The second round's recording names the map's new seed, the one its
    // land is rolled on.
    const LocalChoices next = wh::game::next_round_choices(chosen, ended.rolling_seed);
    auto second =
        Match::start_next(next, ended.played.value(), 1, game.folder().root(),
                          wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings())
            .value();
    REQUIRE(second.save_recording().has_value());
    const auto saved = recordings(game);
    REQUIRE(saved.size() == 1);
    const auto bytes = game.folder().read(std::format("User\\Games\\{}", saved[0].file.filename().string()));
    REQUIRE(bytes.has_value());
    const auto file = wagame::parse(bytes.value()).value();
    CHECK(wh::match_setup::map_request(file.map_descriptor).value().seed == ended.rolling_seed);
}

TEST_CASE("an offline match's next round on a map of the library takes the seed picked for it as the map's own",
          "[game]") {
    constexpr std::uint32_t PICKED = 0x5EED;
    LocalChoices chosen = choices(2);
    chosen.map = wh::game::LibraryMap{.name = "Woods", .seed = 1};
    chosen.wormhead_rules = {1, 1, 4, 0, 0, 1, 1};
    const LocalChoices next = wh::game::next_round_choices(chosen, PICKED);
    CHECK(next.rolling_seed == PICKED);
    CHECK(next.map == wh::game::MatchMapSource(wh::game::LibraryMap{.name = "Woods", .seed = PICKED}));
    CHECK(next.wormhead_rules == chosen.wormhead_rules);
}

TEST_CASE("an offline match whose scheme asks for no wins is over after its first round", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    LocalChoices chosen = ending_soon();
    while (chosen.scheme.quick_option(QuickOption::WINS) != 0) {
        const auto before = chosen.scheme.quick_option(QuickOption::WINS);
        chosen.scheme.step_quick_option(QuickOption::WINS, StepWay::DOWN, StepEnds::STOP);
        REQUIRE(chosen.scheme.quick_option(QuickOption::WINS) != before);
    }

    auto match = Match::start(chosen, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                              wh::controls::default_bindings())
                     .value();
    REQUIRE(play_to_end(match).has_value());
    const auto ended = match.finish_offline(0).value();
    CHECK(ended.outcome == wh::sim::setup::RoundOutcome::MATCH_OVER);
    CHECK(ended.played.has_value());
}

TEST_CASE("an offline round left before it ended goes back to Match setup, and a recording has no round to count",
          "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    const auto ended = match.finish_offline(0).value();
    CHECK(ended.outcome == wh::sim::setup::RoundOutcome::QUIT);
    CHECK(ended.winner == -1);
    CHECK_FALSE(ended.played.has_value());

    REQUIRE(match.save_recording().has_value());
    const auto saved = recordings(game);
    REQUIRE(saved.size() == 1);
    auto replay =
        Match::load(saved[0].file, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                    wh::controls::default_bindings())
            .value();
    CHECK_FALSE(replay.finish_offline(0).has_value());
}

TEST_CASE("a round left with Quit keeps its recording, which plays back to the Quit", "[game]") {
    PlayedHere played;
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::Key::ESCAPE);
    ask_to_quit(played);
    played.click(0);
    constexpr std::uint64_t A_WHILE_MS = 20000;
    for (const std::uint64_t until = played.now + A_WHILE_MS; played.now < until && !played.match.end();) {
        static_cast<void>(played.play_until(played.now + FrameClock::FRAME_MS));
    }

    REQUIRE(played.match.end().has_value());
    REQUIRE(played.match.save_recording().has_value());
    const auto saved = recordings(played.game);
    REQUIRE(saved.size() == 1);
    // It plays back to the round's end, which the round's end command
    // (22, quit) at its end gives it.
    const auto steps = played_back(played.game, saved[0]);
    REQUIRE(steps.has_value());
    CHECK(steps.value() >= played.match.steps());
}

TEST_CASE("the chat line sends what was typed in it with Return, and the round's recording keeps the line", "[game]") {
    PlayedHere played;
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::Key::PAGE_DOWN);
    for (const char32_t typed : {U'h', U'i'}) {
        played.devices.apply(wh::controls::TextEvent{.code_point = typed});
    }

    static_cast<void>(played.play_until(played.now + FrameClock::FRAME_MS));
    // Return is typed too, as Windows types it (GameInput).
    played.devices.apply(wh::controls::TextEvent{.code_point = U'\r'});
    played.press(wh::controls::Key::RETURN);
    CHECK(played.match.typing());
    played.press(wh::controls::Key::PAGE_UP);
    REQUIRE_FALSE(played.match.typing());
    played.press(wh::controls::Key::ESCAPE);
    ask_to_quit(played);
    played.click(0);
    constexpr std::uint64_t A_WHILE_MS = 20000;
    for (const std::uint64_t until = played.now + A_WHILE_MS; played.now < until && !played.match.end();) {
        static_cast<void>(played.play_until(played.now + FrameClock::FRAME_MS));
    }

    REQUIRE(played.match.save_recording().has_value());
    const auto saved = recordings(played.game);
    REQUIRE(saved.size() == 1);
    const auto bytes = played.game.folder().read(std::format("User\\Games\\{}", saved[0].file.filename().string()));
    REQUIRE(bytes.has_value());
    const auto file = wagame::parse(bytes.value()).value();
    const auto header = wagame::parse_header(file).value();
    const auto commands = wagame::decode_body(file.body, wagame::replay_stream(file, header.prefix)).value();
    // The line for everyone (target -1), its text after three words.
    constexpr std::int32_t HI = 0x6968;
    const auto line = std::ranges::find_if(commands, [](const wagame::RecordedCommand& recorded) {
        return recorded.command.id == wh::protocol::commands::Id::CHAT;
    });
    REQUIRE(line != commands.end());
    CHECK(line->command.payload.word(2) == -1);
    CHECK(line->command.payload.word(3) == HI);
}

namespace {

// The match played to its first turn, with its chat line open.
void open_chat(PlayedHere& played) {
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::Key::PAGE_DOWN);
    REQUIRE(played.match.typing());
}

}  // namespace

TEST_CASE("a line typed and sent here shows in the chat's history", "[game]") {
    const auto drawn = [](std::u32string_view sent) {
        PlayedHere played;
        open_chat(played);
        played.type(sent);
        played.send();
        // The line is empty again either way; only the history differs. The
        // synthetic font's characters all look alike, so the lines differ in
        // length.
        static_cast<void>(played.play_until(played.now + SLIDE_MS));
        return played.band_pixels;
    };
    CHECK(drawn(U"hi") != drawn(U"hiii"));
}

TEST_CASE("an away player's open chat line doesn't hold a recorded match", "[game]") {
    PlayedHere played;
    open_chat(played);
    played.type(U"/away");
    played.send();
    REQUIRE(played.match.typing());
    const std::size_t steps = played.match.steps();
    static_cast<void>(played.play_until(played.now + SLIDE_MS));
    CHECK(played.match.steps() > steps);
}

TEST_CASE("the typed line takes the HUD's width after a resize", "[game]") {
    constexpr std::int32_t WIDER = 1280;
    // Wider than the line at 640 wide, narrower than at 1280, in the
    // synthetic font's 4-pixel glyphs. At 640 the line scrolls to its end,
    // and two lengths show alike; at 1280 each shows whole.
    constexpr std::size_t LONGER = 180;
    constexpr std::size_t LONG = 170;
    const auto drawn = [](std::size_t length) {
        PlayedHere played;
        open_chat(played);
        played.match.resize({.world = {.width = WIDER, .height = PlayedHere::HEIGHT}, .hud = std::nullopt});
        played.type(std::u32string(length, U'w'));
        static_cast<void>(played.play_until(played.now + SLIDE_MS));
        return played.band_pixels;
    };
    CHECK(drawn(LONGER) != drawn(LONG));
}

namespace {

// The chat line's box in the band's picture: 2 columns in, under the 32
// lines of the history and 4 rows, a cell high. The first and the last
// column in it drawn other than the backdrop, which the column left of the
// box shows; none if the box is all backdrop.
struct Drawn {
    std::int32_t left = 0;
    std::int32_t right = 0;
};

std::optional<Drawn> drawn_in_line_box(const PlayedHere& played, std::int32_t line_width) {
    constexpr std::int32_t BOX_LEFT = 2;
    constexpr std::int32_t HISTORY_LINES = 32;
    constexpr std::int32_t BELOW_HISTORY = 4;
    const std::int32_t top = (played.chat_cell * HISTORY_LINES) + BELOW_HISTORY;
    const auto at = [&played](std::int32_t x, std::int32_t y) {
        return played.band_pixels.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(played.band_stride)) +
                                     static_cast<std::size_t>(x));
    };
    REQUIRE(played.band_stride == played.band_width);
    const std::uint8_t backdrop = at(BOX_LEFT - 1, top);
    Drawn drawn{.left = BOX_LEFT + line_width, .right = BOX_LEFT - 1};
    for (std::int32_t y = top; y < top + played.chat_cell; ++y) {
        for (std::int32_t x = BOX_LEFT; x < BOX_LEFT + line_width; ++x) {
            if (at(x, y) != backdrop) {
                drawn.left = std::min(drawn.left, x);
                drawn.right = std::max(drawn.right, x);
            }
        }
    }

    return drawn.right >= drawn.left ? std::optional(drawn) : std::nullopt;
}

}  // namespace

TEST_CASE("the chat line's box is the chat column less 3 wide and a cell high, as the screen is", "[game]") {
    struct Screen {
        std::int32_t width;
        std::int32_t height;
        // The width it is resized to, if it is.
        std::optional<std::int32_t> resized;
        // The line's width: the screen's less the players' sidebar and 3.
        std::int32_t line_width;
    };

    const Screen screen = GENERATE(Screen{.width = 640, .height = 480, .resized = std::nullopt, .line_width = 497},
                                   Screen{.width = 1280, .height = 720, .resized = std::nullopt, .line_width = 977},
                                   Screen{.width = 640, .height = 480, .resized = 1280, .line_width = 1137});
    // The message's ends, in the synthetic font, are within a glyph's
    // spacing of the box's middle.
    constexpr std::int32_t SPACING = 2;
    CAPTURE(screen.width, screen.height, screen.resized);

    PlayedHere played({.width = screen.width, .height = screen.height});
    open_chat(played);
    if (screen.resized) {
        played.match.resize({.world = {.width = *screen.resized, .height = screen.height}, .hud = std::nullopt});
    }

    // Away, the box shows the away message in its middle.
    played.type(U"/away");
    played.send();
    static_cast<void>(played.play_until(played.now + SLIDE_MS));
    const std::optional<Drawn> drawn = drawn_in_line_box(played, screen.line_width);
    REQUIRE(drawn.has_value());
    const std::int32_t ends = drawn.value().left + drawn.value().right;
    const std::int32_t box_ends = (2 * 2) + screen.line_width - 1;
    CHECK(ends >= box_ends - SPACING);
    CHECK(ends <= box_ends + SPACING);
}

TEST_CASE("a match on a map of WA's list is recorded with the map's name and seed", "[game]") {
    constexpr std::string_view LIBRARY_MAP = "Bridge";
    constexpr std::uint32_t MAP_SEED = 0x0BAD'CAFE;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::testing::install_library_map(game, LIBRARY_MAP);
    LocalChoices chosen = choices(2);
    chosen.map = wh::game::LibraryMap{.name = std::string(LIBRARY_MAP), .seed = MAP_SEED};
    auto match = Match::start(chosen, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                              wh::controls::default_bindings())
                     .value();
    REQUIRE(match.save_recording().has_value());

    const auto saved = recordings(game);
    REQUIRE(saved.size() == 1);
    const auto bytes = game.folder().read(std::format("User\\Games\\{}", saved[0].file.filename().string()));
    REQUIRE(bytes.has_value());
    const auto file = wagame::parse(bytes.value()).value();
    const auto map = wh::match_setup::map_request(file.map_descriptor).value();
    CHECK(map.descriptor_kind == wh::sim::MapKind::NAMED);
    CHECK(map.seed == MAP_SEED);
    std::vector<std::uint8_t> library_name;
    std::ranges::transform(LIBRARY_MAP, std::back_inserter(library_name),
                           [](char unit) { return static_cast<std::uint8_t>(unit); });
    CHECK(map.name == library_name);
    CHECK(Match::load(saved[0].file, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                      wh::controls::default_bindings())
              .has_value());
}

TEST_CASE("a button held down as Quit asks to confirm doesn't answer the confirmation", "[game]") {
    PlayedHere played;
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::Key::ESCAPE);
    ask_to_quit(played);
    // Back to the menu, the pointer still on Quit, its button pressed and
    // held: the menu's press takes the button, so the confirmation that
    // opens pointing at "Yes" doesn't read it until it is let go.
    played.press(wh::controls::Key::ESCAPE);
    REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::MENU);
    played.devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = true});
    static_cast<void>(played.play_until(played.now + SLIDE_MS));
    CHECK(played.match.escape_menu() == wh::game::EscapeMenuShown::CONFIRMATION);
    played.devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = false});
    static_cast<void>(played.play_until(played.now + SLIDE_MS));
    CHECK(played.match.escape_menu() == wh::game::EscapeMenuShown::CONFIRMATION);
    CHECK_FALSE(played.match.end().has_value());
}

TEST_CASE("Escape refused while the round ends is heard as the warning beep", "[game]") {
    PlayedHere played({.bindings = wh::controls::default_bindings(), .heard = EffectSample::WARNING_BEEP});
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::Key::ESCAPE);
    ask_to_quit(played);
    played.click(0);
    REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::NONE);
    played.hush();
    played.press(wh::controls::Key::ESCAPE);
    CHECK(played.match.escape_menu() == wh::game::EscapeMenuShown::NONE);
    CHECK(played.heard());
}

TEST_CASE("a press on a line of the Escape menu is heard", "[game]") {
    PlayedHere played({.bindings = wh::controls::default_bindings(), .heard = EffectSample::CURSOR_SELECT});
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::Key::ESCAPE);
    played.hush();
    ask_to_quit(played);
    CHECK(played.heard());
}

TEST_CASE("the Escape menu slides in over the match while it is open, and is gone once it has slid away", "[game]") {
    PlayedHere played;
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    // The textures the match has sent so far, those the menu's opening
    // sent, and where a frame drew from each.
    std::vector<wh::renderer::gpu::TextureId> sent;
    std::vector<wh::renderer::gpu::TextureId> menu;
    const auto frame = [&](bool menu_open) {
        played.match.advance(played.now, played.devices);
        played.now += FrameClock::FRAME_MS;
        const wh::game::MatchFrame drawn = played.match.frame();
        std::vector<std::pair<wh::renderer::gpu::TextureId, wh::renderer::ClipRect>> used;
        for (const auto* pixels : {&drawn.drawn, drawn.hud ? &*drawn.hud : nullptr}) {
            if (pixels == nullptr) {
                continue;
            }

            const wh::renderer::gpu::FrameOps& ops = wh::game::testing::ops_of(*pixels);
            for (const wh::renderer::gpu::Texture& texture : ops.textures) {
                if (menu_open && !std::ranges::contains(sent, texture.id)) {
                    menu.push_back(texture.id);
                }

                sent.push_back(texture.id);
            }

            for (const wh::renderer::gpu::Op& op : ops.ops) {
                if (const auto* blit = std::get_if<wh::renderer::gpu::Blit>(&op)) {
                    used.emplace_back(blit->source, blit->area);
                }
            }
        }

        // Where the frame drew from the menu's pictures.
        std::vector<wh::renderer::ClipRect> menu_drawn;
        for (const auto& [source, area] : used) {
            if (std::ranges::contains(menu, source)) {
                menu_drawn.push_back(area);
            }
        }

        return menu_drawn;
    };

    for (const std::uint64_t until = played.now + SLIDE_MS; played.now < until;) {
        static_cast<void>(frame(false));
    }

    // Opened, the menu's pictures are sent and drawn from. It takes frames
    // to slide in: the frame after Escape draws it part way, where it isn't
    // once it is in.
    played.devices.apply(wh::controls::KeyEvent{.key = wh::controls::Key::ESCAPE, .down = true});
    static_cast<void>(frame(true));
    played.devices.apply(wh::controls::KeyEvent{.key = wh::controls::Key::ESCAPE, .down = false});
    REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::MENU);
    const std::vector<wh::renderer::ClipRect> sliding = frame(true);
    for (const std::uint64_t until = played.now + SLIDE_MS; played.now < until;) {
        static_cast<void>(frame(true));
    }

    const std::vector<wh::renderer::ClipRect> slid_in = frame(true);
    CHECK_FALSE(menu.empty());
    CHECK_FALSE(sliding.empty());
    CHECK_FALSE(slid_in.empty());
    CHECK(sliding != slid_in);
    CHECK(frame(true) == slid_in);

    // Closed, it slides away, and is drawn no more.
    played.press(wh::controls::Key::ESCAPE);
    REQUIRE(played.match.escape_menu() == wh::game::EscapeMenuShown::NONE);
    for (const std::uint64_t until = played.now + SLIDE_MS; played.now < until;) {
        static_cast<void>(frame(false));
    }

    CHECK(frame(false).empty());
}

TEST_CASE("a match this machine plays goes by the player's bindings", "[game]") {
    wh::controls::BindingSet bindings = wh::controls::default_bindings();
    bindings.bind(wh::controls::Action::POINTER_SECONDARY, {{.control = wh::controls::GamepadButton::WEST}});
    bindings.bind(wh::controls::Action::BACKFLIP, {});
    PlayedHere played({.bindings = bindings, .heard = std::nullopt});
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::GamepadButton::NORTH);
    CHECK(played.play_until(played.now + SLIDE_MS).drawn == 0);
    played.press(wh::controls::GamepadButton::WEST);
    CHECK(played.play_until(played.now + SLIDE_MS).drawn > 0);
}

TEST_CASE("a match this machine plays has the mouse's buttons where the player put them", "[game]") {
    // The right button's panel on Q, and nowhere else.
    wh::controls::BindingSet bindings = wh::controls::default_bindings();
    bindings.bind(wh::controls::Action::POINTER_SECONDARY, {{.control = wh::controls::Key::Q}});
    PlayedHere played({.bindings = bindings, .heard = std::nullopt});
    static_cast<void>(played.play_until(TURN_STARTED_MS));
    played.press(wh::controls::MouseButton::RIGHT);
    CHECK(played.play_until(played.now + SLIDE_MS).drawn == 0);
    played.press(wh::controls::Key::Q);
    CHECK(played.play_until(played.now + SLIDE_MS).drawn > 0);
}

namespace {

// Long into the first turn, with the camera at rest: the stick's motion,
// and the mouse's once the camera rests again, two seconds on.
constexpr std::uint64_t STICK_MS = 1500;
constexpr std::uint64_t MOUSE_MS = 3800;
constexpr std::uint64_t MOVING_MS = 200;

// The world as the CPU draws it at `until`, the stick, the mouse or both
// having moved the pointer slowly for a while.
std::vector<std::uint8_t> slowly_steered(const SyntheticGame& game, std::uint64_t until, bool stick, bool mouse) {
    // 6 pixels a frame, as a stick at its edge moves the pointer on a screen
    // of 144 frames a second: slower than WA's camera unlock speed, 16.
    constexpr wh::controls::PointerMotion SLOW{.dx = 6, .dy = 0};

    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    match.set_backend(wh::game::DrawBackend::CPU);
    REQUIRE(match.show(PlayedHere::WIDTH, PlayedHere::HEIGHT, {}));
    Devices devices;
    for (std::uint64_t now = 0; now < until; now += FrameClock::FRAME_MS) {
        if (stick && now >= STICK_MS && now < STICK_MS + MOVING_MS) {
            devices.steer(SLOW);
        }

        if (mouse && now >= MOUSE_MS) {
            devices.apply(SLOW);
        }

        match.advance(now, devices);
    }

    const auto frame = match.frame();
    const std::span<const std::uint8_t> pixels = wh::game::testing::pixels_of(frame.drawn).pixels();
    return {pixels.begin(), pixels.end()};
}

}  // namespace

namespace {

// How a match is keyed: `held` held down with the key, the picture `after_ms`
// after the key's frame, the match shown with `look`, and a recording played
// in place of a match played here.
struct Keying {
    wh::controls::Key held = wh::controls::Key::NONE;
    std::uint64_t after_ms = 0;
    wh::game::MatchLook look{};
    bool recorded = false;
};

// The world as the CPU draws it a second into a match played here, or into a
// recording played, `key` pressed for its last frame, as `keying` says.
std::vector<std::uint8_t> keyed(const SyntheticGame& game, wh::controls::Key key, const Keying& keying = {}) {
    constexpr std::uint64_t PLAYED_MS = 1000;
    auto match =
        keying.recorded
            ? Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-long.WAgame", game.folder().root(),
                          wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings())
            : Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                           wh::controls::default_bindings());
    REQUIRE(match);
    match->set_backend(wh::game::DrawBackend::CPU);
    REQUIRE(match->show(PlayedHere::WIDTH, PlayedHere::HEIGHT, keying.look));
    Devices devices;
    std::uint64_t now = 0;
    for (; now < PLAYED_MS; now += FrameClock::FRAME_MS) {
        match->advance(now, devices);
    }

    if (keying.held != wh::controls::Key::NONE) {
        devices.apply(wh::controls::KeyEvent{.key = keying.held, .down = true});
    }

    devices.apply(wh::controls::KeyEvent{.key = key, .down = true});
    match->advance(now, devices);
    devices.apply(wh::controls::KeyEvent{.key = key, .down = false});
    devices.apply(wh::controls::KeyEvent{.key = keying.held, .down = false});
    for (const std::uint64_t until = now + keying.after_ms; now < until;) {
        now += FrameClock::FRAME_MS;
        match->advance(now, devices);
    }

    const auto frame = match->frame();
    const std::span<const std::uint8_t> pixels = wh::game::testing::pixels_of(frame.drawn).pixels();
    return {pixels.begin(), pixels.end()};
}

}  // namespace

// Three tests, each quick: every check plays a match of its own.
TEST_CASE("Insert in a match played here changes what its next frame shows", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const std::vector<std::uint8_t> plain = keyed(game, wh::controls::Key::NONE);
    CHECK(keyed(game, wh::controls::Key::NONE) == plain);
    CHECK(keyed(game, wh::controls::Key::INSERT) != plain);
}

TEST_CASE("Delete in a match played here changes what its next frame shows", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const std::vector<std::uint8_t> plain = keyed(game, wh::controls::Key::NONE);
    CHECK(keyed(game, wh::controls::Key::DELETE_FORWARD) != plain);
}

TEST_CASE("Shift+Delete in a match played here slides the energy bars out", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    // The energy bars slide out from the frame after.
    constexpr std::uint64_t SLIDING_MS = 200;
    const std::vector<std::uint8_t> plain = keyed(game, wh::controls::Key::NONE, {.after_ms = SLIDING_MS});
    CHECK(keyed(game, wh::controls::Key::DELETE_FORWARD,
                {.held = wh::controls::Key::LEFT_SHIFT, .after_ms = SLIDING_MS}) != plain);
}

TEST_CASE("a match shown with the energy bars out starts with them out, as Shift+Delete left them", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    // Long enough for the bars that Shift+Delete slides to be all the way out.
    constexpr std::uint64_t SLID_MS = 2000;
    const std::vector<std::uint8_t> out =
        keyed(game, wh::controls::Key::NONE, {.after_ms = SLID_MS, .look = {.energy_bars = false}});
    CHECK(out != keyed(game, wh::controls::Key::NONE, {.after_ms = SLID_MS}));
    CHECK(out ==
          keyed(game, wh::controls::Key::DELETE_FORWARD, {.held = wh::controls::Key::LEFT_SHIFT, .after_ms = SLID_MS}));
}

TEST_CASE("Insert and Delete while a recording plays change what its next frame shows", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const std::vector<std::uint8_t> plain = keyed(game, wh::controls::Key::NONE, {.recorded = true});
    CHECK(keyed(game, wh::controls::Key::NONE, {.recorded = true}) == plain);
    CHECK(keyed(game, wh::controls::Key::INSERT, {.recorded = true}) != plain);
    CHECK(keyed(game, wh::controls::Key::DELETE_FORWARD, {.recorded = true}) != plain);
}

// Two tests, each quick: the matches are long.
TEST_CASE("a stick's slow motion moves the camera of a match played here", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    constexpr std::uint64_t STEERED_MS = STICK_MS + MOVING_MS;
    CHECK(slowly_steered(game, STEERED_MS, true, false) != slowly_steered(game, STEERED_MS, false, false));
}

TEST_CASE("a mouse's slow motion doesn't move the camera of a match played here, once the stick's is taken", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    // The stick's motion taken, the mouse's is WA's again.
    constexpr std::uint64_t MOVED_MS = MOUSE_MS + MOVING_MS;
    CHECK(slowly_steered(game, MOVED_MS, true, true) == slowly_steered(game, MOVED_MS, true, false));
}

TEST_CASE("a match that doesn't start says why in the player's words, and the log what stopped it", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    // What stopped the set-up is the log's.
    const wh::testing::CapturedLogs logs;
    CHECK(Match::start(choices(0), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                       wh::controls::default_bindings())
              .error() == "WORMHEAD doesn't play a match set up like this yet");
    // A folder with only WA.exe has none of the files the match is set up on.
    CHECK(Match::start(choices(2), wh::assets::test::builtin_schemes_folder(), wh::assets::test::made_builtin_schemes(),
                       wh::controls::default_bindings())
              .error() == "the game's files don't set it up");
    const auto warnings = logs.warnings();
    REQUIRE(warnings.size() == 2);
    CHECK(warnings[0].text.starts_with("the match isn't set up: "));
    CHECK(warnings[1].text.starts_with("the match doesn't set up: "));
}

TEST_CASE("a match whose WORMHEAD rules don't read or can't be played says which", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const auto start = [&](const LocalChoices& chosen) {
        return Match::start(chosen, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                            wh::controls::default_bindings());
    };

    LocalChoices chosen = choices(2);
    chosen.wormhead_rules = {1, 1};
    const auto unreadable = start(chosen);
    REQUIRE_FALSE(unreadable.has_value());
    CHECK(unreadable.error() == "the WORMHEAD rules don't read");

    // Standard simultaneous turns with ghost worms are valid rules this build
    // doesn't play yet.
    chosen.wormhead_rules = {1, 1, 4, 0, 1, 0, 1};
    const auto unsupported = start(chosen);
    REQUIRE_FALSE(unsupported.has_value());
    CHECK(unsupported.error() == "WORMHEAD doesn't play these rules yet");
}

TEST_CASE("an offline next round inheriting unsupported WORMHEAD rules says so", "[game]") {
    constexpr std::uint32_t RANDOM = 7;
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const LocalChoices chosen = ending_soon();
    auto first = Match::start(chosen, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                              wh::controls::default_bindings())
                     .value();
    REQUIRE(play_to_end(first).has_value());
    const auto ended = first.finish_offline(RANDOM);
    REQUIRE(ended.has_value());
    const auto& played = ended.value().played;
    REQUIRE(played.has_value());

    wh::game::PlayedRound inherited = played.value();
    inherited.counted.wormhead_rules =
        wh::sim::WormheadRules{.turn_mode = wh::sim::WormheadTurnMode::SIMULTANEOUS, .ghost_worms = true};
    const LocalChoices next = wh::game::next_round_choices(chosen, ended.value().rolling_seed);
    const auto started =
        Match::start_next(next, inherited, 1, game.folder().root(),
                          wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings());
    REQUIRE_FALSE(started.has_value());
    CHECK(started.error() == "WORMHEAD doesn't play these rules yet");
}

TEST_CASE("a match this machine plays takes no step while the window is minimized, and lets go of the keys", "[game]") {
    // Long enough for a step, had the match not waited.
    constexpr std::uint64_t MINIMIZED_MS = 1000;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    auto match =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    Devices devices;
    std::uint64_t now = 0;
    match.advance(now, devices);
    match.advance(now += FrameClock::FRAME_MS, devices);
    REQUIRE(match.steps() == 1);

    devices.apply(wh::controls::KeyEvent{.key = wh::controls::Key::A, .down = true});
    match.set_minimized(true, devices);
    CHECK_FALSE(devices.window().captured);
    CHECK_FALSE(devices.slot_down(wh::controls::Key::A));
    for (const std::uint64_t until = now + MINIMIZED_MS; now < until;) {
        match.advance(now += FrameClock::FRAME_MS, devices);
    }

    CHECK(match.steps() == 1);

    // Shown again, the match has the cursor and reads the key still held.
    match.set_minimized(false, devices);
    CHECK(devices.window().captured);
    CHECK(devices.slot_down(wh::controls::Key::A));
    match.advance(now += FrameClock::FRAME_MS, devices);
    CHECK(match.steps() == 2);
}

TEST_CASE("a match played here, shown again after a while minimized, is as it was before", "[game]") {
    constexpr std::int32_t WIDTH = 640;
    constexpr std::int32_t HEIGHT = 480;
    constexpr std::uint64_t MINIMIZED_MS = 1000;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    auto away =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    auto stayed =
        Match::start(choices(2), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    REQUIRE(away.show(WIDTH, HEIGHT, {}));
    REQUIRE(stayed.show(WIDTH, HEIGHT, {}));
    Devices devices;
    away.advance(0, devices);
    stayed.advance(0, devices);
    away.advance(FrameClock::FRAME_MS, devices);
    stayed.advance(FrameClock::FRAME_MS, devices);

    // A second away: no tick of the display, so the match fades in no
    // further than the one that stayed, a frame on.
    std::uint64_t now = FrameClock::FRAME_MS;
    away.set_minimized(true, devices);
    for (const std::uint64_t until = now + MINIMIZED_MS; now < until;) {
        away.advance(now += FrameClock::FRAME_MS, devices);
    }

    away.set_minimized(false, devices);
    away.advance(now + FrameClock::FRAME_MS, devices);
    stayed.advance(2 * FrameClock::FRAME_MS, devices);
    CHECK(away.steps() == stayed.steps());
    CHECK(away.frame().palette == stayed.frame().palette);
}

TEST_CASE("a match played here, minimized as its round ends, ends only once it is shown again", "[game]") {
    // Well within the round's end's fade to black, which takes about a
    // second: 51 frames.
    constexpr std::uint64_t BEFORE_THE_END_MS = 10 * FrameClock::FRAME_MS;
    constexpr std::uint64_t MINIMIZED_MS = 2000;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    Devices devices;

    // Played through first, for when it ends.
    auto through =
        Match::start(ending_soon(), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    std::uint64_t now = 0;
    for (; now <= MOST_TIME_MS && !through.end(); now += FrameClock::FRAME_MS) {
        through.advance(now, devices);
    }

    REQUIRE(through.end() == MatchEnd::ROUND_ENDED);
    const std::uint64_t ended_ms = now - FrameClock::FRAME_MS;

    // Minimized as it fades, it doesn't end; shown again, the fade goes on
    // from where it was.
    auto away =
        Match::start(ending_soon(), game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                     wh::controls::default_bindings())
            .value();
    for (now = 0; now < ended_ms - BEFORE_THE_END_MS; now += FrameClock::FRAME_MS) {
        away.advance(now, devices);
    }

    away.set_minimized(true, devices);
    for (const std::uint64_t until = now + MINIMIZED_MS; now < until; now += FrameClock::FRAME_MS) {
        away.advance(now, devices);
    }

    CHECK_FALSE(away.end());
    away.set_minimized(false, devices);
    for (const std::uint64_t until = now + BEFORE_THE_END_MS; now <= until; now += FrameClock::FRAME_MS) {
        away.advance(now, devices);
    }

    CHECK(away.end() == MatchEnd::ROUND_ENDED);
    CHECK(away.steps() == through.steps());
}

TEST_CASE("a recording is heard, its sounds from the game's files", "[game]") {
    constexpr std::uint64_t PLAYED_MS = 4000;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_match_sounds(game.folder().root());
    auto match =
        Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame", game.folder().root(),
                    wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings())
            .value();
    CHECK(heard_frames(match, PLAYED_MS) > 0);
}

TEST_CASE("a recording plays on while the window is minimized", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    auto match =
        Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame", game.folder().root(),
                    wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings())
            .value();
    Devices devices;
    match.set_minimized(true, devices);
    match.advance(0, devices);
    match.advance(FrameClock::FRAME_MS, devices);
    CHECK(match.steps() == 1);
    CHECK(devices.window().captured);
}

TEST_CASE("a recording plays the same with keys pressed: they're this machine's, not the recording's", "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    auto match =
        Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame", game.folder().root(),
                    wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings())
            .value();
    CHECK_FALSE(match.live());
    Devices devices;
    devices.apply(wh::controls::GamepadEvent{.gamepad = 0, .connected = true});
    devices.apply(
        wh::controls::GamepadButtonEvent{.gamepad = 0, .button = wh::controls::GamepadButton::START, .down = true});
    match.advance(0, devices);
    match.advance(FrameClock::FRAME_MS, devices);
    CHECK(match.steps() == 1);
    CHECK(match.escape_menu() == wh::game::EscapeMenuShown::NONE);
}

namespace {

// A recording played a frame of the app's time at a time, with keys pressed
// on this machine.
struct Watched {
    // The steps the recording takes in `ms` of the app's time.
    std::size_t steps_in(std::uint64_t ms) {
        const std::size_t before = match.steps();
        for (const std::uint64_t until = now + ms; now < until;) {
            now += FrameClock::FRAME_MS;
            match.advance(now, devices);
        }

        return match.steps() - before;
    }

    // `key` pressed for a frame, with `held` held down through it.
    void press(wh::controls::Key key, std::optional<wh::controls::Key> held = std::nullopt) {
        if (held) {
            devices.apply(wh::controls::KeyEvent{.key = *held, .down = true});
        }

        devices.apply(wh::controls::KeyEvent{.key = key, .down = true});
        pressed_steps += steps_in(FrameClock::FRAME_MS);
        devices.apply(wh::controls::KeyEvent{.key = key, .down = false});
        if (held) {
            devices.apply(wh::controls::KeyEvent{.key = *held, .down = false});
        }
    }

    static Match loaded(const SyntheticGame& game, const wh::controls::BindingSet& bindings) {
        wh::testing::install_match_files(game);
        return Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-long.WAgame", game.folder().root(),
                           wh::testing::folder_builtin_schemes(game.folder().root()), bindings)
            .value();
    }

    // The player's keys and buttons, as the Controls page left them.
    wh::controls::BindingSet bindings = wh::controls::default_bindings();
    SyntheticGame game{};
    Match match = loaded(game, bindings);
    Devices devices{};
    std::uint64_t now = 0;
    // The steps taken in the frames keys were pressed in.
    std::size_t pressed_steps = 0;
};

}  // namespace

TEST_CASE("a recording plays at the speed its digit keys ask, as WA.exe's playback does", "[game]") {
    using wh::controls::Key;
    constexpr std::uint64_t SECOND_MS = 1000;
    constexpr std::size_t FRAMES_A_SECOND = 50;

    Watched watched;
    watched.match.advance(0, watched.devices);
    CHECK(watched.steps_in(SECOND_MS) == FRAMES_A_SECOND);
    // 3: twice as fast.
    watched.press(Key::DIGIT_3);
    CHECK(watched.pressed_steps == 2);
    CHECK(watched.steps_in(SECOND_MS) == 2 * FRAMES_A_SECOND);
    // Shift and 3: half as fast.
    watched.press(Key::DIGIT_3, Key::LEFT_SHIFT);
    CHECK(watched.steps_in(SECOND_MS) == FRAMES_A_SECOND / 2);
    // 1: as recorded.
    watched.press(Key::DIGIT_1);
    CHECK(watched.steps_in(SECOND_MS) == FRAMES_A_SECOND);
}

TEST_CASE("Page Down opens no chat line over a recording, so a digit pressed with it still sets the speed", "[game]") {
    using wh::controls::Key;
    constexpr std::uint64_t SECOND_MS = 1000;
    constexpr std::size_t FRAMES_A_SECOND = 50;

    Watched watched;
    watched.match.advance(0, watched.devices);
    // A line opened in the frame would take the frame's speed keys.
    watched.press(Key::DIGIT_3, Key::PAGE_DOWN);
    CHECK(watched.steps_in(SECOND_MS) == 2 * FRAMES_A_SECOND);
}

TEST_CASE("a recording plays at the speed of the key the player gave it", "[game]") {
    using wh::controls::Key;
    constexpr std::uint64_t SECOND_MS = 1000;
    constexpr std::size_t FRAMES_A_SECOND = 50;

    wh::controls::BindingSet rebound = wh::controls::default_bindings();
    rebound.bind(wh::controls::Action::REPLAY_SPEED_3, {{.control = Key::K}});
    Watched watched{.bindings = rebound};
    watched.match.advance(0, watched.devices);
    watched.press(Key::DIGIT_3);
    CHECK(watched.steps_in(SECOND_MS) == FRAMES_A_SECOND);
    watched.press(Key::K);
    CHECK(watched.steps_in(SECOND_MS) == 2 * FRAMES_A_SECOND);
}

TEST_CASE("S pauses a recording, and each S after steps it one frame on", "[game]") {
    using wh::controls::Key;
    constexpr std::uint64_t SECOND_MS = 1000;
    constexpr std::size_t FRAMES_A_SECOND = 50;

    Watched watched;
    watched.match.advance(0, watched.devices);
    static_cast<void>(watched.steps_in(SECOND_MS));
    watched.press(Key::S);
    CHECK(watched.pressed_steps == 0);
    CHECK(watched.steps_in(SECOND_MS) == 0);
    watched.press(Key::S);
    watched.press(Key::S);
    CHECK(watched.pressed_steps == 2);
    CHECK(watched.steps_in(SECOND_MS) == 0);
    // A digit lets it run again.
    watched.press(Key::DIGIT_1);
    CHECK(watched.steps_in(SECOND_MS) == FRAMES_A_SECOND);
}

namespace {

// The recording's picture `ms` of the app's time past its last advance, the
// time it is advanced to.
std::vector<std::uint8_t> drawn_after(Watched& watched, std::uint64_t ms) {
    watched.match.advance(watched.now + ms, watched.devices);
    const auto frame = watched.match.frame();
    const std::span<const std::uint8_t> pixels = wh::game::testing::pixels_of(frame.drawn).pixels();
    return {pixels.begin(), pixels.end()};
}

}  // namespace

TEST_CASE("a paused recording is drawn where its last step left it, however far the app's time goes", "[game]") {
    using wh::controls::Key;
    // While the recording's first worms drop in.
    constexpr std::uint64_t DROPPING_MS = 200;
    // Two times within one 20 ms frame.
    constexpr std::uint64_t EARLY_MS = 5;
    constexpr std::uint64_t LATE_MS = 15;

    Watched watched;
    watched.match.set_backend(wh::game::DrawBackend::CPU);
    REQUIRE(watched.match.show(PlayedHere::WIDTH, PlayedHere::HEIGHT, {}));
    watched.match.advance(0, watched.devices);
    static_cast<void>(watched.steps_in(DROPPING_MS));
    // Running, the picture eases on toward the next step. Each picture is
    // taken on its own line: the app's time only goes forward, and the two
    // sides of a comparison may be worked out in either order.
    const std::vector<std::uint8_t> running_early = drawn_after(watched, EARLY_MS);
    const std::vector<std::uint8_t> running_late = drawn_after(watched, LATE_MS);
    CHECK(running_early != running_late);
    static_cast<void>(watched.steps_in(FrameClock::FRAME_MS));

    watched.press(Key::S);
    const std::vector<std::uint8_t> paused_early = drawn_after(watched, EARLY_MS);
    const std::vector<std::uint8_t> paused_late = drawn_after(watched, LATE_MS);
    CHECK(paused_early == paused_late);
}

TEST_CASE("Space plays a recording to its end fast, more than a step a frame", "[game]") {
    constexpr std::uint64_t SECOND_MS = 1000;
    // Far more frames than the recording has steps.
    constexpr std::size_t MOST_FRAMES = 100'000;

    // The short recording: Space plays all of what is left of it.
    Watched watched;
    watched.match = Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame", watched.game.folder().root(),
                                wh::testing::folder_builtin_schemes(watched.game.folder().root()), watched.bindings)
                        .value();
    watched.match.advance(0, watched.devices);
    static_cast<void>(watched.steps_in(SECOND_MS));
    const std::size_t before = watched.match.steps();
    watched.press(wh::controls::Key::SPACE);
    std::size_t frames = 1;
    for (; frames < MOST_FRAMES && !watched.match.end(); ++frames) {
        static_cast<void>(watched.steps_in(FrameClock::FRAME_MS));
    }

    REQUIRE(watched.match.end().has_value());
    CHECK(frames < watched.match.steps() - before);
}

namespace {

// The displayed frames until the recording has taken `steps` steps since it
// started, at most `most`.
std::size_t frames_to(Watched& watched, std::size_t steps, std::size_t most) {
    std::size_t frames = 0;
    for (; frames < most && watched.match.steps() < steps; ++frames) {
        static_cast<void>(watched.steps_in(FrameClock::FRAME_MS));
    }

    return frames;
}

}  // namespace

TEST_CASE("R plays a recording again from its start, fast to the frame M marked, and at its speed after", "[game]") {
    using wh::controls::Key;
    constexpr std::uint64_t PLAYED_MS = 2000;
    constexpr std::uint64_t SECOND_MS = 1000;
    constexpr std::size_t FRAMES_A_SECOND = 50;

    Watched watched;
    watched.match.advance(0, watched.devices);
    static_cast<void>(watched.steps_in(PLAYED_MS));
    watched.press(Key::M);
    const std::size_t marked = watched.match.steps();
    watched.press(Key::R);
    // From its start: the recording took no more than its first frame's.
    CHECK(watched.match.steps() < marked);
    CHECK_FALSE(watched.match.end());

    const std::size_t frames = frames_to(watched, marked, marked);
    CHECK(watched.match.steps() >= marked);
    CHECK(frames < marked / 2);
    CHECK(watched.steps_in(SECOND_MS) == FRAMES_A_SECOND);

    // Shift and R: the mark is cleared, and it plays from its start at its
    // speed, not fast to the mark it is now before.
    watched.press(Key::R, Key::LEFT_SHIFT);
    CHECK(watched.match.steps() == 1);
    CHECK(watched.steps_in(SECOND_MS) == FRAMES_A_SECOND);
}

TEST_CASE("a recording paused and played again stays paused, at its start", "[game]") {
    using wh::controls::Key;
    constexpr std::uint64_t SECOND_MS = 1000;

    Watched watched;
    watched.match.advance(0, watched.devices);
    static_cast<void>(watched.steps_in(SECOND_MS));
    watched.press(Key::S);
    watched.press(Key::R);
    CHECK(watched.match.steps() == 0);
    CHECK(watched.steps_in(SECOND_MS) == 0);
    watched.press(Key::S);
    CHECK(watched.match.steps() == 1);
}

namespace {

// `key` pressed for a frame of none of the app's time, in which a recording
// takes no step at its speed and one when it plays fast.
void press_at_once(Watched& watched, wh::controls::Key key) {
    watched.devices.apply(wh::controls::KeyEvent{.key = key, .down = true});
    watched.match.advance(watched.now, watched.devices);
    watched.devices.apply(wh::controls::KeyEvent{.key = key, .down = false});
}

}  // namespace

TEST_CASE("R after Space plays the recording again fast to its end", "[game]") {
    using wh::controls::Key;
    constexpr std::uint64_t SECOND_MS = 1000;

    Watched watched;
    watched.match.advance(0, watched.devices);
    static_cast<void>(watched.steps_in(SECOND_MS));
    press_at_once(watched, Key::SPACE);
    press_at_once(watched, Key::R);
    // From its start, and fast: a step in a frame of no time.
    CHECK(watched.match.steps() == 1);
    watched.match.advance(watched.now, watched.devices);
    CHECK(watched.match.steps() == 2);
}

TEST_CASE("a recording played fast is silent", "[game]") {
    constexpr std::size_t FAST_STEPS = 500;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_match_sounds(game.folder().root());
    Match match =
        Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-long.WAgame", game.folder().root(),
                    wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings())
            .value();
    Devices devices;
    devices.apply(wh::controls::KeyEvent{.key = wh::controls::Key::SPACE, .down = true});
    std::size_t heard = 0;
    for (std::size_t step = 0; step < FAST_STEPS && !match.end(); ++step) {
        // A frame of no time: one fast step.
        match.advance(0, devices);
        devices.apply(wh::controls::KeyEvent{.key = wh::controls::Key::SPACE, .down = false});
        const std::shared_ptr<wh::sound::MatchSound> sound = match.sound();
        REQUIRE(sound != nullptr);
        std::array<std::int16_t, VALUES_A_FRAME> frames{};
        sound->mix_into(frames);
        heard += static_cast<std::size_t>(std::ranges::count_if(frames, [](std::int16_t value) { return value != 0; }));
    }

    CHECK(match.steps() == FAST_STEPS);
    CHECK(heard == 0);
}

TEST_CASE("a recording played fast to the frame M marked is silent until the mark, and heard after it", "[game]") {
    using wh::controls::Key;
    // Marked past the recording's sounds at its steps 150 and 1365, before
    // the next ones, from its step 1401.
    constexpr std::uint64_t PLAYED_MS = 27'600;
    constexpr std::uint64_t AFTER_MS = 2000;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_match_sounds(game.folder().root());
    Watched watched{.match = Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-long.WAgame", game.folder().root(),
                                         wh::testing::folder_builtin_schemes(game.folder().root()),
                                         wh::controls::default_bindings())
                                 .value()};
    watched.match.advance(0, watched.devices);
    static_cast<void>(watched.steps_in(PLAYED_MS));
    watched.press(Key::M);
    const std::size_t marked = watched.match.steps();
    const std::shared_ptr<wh::sound::MatchSound> sound = watched.match.sound();
    REQUIRE(sound != nullptr);
    // What played before R has played out.
    std::vector<std::int16_t> before(2 * wh::test::MATCH_SOUND_FRAMES);
    sound->mix_into(before);

    // The frames mixed after a displayed frame, how many heard.
    const auto heard = [&sound]() {
        std::array<std::int16_t, VALUES_A_FRAME> frames{};
        sound->mix_into(frames);
        return static_cast<std::size_t>(std::ranges::count_if(frames, [](std::int16_t value) { return value != 0; }));
    };
    const auto heard_in = [&watched, &heard]() {
        watched.now += FrameClock::FRAME_MS;
        watched.match.advance(watched.now, watched.devices);
        return heard();
    };
    // R's own frame plays fast already.
    watched.press(Key::R);
    std::size_t heard_fast = heard();
    for (std::size_t frame = 0; frame < marked && watched.match.steps() < marked; ++frame) {
        heard_fast += heard_in();
    }

    REQUIRE(watched.match.steps() >= marked);
    CHECK(heard_fast == 0);
    std::size_t heard_after = 0;
    for (std::uint64_t played = 0; played < AFTER_MS; played += FrameClock::FRAME_MS) {
        heard_after += heard_in();
    }

    CHECK(heard_after > 0);
}

TEST_CASE("the music hears a turn start among the fast frames to the frame M marked", "[game]") {
    using wh::controls::Key;
    // As in the case above: past the recording's turns that start early on.
    constexpr std::uint64_t PLAYED_MS = 27'600;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_match_music(game.folder().root());
    Watched watched{.match = Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-long.WAgame", game.folder().root(),
                                         wh::testing::folder_builtin_schemes(game.folder().root()),
                                         wh::controls::default_bindings())
                                 .value()};
    REQUIRE(watched.match.show(PlayedHere::WIDTH, PlayedHere::HEIGHT, {}));
    watched.match.advance(0, watched.devices);
    static_cast<void>(watched.steps_in(PLAYED_MS));
    watched.press(Key::M);
    const std::size_t marked = watched.match.steps();
    const std::shared_ptr<wh::sound::MatchSound> sound = watched.match.sound();
    REQUIRE(sound != nullptr);
    // The track playing has played out: only a turn's start plays the next.
    std::vector<std::int16_t> played(4 * wh::test::MATCH_SOUND_FRAMES);
    sound->mix_into(played);
    std::array<std::int16_t, VALUES_A_FRAME> after{};
    sound->mix_into(after);
    REQUIRE(std::ranges::all_of(after, [](std::int16_t value) { return value == 0; }));

    watched.press(Key::R);
    static_cast<void>(frames_to(watched, marked, marked));
    REQUIRE(watched.match.steps() == marked);
    sound->mix_into(after);
    CHECK(std::ranges::any_of(after, [](std::int16_t value) { return value != 0; }));
}

TEST_CASE("a recording that ends among its fast frames stops its sound, as one at its speed does", "[game]") {
    // Far more frames than the recording has steps.
    constexpr std::size_t MOST_FRAMES = 100'000;

    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_match_sounds(game.folder().root());
    wh::test::write_match_music(game.folder().root());
    Watched watched{.match = Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame", game.folder().root(),
                                         wh::testing::folder_builtin_schemes(game.folder().root()),
                                         wh::controls::default_bindings())
                                 .value()};
    watched.match.advance(0, watched.devices);
    const std::shared_ptr<wh::sound::MatchSound> sound = watched.match.sound();
    REQUIRE(sound != nullptr);
    watched.press(wh::controls::Key::SPACE);
    for (std::size_t frames = 0; frames < MOST_FRAMES && !watched.match.end(); ++frames) {
        static_cast<void>(watched.steps_in(FrameClock::FRAME_MS));
    }

    REQUIRE(watched.match.end().has_value());
    CHECK(watched.match.sound() == nullptr);
    // Stopped, its music too, not only faded out with the round.
    sound->set_fade(0);
    std::array<std::int16_t, VALUES_A_FRAME> frames{};
    sound->mix_into(frames);
    CHECK(std::ranges::all_of(frames, [](std::int16_t value) { return value == 0; }));
}

namespace {

// While the recording's first worms drop in.
constexpr std::uint64_t DROPPING_MS = 200;

// A recording shown on the CPU, played until its first worms drop in, then
// the frame `key` is pressed in, with `held` held through it.
struct ShownWatched : Watched {
    explicit ShownWatched(std::uint64_t played_ms = DROPPING_MS) {
        match.set_backend(wh::game::DrawBackend::CPU);
        REQUIRE(match.show(PlayedHere::WIDTH, PlayedHere::HEIGHT, {}));
        match.advance(0, devices);
        static_cast<void>(steps_in(played_ms));
    }

    [[nodiscard]] std::vector<std::uint8_t> picture() {
        const auto frame = match.frame();
        const std::span<const std::uint8_t> pixels = wh::game::testing::pixels_of(frame.drawn).pixels();
        return {pixels.begin(), pixels.end()};
    }
};

// The picture at the frame M marked, once the recording plays again with R
// `past_ms` of a frame later, fast to the mark.
std::vector<std::uint8_t> at_mark(std::uint64_t past_ms) {
    using wh::controls::Key;
    ShownWatched watched;
    watched.press(Key::M);
    const std::size_t marked = watched.match.steps();
    watched.now += past_ms;
    watched.match.advance(watched.now, watched.devices);
    watched.press(Key::R);
    static_cast<void>(frames_to(watched, marked, marked));
    REQUIRE(watched.match.steps() == marked);
    return watched.picture();
}

// The picture a while after R, `key` pressed (with `held`) before it.
std::vector<std::uint8_t> restarted_after(std::optional<wh::controls::Key> key,
                                          std::optional<wh::controls::Key> held = std::nullopt) {
    // Long enough for the energy bars to slide all the way in.
    constexpr std::uint64_t AFTER_MS = 2000;
    ShownWatched watched;
    if (key) {
        watched.press(*key, held);
    }

    watched.press(wh::controls::Key::R);
    static_cast<void>(watched.steps_in(AFTER_MS));
    return watched.picture();
}

}  // namespace

TEST_CASE("a recording fast to the mark is drawn at the mark, with none of a frame left over", "[game]") {
    // Half a frame past one, as R is pressed.
    constexpr std::uint64_t HALF_FRAME_MS = 10;
    CHECK(at_mark(HALF_FRAME_MS) == at_mark(0));
}

TEST_CASE("R keeps the detail Insert set", "[game]") {
    CHECK(restarted_after(wh::controls::Key::INSERT) != restarted_after(std::nullopt));
}

TEST_CASE("R keeps the tags Delete set", "[game]") {
    CHECK(restarted_after(wh::controls::Key::DELETE_FORWARD) != restarted_after(std::nullopt));
}

TEST_CASE("R puts the energy bars Shift+Delete took off back", "[game]") {
    // Shift+Delete's bars go back to the match's own, sliding in again.
    using wh::controls::Key;
    CHECK(restarted_after(Key::DELETE_FORWARD, Key::LEFT_SHIFT) == restarted_after(std::nullopt));
}

TEST_CASE("R keeps the camera where this machine moved it, while it looks around freely", "[game]") {
    using wh::controls::MouseButton;
    using wh::controls::PointerButtonEvent;
    // Far enough for the camera to be somewhere else.
    constexpr std::int32_t DRAGGED = 300;
    constexpr std::uint64_t AFTER_MS = 200;

    const auto dragged = [](std::int32_t dx) {
        ShownWatched watched;
        // The left button held drags the camera around, freely.
        watched.devices.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = true});
        watched.devices.apply(wh::controls::PointerMotion{.dx = dx, .dy = 0});
        static_cast<void>(watched.steps_in(FrameClock::FRAME_MS));
        watched.press(wh::controls::Key::R);
        static_cast<void>(watched.steps_in(AFTER_MS));
        return watched.picture();
    };
    CHECK(dragged(DRAGGED) != dragged(0));
}

TEST_CASE("R keeps the pictures' sizes", "[game]") {
    constexpr std::int32_t WIDER = 800;
    constexpr std::int32_t TALLER = 600;

    Watched watched;
    REQUIRE(watched.match.show(PlayedHere::WIDTH, PlayedHere::HEIGHT, {}));
    watched.match.advance(0, watched.devices);
    watched.match.resize({.world = {.width = WIDER, .height = TALLER}, .hud = std::nullopt});
    watched.press(wh::controls::Key::R);
    const wh::game::MatchFrame frame = watched.match.frame();
    const auto* fill = std::get_if<wh::renderer::gpu::Fill>(&wh::game::testing::ops_of(frame.drawn).ops.front());
    REQUIRE(fill != nullptr);
    CHECK(fill->area.right == WIDER);
    CHECK(fill->area.bottom == TALLER);
}

TEST_CASE("R puts the camera back where an earlier R kept it, once this machine stops looking around", "[game]") {
    using wh::controls::MouseButton;
    using wh::controls::PointerButtonEvent;
    constexpr std::int32_t DRAGGED = 300;

    const auto dragged = [](std::int32_t dx) {
        ShownWatched watched;
        watched.devices.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = true});
        watched.devices.apply(wh::controls::PointerMotion{.dx = dx, .dy = 0});
        static_cast<void>(watched.steps_in(FrameClock::FRAME_MS));
        watched.press(wh::controls::Key::R);
        // Let go: the camera no longer looks around freely, and the next R
        // puts it back where the first kept it.
        watched.devices.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = false});
        static_cast<void>(watched.steps_in(FrameClock::FRAME_MS));
        press_at_once(watched, wh::controls::Key::R);
        return watched.picture();
    };
    CHECK(dragged(DRAGGED) != dragged(0));
}

namespace {

// A picture's bytes, folded (FNV-1a), to keep many frames' pictures.
std::uint64_t folded(const std::vector<std::uint8_t>& bytes) {
    constexpr std::uint64_t BASIS = 14'695'981'039'346'656'037ULL;
    constexpr std::uint64_t PRIME = 1'099'511'628'211ULL;
    std::uint64_t value = BASIS;
    for (const std::uint8_t byte : bytes) {
        value = (value ^ byte) * PRIME;
    }

    return value;
}

}  // namespace

TEST_CASE("R plays a recording again drawn as it was the first time", "[game]") {
    // Ten seconds of the recording, every fifth frame drawn. R makes the
    // HUD's text pictures and the world's display again, so each is drawn as
    // it was.
    constexpr std::size_t PICTURES = 100;
    constexpr std::uint64_t BETWEEN_MS = 5 * FrameClock::FRAME_MS;

    ShownWatched watched(0);
    const auto pictures = [&watched] {
        std::vector<std::uint64_t> folds;
        while (folds.size() < PICTURES) {
            static_cast<void>(watched.steps_in(BETWEEN_MS));
            folds.push_back(folded(watched.picture()));
        }

        return folds;
    };
    const std::vector<std::uint64_t> first = pictures();
    press_at_once(watched, wh::controls::Key::R);
    REQUIRE(watched.match.steps() == 0);
    CHECK(pictures() == first);
}

namespace {

// A recording played for a second, with only the first explosion's sound,
// long enough to be heard through the test.
struct HeardWatched : Watched {
    static constexpr std::size_t LONG_FRAMES = 4 * static_cast<std::size_t>(wh::sound::SOUND_RATE);
    static constexpr std::uint64_t SECOND_MS = 1000;

    HeardWatched() {
        wh::test::write_match_sound(game.folder().root(), wh::ids::EffectSample::EXPLOSION1, LONG_FRAMES);
        match = loaded(game, bindings);
        match.advance(0, devices);
        static_cast<void>(steps_in(SECOND_MS));
    }

    // Whether the next frame mixed is heard.
    [[nodiscard]] bool heard() const {
        const std::shared_ptr<wh::sound::MatchSound> sound = match.sound();
        REQUIRE(sound != nullptr);
        std::array<std::int16_t, 2> frame{};
        sound->mix_into(frame);
        return frame != std::array<std::int16_t, 2>{};
    }
};

}  // namespace

TEST_CASE("R stops the sounds of the recording's objects", "[game]") {
    HeardWatched watched;
    const std::shared_ptr<wh::sound::MatchSound> sound = watched.match.sound();
    REQUIRE(sound != nullptr);
    // A loop the manager keeps in one of its fields, as it keeps the water's
    // gurgle.
    constexpr std::uint8_t KEPT_FIELD = 1;
    const auto state = std::make_unique<wh::sim::MatchState>();
    state->data.frame.frame = 1;
    state->objects.add_root(wh::sim::Manager{});
    sound->frame(*state, {});
    sound->on_event(wh::sim::SoundStarted{.sound = wh::ids::EffectSample::EXPLOSION1,
                                          .loop = true,
                                          .slot = {.owner = state->objects.root(), .field = KEPT_FIELD}});
    sound->end_step(*state);
    REQUIRE(watched.heard());
    press_at_once(watched, wh::controls::Key::R);
    CHECK_FALSE(watched.heard());
}

TEST_CASE("R stops the sounds no object keeps", "[game]") {
    HeardWatched watched;
    const std::shared_ptr<wh::sound::MatchSound> sound = watched.match.sound();
    REQUIRE(sound != nullptr);
    sound->play_one_shot({.effect = wh::ids::EffectSample::EXPLOSION1});
    REQUIRE(watched.heard());
    press_at_once(watched, wh::controls::Key::R);
    CHECK_FALSE(watched.heard());
}

TEST_CASE("a match WA recorded offline plays on WA.exe's engine timing to where it ends", "[game]") {
    const auto bytes = recording();
    if (!bytes) {
        SKIP("no installed game in " WA_GAME_DIR);
    }

    const TempFolder temp("wh-app-game-match");
    auto match = Match::load(write(temp, "match.WAgame", bytes.value()), WA_GAME_DIR,
                             wh::testing::installed_builtin_schemes(), wh::controls::default_bindings())
                     .value();
    CHECK_FALSE(match.end());
    CHECK(match.steps() == 0);

    const std::optional<std::uint64_t> ended = play_to_end(match);
    REQUIRE(ended);
    CHECK(match.end() == RECORDING_END);
    CHECK(match.steps() == RECORDING_STEPS);

    // An ended match takes no step more.
    const std::size_t steps = match.steps();
    Devices devices;
    match.advance(ended.value() + BIG_STEP_MS, devices);
    CHECK(match.steps() == steps);
}

TEST_CASE("a recording cut short plays on after it, then ends", "[game]") {
    const auto bytes = recording();
    if (!bytes) {
        SKIP("no installed game in " WA_GAME_DIR);
    }

    const TempFolder temp("wh-app-game-match");
    const auto cut = changed(temp, bytes.value(), [](wagame::File& file) {
        const auto header = wagame::parse_header(file).value();
        const auto stream = wagame::replay_stream(file, header.prefix);
        auto commands = wagame::decode_body(file.body, stream).value();
        commands.resize(CUT_COMMANDS);
        file.body = wagame::encode_body(commands, stream).value();
    });
    auto match =
        Match::load(cut, WA_GAME_DIR, wh::testing::installed_builtin_schemes(), wh::controls::default_bindings())
            .value();

    REQUIRE(play_to_end(match));
    CHECK(match.end() == MatchEnd::RECORDING_ENDED);
    CHECK(match.steps() == CUT_STEPS);
}

TEST_CASE("the match's steps wait for the engine timing's 20 ms", "[game]") {
    const auto bytes = recording();
    if (!bytes) {
        SKIP("no installed game in " WA_GAME_DIR);
    }

    const TempFolder temp("wh-app-game-match");
    auto match = Match::load(write(temp, "match.WAgame", bytes.value()), WA_GAME_DIR,
                             wh::testing::installed_builtin_schemes(), wh::controls::default_bindings())
                     .value();
    Devices devices;
    match.advance(0, devices);
    match.advance(FrameClock::FRAME_MS - 1, devices);
    CHECK(match.steps() == 0);
    match.advance(FrameClock::FRAME_MS, devices);
    CHECK(match.steps() == 1);
}

TEST_CASE("a file that doesn't open or isn't a .WAgame is no match", "[game]") {
    const TempFolder temp("wh-app-game-match");
    CHECK(Match::load(temp.root() / "missing.WAgame", temp.root(), wh::assets::test::made_builtin_schemes(),
                      wh::controls::default_bindings())
              .error() == "the file doesn't open");

    const auto text = write(temp, "text.WAgame", {'n', 'o', 't', ' ', 'W', 'A'});
    CHECK(Match::load(text, temp.root(), wh::assets::test::made_builtin_schemes(), wh::controls::default_bindings())
              .error()
              .starts_with("not a .WAgame file"));
}

TEST_CASE("a recording older than logic version 33 is no match", "[game]") {
    constexpr std::int32_t OLD_LOGIC = 32;

    const TempFolder temp("wh-app-game-match");
    auto file =
        wagame::parse(wh::sim::testing::file_bytes(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame")).value();
    auto header = wagame::parse_header(file).value();
    header.prefix.logic_version = OLD_LOGIC;
    file.header = wagame::write_header(header).value();
    const auto old = write(temp, "old.WAgame", wagame::write(file));
    CHECK(Match::load(old, temp.root(), wh::assets::test::made_builtin_schemes(), wh::controls::default_bindings())
              .error() == "it's from an older WA (logic version 32), which isn't supported");
}

TEST_CASE("a recording whose header, map, game or commands can't be played is no match", "[game]") {
    const auto bytes = recording();
    if (!bytes) {
        SKIP("no installed game in " WA_GAME_DIR);
    }

    const TempFolder temp("wh-app-game-match");
    // Cut by erase, not resize: GCC's array-bounds pass misreads a shrinking
    // resize of bytes as a write past them.
    const auto header = changed(
        temp, bytes.value(), [](wagame::File& file) { file.header.erase(file.header.begin() + 1, file.header.end()); });
    CHECK(Match::load(header, WA_GAME_DIR, wh::testing::installed_builtin_schemes(), wh::controls::default_bindings())
              .error()
              .starts_with("its header doesn't read"));

    // A seeded map's descriptor without its seed: kind -1 alone.
    const auto seedless =
        changed(temp, bytes.value(), [](wagame::File& file) { file.map_descriptor = {0xFF, 0xFF, 0xFF, 0xFF}; });
    CHECK(Match::load(seedless, WA_GAME_DIR, wh::testing::installed_builtin_schemes(), wh::controls::default_bindings())
              .error()
              .starts_with("its map can't be played"));

    // A map from the map library by number: kind -3, a seed and the number.
    const auto map = changed(temp, bytes.value(), [](wagame::File& file) {
        file.map_descriptor = {0xFD, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 1, 0, 0, 0};
    });
    CHECK(Match::load(map, WA_GAME_DIR, wh::testing::installed_builtin_schemes(), wh::controls::default_bindings())
              .error()
              .starts_with("its map can't be played"));

    const auto recorded = write(temp, "match.WAgame", bytes.value());
    CHECK(Match::load(recorded, temp.root(), wh::assets::test::made_builtin_schemes(), wh::controls::default_bindings())
              .error()
              .starts_with("its match doesn't set up"));

    const auto commands = changed(temp, bytes.value(), [](wagame::File& file) { file.body = {0xFF, 0xFF, 0xFF}; });
    CHECK(Match::load(commands, WA_GAME_DIR, wh::testing::installed_builtin_schemes(), wh::controls::default_bindings())
              .error()
              .starts_with("its commands don't decode"));
}
