// SPDX-License-Identifier: GPL-3.0-or-later
// wh::game::MatchLoading: a match loading on its own thread, its steps
// published on the app's as WA.exe's loading screen publishes them, each
// one's tick heard on the match's sound once that is loaded.
#include <wh/assets/sound/sound_tables.hh>
#include <wh/assets/sound/speech_banks.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_loading.hh>
#include <wh/ids/sound_ids.hh>
#include <wh/sound/match_sound.hh>

#include <support/installed_schemes.hh>
#include <support/match_sound_files.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>
#include <support/waiting.hh>
#include <support/wave_files.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using wh::game::Match;
using wh::game::MatchLoading;
using wh::game::MatchLoadSteps;
using wh::sound::MatchSound;

namespace {

constexpr std::int32_t WIDTH = 640;
constexpr std::int32_t HEIGHT = 480;
// Ten steps, each 10%: every one publishes.
constexpr std::int32_t TOTAL = 10;
// Steps published as soon as they are made, or none faster than a whole
// loading in a second.
constexpr std::uint64_t UNPACED = 0;
constexpr std::uint64_t FILL_MS = 1000;
constexpr std::uint32_t RATE = 44100;
constexpr std::size_t TICK_FRAMES = 4410;
constexpr std::int16_t TICK_LEVEL = 8000;
const wh::assets::SpeechBankPlace ENGLISH{.base = "Data\\user\\speech", .bank = "English"};

// A match's sound with the loading screen's tick.
std::shared_ptr<MatchSound> ticking_sound(const wh::audio::test::Folder& folder) {
    auto sound = MatchSound::load(folder.source(), {}, ENGLISH, RATE);
    REQUIRE(sound.has_value());
    return *sound;
}

wh::audio::test::Folder tick_folder() {
    wh::audio::test::Folder folder;
    const std::vector<std::int16_t> frames(TICK_FRAMES, TICK_LEVEL);
    folder.add(
        wh::assets::effect_path(wh::ids::EffectSample::LOADING_TICK).value(),
        wh::audio::test::wave({.channels = 1, .rate = RATE, .bits = 16, .data = wh::audio::test::samples16(frames)}));
    return folder;
}

bool heard(MatchSound& sound) {
    std::array<std::int16_t, 2> frame{};
    sound.mix_into(frame);
    return frame[0] != 0;
}

// The loading followed in front until it publishes `phase`: whether it did
// in time.
bool follows_to(MatchLoading& loading, std::int32_t phase) {
    return wh::test::until([&loading, phase] { return loading.follow(true, 0) == phase; });
}

bool ends(const MatchLoading& loading) {
    return wh::test::until([&loading] { return loading.done(); });
}

constexpr std::int32_t phase_of(std::int32_t steps) { return (steps << 16) / TOTAL; }

// A loading set up to TOTAL that makes `before` steps, waits for `go_on`, and
// makes the rest.
MatchLoading::SetUp held_steps(std::int32_t before, const std::shared_future<void>& go_on) {
    return [before, go_on](const MatchLoadSteps& steps) -> std::expected<Match, std::string> {
        steps.set_up(TOTAL);
        for (std::int32_t step = 0; step < before; ++step) {
            steps.step();
        }

        go_on.wait();
        for (std::int32_t step = before; step < TOTAL; ++step) {
            steps.step();
        }

        return std::unexpected("the test stops it");
    };
}

}  // namespace

TEST_CASE("a loading that fails before its match is set up shows no step, and says why", "[game]") {
    MatchLoading loading(
        [](const MatchLoadSteps& /*steps*/) -> std::expected<Match, std::string> {
            return std::unexpected("the map doesn't read");
        },
        WIDTH, UNPACED);
    REQUIRE(ends(loading));
    CHECK_FALSE(loading.set_up());
    CHECK_FALSE(loading.follow(true, 0));
    CHECK(loading.sound() == nullptr);
    const auto taken = loading.take();
    REQUIRE_FALSE(taken);
    CHECK(taken.error() == "the map doesn't read");
}

