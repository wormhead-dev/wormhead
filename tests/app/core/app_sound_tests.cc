// SPDX-License-Identifier: GPL-3.0-or-later
#include <app_sound.hh>

#include <wh/assets/sound/sound_tables.hh>
#include <wh/audio/frontend/button_sounds.hh>
#include <wh/audio/frontend/menu_loop.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/ids/sound.hh>
#include <wh/sdl/audio.hh>
#include <wh/sound/menu_sound.hh>
#include <wh/sound/sound_rate.hh>
#include <wh/sound/volume.hh>
#include <wh/ui/sound.hh>

#include <support/disk_audio.hh>
#include <support/dummy_audio.hh>
#include <support/match_sound_files.hh>
#include <support/menu_sound_files.hh>
#include <support/temp_folder.hh>
#include <support/wave_files.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

using wh::app::AppSound;
using wh::audio::frontend::ButtonSound;
using wh::sdl::audio_driver;
using wh::sound::SOUND_RATE;
using wh::test::AudioDriverHint;
using wh::test::button_level;
using wh::test::button_level_at;
using wh::test::DiskAudio;
using wh::test::exploded;
using wh::test::explosion_level_at;
using wh::test::Heard;
using wh::test::heard_in;
using wh::test::match_music_level_at;
using wh::test::MUSIC_LEVEL;
using wh::test::music_level_at;
using wh::test::with_music;
using wh::test::write_button_sounds;
using wh::test::write_frontend_sample;
using wh::test::write_match_music;
using wh::test::write_menu_music;
using wh::testing::TempFolder;
using wh::ui::Sound;

namespace {

using Levels = std::vector<std::int16_t>;

// SDL's disk driver writes what the app's sound plays to a file, which these
// tests read after the sound is gone. Each button's sound is at a level of
// its own (support/menu_sound_files.hh), so the file says which played.
constexpr const char* NO_DISK_DRIVER = "no disk audio driver";

// The level every frame of the explosion is at, and how long it plays: long
// enough to be heard all through a test.
constexpr std::int16_t EXPLOSION_LEVEL = 2000;
constexpr std::size_t EXPLOSION_FRAMES = std::size_t{2} * SOUND_RATE;

void write_explosion(const std::filesystem::path& game_folder) {
    const std::vector<std::int16_t> frames(EXPLOSION_FRAMES, EXPLOSION_LEVEL);
    const auto wav = wh::audio::test::wave(
        {.channels = 1, .rate = SOUND_RATE, .bits = 16, .data = wh::audio::test::samples16(frames)});
    REQUIRE(wh::filesystem::GameFolder(game_folder)
                .write(wh::assets::effect_path(wh::ids::EffectSample::EXPLOSION1).value(), wav));
}

}  // namespace

TEST_CASE("each sound the interface asks for plays its own file from the game's folder on the device", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    write_button_sounds(temp.root());
    for (const auto& [asked, played] :
         {std::pair(Sound::HOVER, ButtonSound::HOVER), std::pair(Sound::CLICK, ButtonSound::CLICK),
          std::pair(Sound::REFUSED, ButtonSound::REFUSED), std::pair(Sound::YES, ButtonSound::YES),
          std::pair(Sound::NO, ButtonSound::NO)}) {
        CAPTURE(asked);
        const std::filesystem::path device = temp.root() / ("device-" + std::to_string(std::to_underlying(asked)));
        bool opened = false;
        {
            const DiskAudio disk(device);
            AppSound sound(temp.root());
            opened = audio_driver() == "disk";
            sound.play(asked);
            disk.let_play();
        }

        if (!opened) {
            SKIP(NO_DISK_DRIVER);
        }

        const Heard heard = heard_in(device);
        CHECK(heard.centred);
        CHECK(heard.sounds == Levels{button_level(played)});
    }
}

TEST_CASE("with no game folder, or one without the sounds, the device is given silence", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path empty = temp.root() / "empty";
    std::filesystem::create_directories(empty);
    const std::filesystem::path device = temp.root() / "device";
    const bool has_folder = GENERATE(false, true);
    CAPTURE(has_folder);
    const std::filesystem::path folder = has_folder ? empty : std::filesystem::path{};
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(folder);
        opened = audio_driver() == "disk";
        for (const Sound asked : {Sound::HOVER, Sound::CLICK, Sound::REFUSED, Sound::YES, Sound::NO}) {
            sound.play(asked);
        }

        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    const Heard heard = heard_in(device);
    CHECK(heard.frames > 0);
    CHECK(heard.sounds.empty());
}

