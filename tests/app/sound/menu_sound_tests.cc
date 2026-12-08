// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/sound/sound_tables.hh>
#include <wh/audio/frontend/button_sounds.hh>
#include <wh/audio/frontend/menu_loop.hh>
#include <wh/audio/frontend/previews.hh>
#include <wh/audio/mixer/levels.hh>
#include <wh/sound/frontend_bank.hh>
#include <wh/sound/menu_sound.hh>

#include <support/wave_files.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

using wh::audio::frontend::BUTTON_SOUND_COUNT;
using wh::audio::frontend::button_sound_entry;
using wh::audio::frontend::ButtonSound;
using wh::audio::test::Folder;
using wh::sound::FrontendBank;
using wh::sound::FULL_VOLUME;
using wh::sound::MenuSound;

namespace {

// The files' own rate, so a frame mixed is a frame of the file.
constexpr std::uint32_t RATE = 44100;

using Frames = std::vector<std::int16_t>;

constexpr std::array BUTTON_SOUNDS{ButtonSound::HOVER, ButtonSound::CLICK, ButtonSound::REFUSED, ButtonSound::YES,
                                   ButtonSound::NO};

std::string path_of(ButtonSound sound) {
    return std::string(wh::assets::frontend_sample_files()[button_sound_entry(sound)].path);
}

// A mono WAV of `frames` at RATE.
wh::audio::test::Bytes wav_of(const Frames& frames) {
    return wh::audio::test::wave({.channels = 1, .rate = RATE, .bits = 16, .data = wh::audio::test::samples16(frames)});
}

// The frames of each button's sound in the folder below: a ramp of its own.
Frames ramp(ButtonSound sound) {
    const auto step = static_cast<std::int16_t>(100 * (static_cast<int>(sound) + 1));
    return {step, static_cast<std::int16_t>(2 * step), static_cast<std::int16_t>(3 * step),
            static_cast<std::int16_t>(4 * step)};
}

// A game folder with each of the buttons' sounds.
Folder whole_folder() {
    Folder folder;
    for (const ButtonSound sound : BUTTON_SOUNDS) {
        folder.add(path_of(sound), wav_of(ramp(sound)));
    }

    return folder;
}

// The next `frames` frames, left and right of each.
Frames rendered(MenuSound& sound, std::size_t frames) {
    Frames stereo(frames * 2, 1);
    sound.render(stereo);
    return stereo;
}

// `mono` on both sides, then silence up to `frames` frames.
Frames both_sides(const Frames& mono, std::size_t frames) {
    Frames stereo(frames * 2, 0);
    for (std::size_t frame = 0; frame < mono.size() && frame < frames; ++frame) {
        stereo[frame * 2] = mono[frame];
        stereo[(frame * 2) + 1] = mono[frame];
    }

    return stereo;
}

}  // namespace

TEST_CASE("the menu's sounds are read from the game's files, and nothing sounds until one is played", "[sound]") {
    const Folder folder = whole_folder();
    MenuSound sound(folder.source(), RATE);
    CHECK(sound.sounds_read() == BUTTON_SOUND_COUNT);
    CHECK(sound.sounds_volume() == FULL_VOLUME);
    CHECK(sound.music_volume() == FULL_VOLUME);
    CHECK(rendered(sound, 4) == Frames(8, 0));
}

TEST_CASE("each of the buttons' sounds plays its own file from its start, then silence", "[sound]") {
    const Folder folder = whole_folder();
    MenuSound sound(folder.source(), RATE);
    for (const ButtonSound played : BUTTON_SOUNDS) {
        CAPTURE(static_cast<int>(played));
        sound.play(played);
        CHECK(rendered(sound, 6) == both_sides(ramp(played), 6));
        CHECK(rendered(sound, 2) == Frames(4, 0));
    }
}

TEST_CASE("a sound played again while it sounds starts over", "[sound]") {
    const Folder folder = whole_folder();
    MenuSound sound(folder.source(), RATE);
    const Frames hover = ramp(ButtonSound::HOVER);
    sound.play(ButtonSound::HOVER);
    CHECK(rendered(sound, 2) == both_sides({hover[0], hover[1]}, 2));
    sound.play(ButtonSound::HOVER);
    CHECK(rendered(sound, 4) == both_sides(hover, 4));
}

TEST_CASE("two sounds play together", "[sound]") {
    const Folder folder = whole_folder();
    MenuSound sound(folder.source(), RATE);
    const Frames hover = ramp(ButtonSound::HOVER);
    const Frames click = ramp(ButtonSound::CLICK);
    sound.play(ButtonSound::HOVER);
    CHECK(rendered(sound, 1) == both_sides({hover[0]}, 1));
    // The click starts a frame into the hover.
    sound.play(ButtonSound::CLICK);
    Frames together;
    for (std::size_t frame = 0; frame < 3; ++frame) {
        together.push_back(static_cast<std::int16_t>(hover[frame + 1] + click[frame]));
    }

    together.push_back(click[3]);
    CHECK(rendered(sound, 5) == both_sides(together, 5));
}