TEST_CASE("a loading's steps are published on the app's thread, each tick heard, the icon's phase only in front",
          "[game]") {
    const wh::audio::test::Folder folder = tick_folder();
    const std::shared_ptr<MatchSound> sound = ticking_sound(folder);
    std::promise<void> more;
    const std::shared_future<void> go_on = more.get_future().share();
    MatchLoading loading(
        [&sound, go_on](const MatchLoadSteps& steps) -> std::expected<Match, std::string> {
            steps.set_up(TOTAL);
            steps.heard(sound);
            for (int step = 0; step < 3; ++step) {
                steps.step();
            }

            go_on.wait();
            for (int step = 0; step < 2; ++step) {
                steps.step();
            }

            return std::unexpected("the test stops it");
        },
        WIDTH, UNPACED);

    REQUIRE(follows_to(loading, phase_of(3)));
    CHECK(loading.set_up());
    CHECK(loading.sound() == sound);
    CHECK(heard(*sound));
    CHECK_FALSE(loading.done());
    // Nothing more made, nothing more published.
    CHECK_FALSE(loading.follow(true, 0));

    // In the background its steps publish, and their ticks play, but the
    // icon stays.
    more.set_value();
    REQUIRE(ends(loading));
    sound->end();
    REQUIRE_FALSE(heard(*sound));
    CHECK_FALSE(loading.follow(false, 0));
    CHECK(heard(*sound));
    CHECK_FALSE(loading.take());
}

TEST_CASE("the ticks published before the match's sound is loaded are heard once it is", "[game]") {
    const wh::audio::test::Folder folder = tick_folder();
    const std::shared_ptr<MatchSound> sound = ticking_sound(folder);
    std::promise<void> more;
    const std::shared_future<void> go_on = more.get_future().share();
    MatchLoading loading(
        [&sound, go_on](const MatchLoadSteps& steps) -> std::expected<Match, std::string> {
            steps.set_up(TOTAL);
            steps.step();
            steps.step();
            go_on.wait();
            steps.heard(sound);
            return std::unexpected("the test stops it");
        },
        WIDTH, UNPACED);

    REQUIRE(follows_to(loading, phase_of(2)));
    CHECK(loading.sound() == nullptr);
    CHECK_FALSE(heard(*sound));

    more.set_value();
    REQUIRE(ends(loading));
    CHECK_FALSE(loading.follow(true, 0));
    CHECK(heard(*sound));
}

TEST_CASE("ticks no sound is loaded for by the loading's end are never heard", "[game]") {
    const wh::audio::test::Folder folder = tick_folder();
    const std::shared_ptr<MatchSound> sound = ticking_sound(folder);
    MatchLoading loading(
        [](const MatchLoadSteps& steps) -> std::expected<Match, std::string> {
            steps.set_up(TOTAL);
            steps.step();
            return std::unexpected("the test stops it");
        },
        WIDTH, UNPACED);
    REQUIRE(ends(loading));
    CHECK(loading.follow(true, 0) == phase_of(1));
    CHECK_FALSE(loading.follow(true, 0));
    CHECK(loading.sound() == nullptr);
}

TEST_CASE("a loading whose ticks are dropped publishes its steps silently, the ticks not heard yet too", "[game]") {
    const wh::audio::test::Folder folder = tick_folder();
    const std::shared_ptr<MatchSound> sound = ticking_sound(folder);
    std::promise<void> more;
    const std::shared_future<void> go_on = more.get_future().share();
    MatchLoading loading(
        [&sound, go_on](const MatchLoadSteps& steps) -> std::expected<Match, std::string> {
            steps.set_up(TOTAL);
            steps.step();
            steps.step();
            go_on.wait();
            steps.heard(sound);
            for (std::int32_t step = 2; step < TOTAL; ++step) {
                steps.step();
            }

            return std::unexpected("the test stops it");
        },
        WIDTH, UNPACED);

    // Two steps published before the sound is there, then dropped: neither
    // they nor the rest are heard, though every step is published.
    REQUIRE(follows_to(loading, phase_of(2)));
    loading.drop_ticks();
    more.set_value();
    REQUIRE(ends(loading));
    CHECK(loading.follow(true, 0) == phase_of(TOTAL));
    CHECK(loading.followed());
    CHECK(loading.sound() == sound);
    CHECK_FALSE(heard(*sound));
}