TEST_CASE("a new game folder gives the device its sounds, and one without them silence, while it plays", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path whole = temp.root() / "whole";
    const std::filesystem::path empty = temp.root() / "empty";
    write_button_sounds(whole);
    std::filesystem::create_directories(empty);
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(empty);
        opened = audio_driver() == "disk";
        sound.play(Sound::HOVER);
        disk.let_play();

        sound.load(whole);
        sound.play(Sound::CLICK);
        disk.let_play();

        sound.load(empty);
        sound.play(Sound::YES);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    CHECK(heard_in(device).sounds == Levels{button_level(ButtonSound::CLICK)});
}

TEST_CASE("the app's sound moved plays on, its music too", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    write_button_sounds(temp.root());
    write_menu_music(temp.root());
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(temp.root());
        opened = audio_driver() == "disk";
        sound.set_menu_shown(true);
        AppSound moved = std::move(sound);
        disk.let_play();

        moved.set_menu_shown(false);
        moved.play(Sound::YES);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    CHECK(heard_in(device).sounds == Levels{MUSIC_LEVEL, button_level(ButtonSound::YES)});
}

TEST_CASE("the menu's music plays while the menu shows, silent in the background, and stops as it goes", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    write_button_sounds(temp.root());
    write_menu_music(temp.root());
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(temp.root());
        opened = audio_driver() == "disk";
        disk.let_play();

        sound.set_menu_shown(true);
        disk.let_play();

        // In the background the buttons' sounds are still heard.
        sound.set_focused(false);
        disk.let_play();
        sound.play(Sound::HOVER);
        disk.let_play();

        sound.set_focused(true);
        disk.let_play();

        sound.set_menu_shown(false);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    const Heard heard = heard_in(device);
    CHECK(heard.sounds == Levels{MUSIC_LEVEL, button_level(ButtonSound::HOVER), MUSIC_LEVEL});
    CHECK(heard.first == 0);
    CHECK(heard.last == 0);
}

TEST_CASE("a match's sounds are heard with the menu's, at the game volume, silent in the background, until it goes",
          "[app]") {
    constexpr int SOME = 40;

    const TempFolder temp("wh-app-core-tests");
    write_menu_music(temp.root());
    write_explosion(temp.root());
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(temp.root());
        opened = audio_driver() == "disk";
        sound.set_game_volume(SOME);
        sound.set_menu_shown(true);
        disk.let_play();

        sound.hear_match(exploded(temp.root()));
        disk.let_play();

        sound.set_menu_shown(false);
        disk.let_play();

        sound.set_focused(false);
        disk.let_play();

        sound.set_focused(true);
        disk.let_play();

        sound.hear_match(nullptr);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    // The music, the match added to it, the match alone, the silence of the
    // background, and the match again until it is heard no more.
    const std::int16_t match = explosion_level_at(temp.root(), SOME);
    CHECK(match > 0);
    CHECK(match < explosion_level_at(temp.root(), wh::sound::FULL_VOLUME));
    const Heard heard = heard_in(device);
    CHECK(heard.sounds == Levels{MUSIC_LEVEL, static_cast<std::int16_t>(MUSIC_LEVEL + match), match, match});
    CHECK(heard.last == 0);
}

TEST_CASE("a match's music is heard at its share of the game volume, set before the match is heard and while it is",
          "[app]") {
    const TempFolder temp("wh-app-core-tests");
    // Long enough to play all through the test.
    write_match_music(temp.root(), std::size_t{4} * SOUND_RATE);
    constexpr int SOME = 40;
    const std::int16_t at_some = match_music_level_at(temp.root(), SOME);
    const std::int16_t at_full = match_music_level_at(temp.root(), wh::sound::FULL_VOLUME);
    REQUIRE(at_some > 0);
    REQUIRE(at_some < at_full);
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(temp.root());
        opened = audio_driver() == "disk";
        sound.set_game_volume(wh::sound::FULL_VOLUME);
        sound.set_game_music_volume(SOME);
        sound.hear_match(with_music(temp.root()));
        disk.let_play();

        // Over 100 is full, and under 0 silent.
        sound.set_game_music_volume(150);
        disk.let_play();
        sound.set_game_music_volume(-5);
        disk.let_play();
        sound.hear_match(nullptr);
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    const Heard heard = heard_in(device);
    CHECK(heard.sounds == Levels{at_some, at_full});
    CHECK(heard.last == 0);
}

TEST_CASE("a new game folder's music plays on while the menu shows, and a folder without it has none", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path whole = temp.root() / "whole";
    const std::filesystem::path empty = temp.root() / "empty";
    write_menu_music(whole);
    std::filesystem::create_directories(empty);
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(empty);
        opened = audio_driver() == "disk";
        sound.set_menu_shown(true);
        disk.let_play();

        sound.load(whole);
        disk.let_play();

        sound.load(empty);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    const Heard heard = heard_in(device);
    CHECK(heard.sounds == Levels{MUSIC_LEVEL});
    CHECK(heard.first == 0);
    CHECK(heard.last == 0);
}