TEST_CASE("a sound whose file is missing or is no WAV is not heard, and the others are", "[sound]") {
    Folder folder;
    folder.add(path_of(ButtonSound::CLICK), wav_of(ramp(ButtonSound::CLICK)));
    folder.add(path_of(ButtonSound::REFUSED), {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12});
    MenuSound sound(folder.source(), RATE);
    CHECK(sound.sounds_read() == 1);

    sound.play(ButtonSound::HOVER);
    sound.play(ButtonSound::REFUSED);
    CHECK(rendered(sound, 4) == Frames(8, 0));
    sound.play(ButtonSound::CLICK);
    CHECK(rendered(sound, 4) == both_sides(ramp(ButtonSound::CLICK), 4));
}

TEST_CASE("with no game folder every sound is silent", "[sound]") {
    const Folder folder;
    MenuSound sound(folder.source(), RATE);
    CHECK(sound.sounds_read() == 0);
    for (const ButtonSound played : BUTTON_SOUNDS) {
        sound.play(played);
    }

    CHECK(rendered(sound, 4) == Frames(8, 0));
}

TEST_CASE("the sounds' volume is for the sounds played after it is set, and the music's is not theirs", "[sound]") {
    Folder folder;
    const Frames loud{20000, 20000, 20000, 20000};
    folder.add(path_of(ButtonSound::CLICK), wav_of(loud));
    folder.add(path_of(ButtonSound::HOVER), wav_of(loud));
    MenuSound sound(folder.source(), RATE);

    SECTION("each held to its range") {
        sound.set_sounds_volume(150);
        CHECK(sound.sounds_volume() == FULL_VOLUME);
        sound.set_sounds_volume(-5);
        CHECK(sound.sounds_volume() == 0);
        sound.set_music_volume(150);
        CHECK(sound.music_volume() == FULL_VOLUME);
        sound.set_music_volume(-5);
        CHECK(sound.music_volume() == 0);
    }

    SECTION("half way is the front end's level for 50") {
        sound.set_sounds_volume(50);
        sound.play(ButtonSound::CLICK);
        const std::int32_t gain = wh::audio::stereo_gain(wh::audio::frontend::frontend_level(50), 0).left;
        REQUIRE(gain > 0);
        REQUIRE(gain < wh::audio::UNITY_GAIN);
        const auto quiet = static_cast<std::int16_t>((20000 * gain) >> 15);
        CHECK(rendered(sound, 1) == Frames{quiet, quiet});
    }

    SECTION("none is silence") {
        sound.set_sounds_volume(0);
        sound.play(ButtonSound::CLICK);
        CHECK(rendered(sound, 4) == Frames(8, 0));
    }

    SECTION("a sound already playing keeps its own") {
        sound.play(ButtonSound::CLICK);
        sound.set_sounds_volume(0);
        sound.play(ButtonSound::HOVER);
        CHECK(rendered(sound, 4) == both_sides(loud, 4));
    }

    SECTION("the music's is not theirs") {
        sound.set_music_volume(0);
        sound.play(ButtonSound::CLICK);
        CHECK(rendered(sound, 4) == both_sides(loud, 4));
    }
}

TEST_CASE("the sounds are played on one thread while another pulls the frames", "[sound]") {
    const Folder folder = whole_folder();
    MenuSound sound(folder.source(), RATE);
    constexpr int ROUNDS = 2000;
    std::thread stream([&sound] {
        Frames stereo(64, 0);
        for (int round = 0; round < ROUNDS; ++round) {
            sound.render(stereo);
        }
    });
    for (int round = 0; round < ROUNDS; ++round) {
        sound.play(BUTTON_SOUNDS.at(static_cast<std::size_t>(round) % BUTTON_SOUNDS.size()));
        sound.set_sounds_volume(round % (FULL_VOLUME + 1));
    }

    stream.join();
    // Whatever was left playing ends, a ramp being four frames.
    CHECK(rendered(sound, 8).size() == 16);
    CHECK(rendered(sound, 4) == Frames(8, 0));
}