TEST_CASE("a recording loads behind its loading screen, its art too, tells no peers, and is shown with it", "[game]") {
    wh::match_setup::test::SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_match_sound(game.folder().root(), wh::ids::EffectSample::LOADING_TICK);
    const std::string folder = game.folder().root().string();
    MatchLoading loading(
        [folder](const MatchLoadSteps& steps) {
            return Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame", folder,
                               wh::testing::folder_builtin_schemes(folder), wh::controls::default_bindings(), steps);
        },
        WIDTH, UNPACED);
    REQUIRE(ends(loading));
    CHECK(loading.set_up());
    CHECK_FALSE(loading.tells_peers());
    const std::shared_ptr<MatchSound> sound = loading.sound();
    REQUIRE(sound != nullptr);
    // Its steps all published at once, the last one's phase shown.
    const std::optional<std::int32_t> phase = loading.follow(true, 0);
    CHECK(phase.value_or(0) > 0);
    CHECK(heard(*sound));

    auto match = loading.take();
    REQUIRE(match);
    CHECK(match->sound() == sound);
    REQUIRE(match->show(WIDTH, HEIGHT, {}));
}

TEST_CASE("a paced loading publishes its first step at once and the rest no sooner than their share of the fill time",
          "[game]") {
    std::promise<void> more;
    more.set_value();
    MatchLoading loading(held_steps(TOTAL, more.get_future().share()), WIDTH, FILL_MS);
    REQUIRE(ends(loading));
    CHECK_FALSE(loading.followed());

    constexpr std::uint64_t START_MS = 5000;
    CHECK(loading.follow(true, START_MS) == phase_of(1));
    CHECK_FALSE(loading.follow(true, START_MS));
    CHECK_FALSE(loading.followed());
    // 450 ms is four tenths of the fill and a part: four steps more.
    CHECK(loading.follow(true, START_MS + 450) == phase_of(5));
    CHECK_FALSE(loading.followed());
    // A clock read before the last one adds nothing.
    CHECK_FALSE(loading.follow(true, START_MS));
    CHECK(loading.follow(true, START_MS + FILL_MS) == phase_of(TOTAL));
    CHECK(loading.followed());
    CHECK_FALSE(loading.take());
}

TEST_CASE("the time a paced loading screen waits for its loading doesn't count toward its pace", "[game]") {
    std::promise<void> more;
    MatchLoading loading(held_steps(1, more.get_future().share()), WIDTH, FILL_MS);
    REQUIRE(follows_to(loading, phase_of(1)));
    CHECK(loading.followed());

    // Long past the fill time, the rest made at once: they start at the pace
    // from there, not all together.
    constexpr std::uint64_t LATER_MS = 10'000;
    CHECK_FALSE(loading.follow(true, LATER_MS));
    more.set_value();
    REQUIRE(ends(loading));
    CHECK_FALSE(loading.follow(true, LATER_MS));
    CHECK_FALSE(loading.followed());
    CHECK(loading.follow(true, LATER_MS + 100) == phase_of(2));
    CHECK(loading.follow(true, LATER_MS + FILL_MS) == phase_of(TOTAL));
    CHECK(loading.followed());
}

TEST_CASE("a loading that fails before its set-up has nothing to follow", "[game]") {
    MatchLoading loading(
        [](const MatchLoadSteps& /*steps*/) -> std::expected<Match, std::string> {
            return std::unexpected("the map doesn't read");
        },
        WIDTH, FILL_MS);
    REQUIRE(ends(loading));
    CHECK(loading.followed());
}