TEST_CASE("without an audio driver the app's sound opens no device, and the app runs on", "[app]") {
    const AudioDriverHint driver("wh-no-such-driver");
    const TempFolder temp("wh-app-core-tests");
    write_button_sounds(temp.root());
    AppSound sound(temp.root());
    CHECK(audio_driver().empty());
    CHECK_NOTHROW(sound.play(Sound::CLICK));
    CHECK_NOTHROW(sound.set_menu_shown(true));
    CHECK_NOTHROW(sound.set_focused(false));
    CHECK_NOTHROW(sound.load(std::filesystem::path{}));
    CHECK_NOTHROW(sound.play(Sound::CLICK));
}

TEST_CASE("a new game folder's music keeps the silence of the background", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path whole = temp.root() / "whole";
    const std::filesystem::path empty = temp.root() / "empty";
    write_button_sounds(whole);
    write_menu_music(whole);
    std::filesystem::create_directories(empty);
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(empty);
        opened = audio_driver() == "disk";
        sound.set_focused(false);
        sound.set_menu_shown(true);
        sound.load(whole);
        disk.let_play();

        // A button's sound alone: the music is silent under it.
        sound.play(Sound::HOVER);
        disk.let_play();

        sound.set_focused(true);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    const Heard heard = heard_in(device);
    CHECK(heard.sounds == Levels{button_level(ButtonSound::HOVER), MUSIC_LEVEL});
    CHECK(heard.first == 0);
}

TEST_CASE("the same game folder again, however it is spelled, keeps its sounds, the music playing on", "[app]") {
    constexpr std::int16_t OTHER_MUSIC_LEVEL = MUSIC_LEVEL + 100;
    const TempFolder temp("wh-app-core-tests");
    write_button_sounds(temp.root());
    write_menu_music(temp.root());
    // As it was chosen, and with a separator at its end.
    const bool separator_at_end = GENERATE(false, true);
    CAPTURE(separator_at_end);
    const std::filesystem::path again = separator_at_end ? temp.root() / "" : temp.root();
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(temp.root());
        opened = audio_driver() == "disk";
        sound.set_menu_shown(true);
        disk.let_play();

        // Read again, the folder would give other music now.
        write_frontend_sample(temp.root(), wh::audio::frontend::MENU_LOOP_ENTRY, OTHER_MUSIC_LEVEL);
        sound.load(again);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    const Heard heard = heard_in(device);
    CHECK(heard.sounds == Levels{MUSIC_LEVEL});
    CHECK(heard.last == MUSIC_LEVEL);
}

TEST_CASE("the same game folder again gives the files copied into it since it was chosen", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(temp.root());
        opened = audio_driver() == "disk";
        sound.play(Sound::CLICK);
        disk.let_play();

        write_button_sounds(temp.root());
        write_menu_music(temp.root());
        sound.load(temp.root());
        sound.play(Sound::CLICK);
        disk.let_play();

        sound.set_menu_shown(true);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    CHECK(heard_in(device).sounds == Levels{button_level(ButtonSound::CLICK), MUSIC_LEVEL});
}

TEST_CASE("the music plays on while the app's own dialog has the keyboard, and is silent after it in the background",
          "[app]") {
    const TempFolder temp("wh-app-core-tests");
    write_menu_music(temp.root());
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(temp.root());
        opened = audio_driver() == "disk";
        sound.set_menu_shown(true);
        disk.let_play();

        // The dialog opens and takes the keyboard, and closes, giving it
        // back.
        sound.set_dialog_open(true);
        sound.set_focused(false);
        disk.let_play();
        sound.set_focused(true);
        sound.set_dialog_open(false);
        disk.let_play();

        // The dialog again, closing with the window in the background.
        sound.set_dialog_open(true);
        sound.set_focused(false);
        disk.let_play();
        sound.set_dialog_open(false);
        disk.let_play();
        sound.set_focused(true);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    // The music on through both dialogs, silent in the background after the
    // second, and heard again at the front.
    const Heard heard = heard_in(device);
    CHECK(heard.sounds == Levels{MUSIC_LEVEL, MUSIC_LEVEL});
    CHECK(heard.last == MUSIC_LEVEL);
}

TEST_CASE("the music heard in the background plays on behind another window, and falls silent there once it isn't",
          "[app]") {
    const TempFolder temp("wh-app-core-tests");
    write_menu_music(temp.root());
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(temp.root());
        opened = audio_driver() == "disk";
        sound.set_menu_shown(true);
        sound.set_heard_in_background(true);
        sound.set_focused(false);
        disk.let_play();

        sound.set_heard_in_background(false);
        disk.let_play();
        sound.set_heard_in_background(true);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    // On behind another window, silent once not heard there, and on again.
    const Heard heard = heard_in(device);
    CHECK(heard.sounds == Levels{MUSIC_LEVEL, MUSIC_LEVEL});
    CHECK(heard.last == MUSIC_LEVEL);
}

