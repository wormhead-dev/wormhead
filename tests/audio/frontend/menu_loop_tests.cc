// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::frontend::MenuLoop: the menu's music on a sink.
#include <wh/assets/sound/sound_tables.hh>
#include <wh/audio/frontend/menu_loop.hh>
#include <wh/audio/frontend/previews.hh>
#include <wh/audio/mixer/levels.hh>

#include <support/recording_sink.hh>

#include <catch2/catch_test_macros.hpp>

#include <format>
#include <string>
#include <vector>

using wh::audio::frontend::frontend_level;
using wh::audio::frontend::MenuLoop;
using Log = std::vector<std::string>;

namespace {

constexpr wh::audio::SampleId SAMPLE = 7;
constexpr std::uint32_t RATE = 11025;

std::string started(wh::audio::VoiceId voice, std::int32_t level) {
    return std::format("start {} sample={} loop=1 rate={} level={} pan=0", voice, SAMPLE, RATE, level);
}

}  // namespace

TEST_CASE("the menu's music is the front end's 25th sample, never heard in the background", "[menu_loop]") {
    const auto files = wh::assets::frontend_sample_files();
    REQUIRE(files.size() > wh::audio::frontend::MENU_LOOP_ENTRY);
    const auto& entry = files[wh::audio::frontend::MENU_LOOP_ENTRY];
    CHECK(entry.path == "fesfx\\menu-loop.wav");
    CHECK(entry.focus == -1);
}

TEST_CASE("the music plays looped from its start, at the effects volume's level", "[menu_loop]") {
    wh::audio::test::RecordingSink sink;
    MenuLoop music(sink, SAMPLE, RATE);
    CHECK_FALSE(music.playing());

    music.play(50);
    CHECK(music.playing());
    CHECK(sink.take() == Log{started(1, frontend_level(50))});

    // Played again, it starts over.
    music.play(100);
    CHECK(sink.take() == Log{"stop 1", started(2, 0)});
}

TEST_CASE("a stopped music is gone until it plays again", "[menu_loop]") {
    wh::audio::test::RecordingSink sink;
    MenuLoop music(sink, SAMPLE, RATE);
    music.stop();
    CHECK(sink.log.empty());

    music.play(100);
    music.stop();
    CHECK_FALSE(music.playing());
    music.stop();
    CHECK(sink.take() == Log{started(1, 0), "stop 1"});
}

TEST_CASE("the volume changes the music at once, and the next play", "[menu_loop]") {
    wh::audio::test::RecordingSink sink;
    MenuLoop music(sink, SAMPLE, RATE);
    // Nothing plays: kept for the next play.
    music.set_volume(50);
    CHECK(sink.log.empty());

    music.play(50);
    music.set_volume(0);
    CHECK(sink.take() == Log{started(1, frontend_level(50)), "level 1 -10000"});
}

TEST_CASE("in the background the music is silent, and heard again in front", "[menu_loop]") {
    wh::audio::test::RecordingSink sink;
    MenuLoop music(sink, SAMPLE, RATE);
    music.play(50);
    static_cast<void>(sink.take());

    music.set_focused(false);
    // Already in the background: nothing more.
    music.set_focused(false);
    CHECK(sink.take() == Log{std::format("level 1 {}", wh::audio::SILENT_MILLIBELS)});

    // A volume changed meanwhile is heard once in front.
    music.set_volume(100);
    CHECK(sink.take() == Log{std::format("level 1 {}", wh::audio::SILENT_MILLIBELS)});
    music.set_focused(true);
    CHECK(sink.take() == Log{"level 1 0"});

    // Started in the background, it starts silent.
    music.set_focused(false);
    music.play(100);
    CHECK(sink.take().back() == started(2, wh::audio::SILENT_MILLIBELS));
    music.stop();
    static_cast<void>(sink.take());
    music.set_focused(true);
    CHECK(sink.log.empty());
}