TEST_CASE("the front end's bank holds only the samples it loaded, and no match's sound", "[sound]") {
    const Folder folder = whole_folder();
    FrontendBank bank;
    const std::size_t hover = button_sound_entry(ButtonSound::HOVER);
    CHECK(bank.pcm(static_cast<wh::audio::SampleId>(hover)) == nullptr);
    CHECK(bank.load(folder.source(), hover));
    const wh::audio::Pcm* held = bank.pcm(static_cast<wh::audio::SampleId>(hover));
    REQUIRE(held != nullptr);
    CHECK(held->rate == RATE);
    CHECK(held->frames == 4);

    // menu-loop.wav isn't in the folder, and no sample is past the table's end.
    CHECK_FALSE(bank.load(folder.source(), wh::audio::frontend::MENU_LOOP_ENTRY));
    CHECK_FALSE(bank.load(folder.source(), wh::assets::frontend_sample_files().size()));
    CHECK_FALSE(bank.resolve(wh::ids::Sound{}).has_value());
}

namespace {

// The music's frames in the folders below: three, so its loop shows.
Frames music() { return {1000, 2000, 3000}; }

std::string music_path() {
    return std::string(wh::assets::frontend_sample_files()[wh::audio::frontend::MENU_LOOP_ENTRY].path);
}

// A game folder with the music and the buttons' sounds.
Folder folder_with_music() {
    Folder folder = whole_folder();
    folder.add(music_path(), wav_of(music()));
    return folder;
}

}  // namespace

TEST_CASE("the music loops from its start until it is stopped, and starts over when played again", "[sound]") {
    const Folder folder = folder_with_music();
    MenuSound sound(folder.source(), RATE);
    REQUIRE(sound.has_music());
    CHECK(rendered(sound, 2) == Frames(4, 0));

    sound.play_music();
    CHECK(rendered(sound, 7) == both_sides({1000, 2000, 3000, 1000, 2000, 3000, 1000}, 7));

    // Played again a frame into its loop, it starts over.
    sound.play_music();
    CHECK(rendered(sound, 2) == both_sides({1000, 2000}, 2));

    sound.stop_music();
    CHECK(rendered(sound, 3) == Frames(6, 0));
    sound.play_music();
    CHECK(rendered(sound, 1) == both_sides({1000}, 1));
}

TEST_CASE("in the background the music plays on in silence, and the buttons' sounds are heard", "[sound]") {
    const Folder folder = folder_with_music();
    MenuSound sound(folder.source(), RATE);
    sound.play_music();
    CHECK(rendered(sound, 1) == both_sides({1000}, 1));

    sound.set_focused(false);
    sound.play(ButtonSound::HOVER);
    CHECK(rendered(sound, 4) == both_sides(ramp(ButtonSound::HOVER), 4));

    // Back at the front it is heard from where it has played on to.
    sound.set_focused(true);
    CHECK(rendered(sound, 2) == both_sides({3000, 1000}, 2));
}

TEST_CASE("music started in the background is silent until the window comes to the front", "[sound]") {
    const Folder folder = folder_with_music();
    MenuSound sound(folder.source(), RATE);
    sound.set_focused(false);
    sound.play_music();
    CHECK(rendered(sound, 2) == Frames(4, 0));
    sound.set_focused(true);
    CHECK(rendered(sound, 2) == both_sides({3000, 1000}, 2));
}

TEST_CASE("the music's volume is heard at once while it plays, and the sounds' is not the music's", "[sound]") {
    const Folder folder = folder_with_music();
    MenuSound sound(folder.source(), RATE);
    sound.play_music();
    CHECK(rendered(sound, 1) == both_sides({1000}, 1));
    sound.set_music_volume(0);
    CHECK(rendered(sound, 2) == Frames(4, 0));
    sound.set_music_volume(FULL_VOLUME);
    CHECK(rendered(sound, 1) == both_sides({1000}, 1));
    sound.set_sounds_volume(0);
    CHECK(rendered(sound, 2) == both_sides({2000, 3000}, 2));
}

TEST_CASE("the music starts at the music's volume", "[sound]") {
    const Folder folder = folder_with_music();
    MenuSound sound(folder.source(), RATE);
    sound.set_sounds_volume(FULL_VOLUME);
    sound.set_music_volume(0);
    sound.play_music();
    CHECK(rendered(sound, 3) == Frames(6, 0));
}

TEST_CASE("the music and a button's sound play together", "[sound]") {
    const Folder folder = folder_with_music();
    MenuSound sound(folder.source(), RATE);
    const Frames hover = ramp(ButtonSound::HOVER);
    const Frames loop = music();
    sound.play_music();
    sound.play(ButtonSound::HOVER);
    Frames together;
    for (std::size_t frame = 0; frame < hover.size(); ++frame) {
        together.push_back(static_cast<std::int16_t>(loop[frame % loop.size()] + hover[frame]));
    }

    CHECK(rendered(sound, 4) == both_sides(together, 4));
}