TEST_CASE("a match heard while the window is in the background is silent there", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    write_explosion(temp.root());
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(temp.root());
        opened = audio_driver() == "disk";
        sound.set_focused(false);
        sound.hear_match(exploded(temp.root()));
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    CHECK(heard_in(device).sounds.empty());
}

TEST_CASE("a match heard in the background plays on behind another window, and falls silent there once it isn't",
          "[app]") {
    const TempFolder temp("wh-app-core-tests");
    write_explosion(temp.root());
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(temp.root());
        opened = audio_driver() == "disk";
        sound.hear_match(exploded(temp.root()));
        sound.set_heard_in_background(true);
        sound.set_focused(false);
        disk.let_play();

        sound.set_heard_in_background(false);
        disk.let_play();
        sound.set_heard_in_background(true);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    // On behind another window, silent once not heard there, and on again.
    const std::int16_t match = explosion_level_at(temp.root(), wh::sound::FULL_VOLUME);
    const Heard heard = heard_in(device);
    CHECK(heard.sounds == Levels{match, match});
    CHECK(heard.last == match);
}

TEST_CASE("the app's buttons' sounds play at their volume, held to 0 to 100, and a new game folder keeps it", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path whole = temp.root() / "whole";
    write_button_sounds(whole);
    constexpr std::int32_t SOME = 40;
    const std::int16_t click_at_some = button_level_at(ButtonSound::CLICK, SOME, whole, SOUND_RATE);
    const std::int16_t yes_at_some = button_level_at(ButtonSound::YES, SOME, whole, SOUND_RATE);
    REQUIRE(click_at_some > 0);
    REQUIRE(click_at_some < button_level(ButtonSound::CLICK));
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(std::filesystem::path{});
        opened = audio_driver() == "disk";
        // The music's volume is not theirs.
        sound.set_sounds_volume(SOME);
        sound.set_music_volume(0);
        sound.load(whole);
        sound.play(Sound::CLICK);
        disk.let_play();

        sound.play(Sound::YES);
        disk.let_play();

        // Under 0 is silence, and over 100 full.
        sound.set_sounds_volume(-5);
        sound.play(Sound::CLICK);
        disk.let_play();
        sound.set_sounds_volume(150);
        sound.play(Sound::NO);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    CHECK(heard_in(device).sounds == Levels{click_at_some, yes_at_some, button_level(ButtonSound::NO)});
}

TEST_CASE("the app's music plays at its own volume, held to 0 to 100 and heard at once, and a new game folder keeps it",
          "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path whole = temp.root() / "whole";
    write_menu_music(whole);
    constexpr std::int32_t SOME = 40;
    const std::int16_t music_at_some = music_level_at(SOME, whole, SOUND_RATE);
    REQUIRE(music_at_some > 0);
    REQUIRE(music_at_some < MUSIC_LEVEL);
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        AppSound sound(std::filesystem::path{});
        opened = audio_driver() == "disk";
        // The buttons' volume is not the music's.
        sound.set_music_volume(SOME);
        sound.set_sounds_volume(0);
        sound.set_menu_shown(true);
        sound.load(whole);
        disk.let_play();

        // Over 100 is full.
        sound.set_music_volume(150);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    const Heard heard = heard_in(device);
    CHECK(heard.sounds == Levels{music_at_some, MUSIC_LEVEL});
    CHECK(heard.last == MUSIC_LEVEL);
}

TEST_CASE("the Team editor's sample stops when it is stopped, and as the menu goes", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    write_button_sounds(temp.root());
    // Long enough to be heard all through a test, unless it is stopped.
    constexpr std::int16_t SAMPLE_LEVEL = 2500;
    const std::vector<std::int16_t> frames(EXPLOSION_FRAMES, SAMPLE_LEVEL);
    const auto wav = wh::audio::test::wave(
        {.channels = 1, .rate = SOUND_RATE, .bits = 16, .data = wh::audio::test::samples16(frames)});
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    bool played = false;
    {
        const DiskAudio disk(device);
        AppSound sound(temp.root());
        opened = audio_driver() == "disk";
        sound.set_menu_shown(true);
        disk.let_play();

        played = sound.play_sample(wav);
        disk.let_play();
        sound.stop_sample();
        disk.let_play();

        sound.play(Sound::HOVER);
        disk.let_play();

        CHECK(sound.play_sample(wav));
        disk.let_play();
        sound.set_menu_shown(false);
        disk.let_play();
    }

    if (!opened) {
        SKIP(NO_DISK_DRIVER);
    }

    CHECK(played);
    const Heard heard = heard_in(device);
    CHECK(heard.sounds == Levels{SAMPLE_LEVEL, button_level(ButtonSound::HOVER), SAMPLE_LEVEL});
    CHECK(heard.last == 0);
}