TEST_CASE("without menu-loop.wav there is no music, and the buttons' sounds play", "[sound]") {
    const Folder folder = whole_folder();
    MenuSound sound(folder.source(), RATE);
    CHECK_FALSE(sound.has_music());
    sound.play_music();
    sound.set_focused(false);
    sound.stop_music();
    CHECK(rendered(sound, 2) == Frames(4, 0));
    sound.play(ButtonSound::CLICK);
    CHECK(rendered(sound, 4) == both_sides(ramp(ButtonSound::CLICK), 4));
}

TEST_CASE("the music is played, stopped and sent to the background on one thread while another pulls the frames",
          "[sound]") {
    const Folder folder = folder_with_music();
    MenuSound sound(folder.source(), RATE);
    constexpr int ROUNDS = 2000;
    std::thread stream([&sound] {
        Frames stereo(64, 0);
        for (int round = 0; round < ROUNDS; ++round) {
            sound.render(stereo);
        }
    });
    for (int round = 0; round < ROUNDS; ++round) {
        sound.play_music();
        sound.set_focused(round % 2 == 0);
        sound.play(ButtonSound::CLICK);
        sound.set_music_volume(round % (FULL_VOLUME + 1));
        sound.stop_music();
    }

    stream.join();
    // Stopped, the music is silent once the click has played out.
    CHECK(rendered(sound, 8).size() == 16);
    CHECK(rendered(sound, 4) == Frames(8, 0));
}

TEST_CASE("a team's sample plays from its start at the sounds' volume, and the next stops it", "[sound]") {
    const Folder folder = whole_folder();
    MenuSound sound(folder.source(), RATE);
    const Frames voice{1000, 2000, 3000, 4000};
    const Frames fanfare{-500, -600, -700};
    CHECK(sound.play_sample(wav_of(voice)));
    CHECK(rendered(sound, 2) == both_sides({voice[0], voice[1]}, 2));
    // The next sample takes its place, from its start.
    CHECK(sound.play_sample(wav_of(fanfare)));
    CHECK(rendered(sound, 4) == both_sides(fanfare, 4));

    // A button's sound plays with it.
    CHECK(sound.play_sample(wav_of(voice)));
    sound.play(ButtonSound::HOVER);
    const Frames hover = ramp(ButtonSound::HOVER);
    Frames together;
    for (std::size_t frame = 0; frame < 4; ++frame) {
        together.push_back(static_cast<std::int16_t>(voice[frame] + hover[frame]));
    }

    CHECK(rendered(sound, 4) == both_sides(together, 4));

    // At the sounds' volume: none is silence.
    sound.set_sounds_volume(0);
    CHECK(sound.play_sample(wav_of(voice)));
    CHECK(rendered(sound, 4) == Frames(8, 0));
}

TEST_CASE("a team's sample that isn't a WAV the front end reads isn't heard, and stops the one before", "[sound]") {
    const Folder folder;
    MenuSound sound(folder.source(), RATE);
    const Frames voice{1000, 2000, 3000, 4000};
    CHECK(sound.play_sample(wav_of(voice)));
    CHECK(rendered(sound, 1) == both_sides({voice[0]}, 1));
    CHECK_FALSE(sound.play_sample(std::vector<std::uint8_t>{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}));
    CHECK_FALSE(sound.sample_playing());
    CHECK(rendered(sound, 3) == Frames(6, 0));
}

TEST_CASE("a team's sample stopped is silent at once, and the buttons' sounds play on", "[sound]") {
    const Folder folder = whole_folder();
    MenuSound sound(folder.source(), RATE);
    const Frames voice{1000, 2000, 3000, 4000};
    CHECK(sound.play_sample(wav_of(voice)));
    sound.play(ButtonSound::HOVER);
    CHECK(rendered(sound, 1) == both_sides({static_cast<std::int16_t>(voice[0] + ramp(ButtonSound::HOVER)[0])}, 1));

    CHECK(sound.sample_playing());
    sound.stop_sample();
    CHECK_FALSE(sound.sample_playing());
    const Frames hover = ramp(ButtonSound::HOVER);
    CHECK(rendered(sound, 3) == both_sides({hover[1], hover[2], hover[3]}, 3));
    // With none playing, stopping it does nothing.
    sound.stop_sample();
    CHECK(rendered(sound, 2) == Frames(4, 0));
    CHECK(sound.play_sample(wav_of(voice)));
    CHECK(rendered(sound, 1) == both_sides({voice[0]}, 1));
    // Played out, it plays no more.
    CHECK(sound.sample_playing());
    CHECK(rendered(sound, 4) == both_sides({voice[1], voice[2], voice[3]}, 4));
    CHECK_FALSE(sound.sample_playing());
}
