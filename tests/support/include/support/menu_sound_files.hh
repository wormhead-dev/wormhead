// SPDX-License-Identifier: GPL-3.0-or-later
// A game folder's menu sounds for the app's tests: the front end's samples
// for its buttons, and its music, each a short WAV at its own place in the
// folder, at the app's own rate and at a level of its own, so what a device
// was given says which played, and the levels the menu's own sound mixes
// them at for a volume. Only for test executables that link wh-app-sound
// and wh-filesystem.
#pragma once

#include <wh/assets/sound/sound_tables.hh>
#include <wh/audio/frontend/button_sounds.hh>
#include <wh/audio/frontend/menu_loop.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/sound/menu_sound.hh>

#include <support/wave_files.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::test {

// The frames a second the files are written at: the app's, so they play as
// they are.
inline constexpr std::uint32_t SOUND_FILE_RATE = 44100;

// How long each sound is: a short click, over well before the next.
inline constexpr std::size_t SOUND_FILE_FRAMES = 1000;

// The level every frame of a button's sound is at.
inline std::int16_t button_level(audio::frontend::ButtonSound sound) {
    constexpr int STEP = 1000;
    return static_cast<std::int16_t>(STEP * (std::to_underlying(sound) + 1));
}

// The start-up sample at `entry` as a file in `game_folder`, its frames all
// at `level`.
inline void write_frontend_sample(const std::filesystem::path& game_folder, std::size_t entry, std::int16_t level) {
    const filesystem::GameFolder game(game_folder);
    const std::vector<std::int16_t> frames(SOUND_FILE_FRAMES, level);
    const auto wav =
        audio::test::wave({.channels = 1, .rate = SOUND_FILE_RATE, .bits = 16, .data = audio::test::samples16(frames)});
    REQUIRE(game.write(assets::frontend_sample_files()[entry].path, wav));
}

// The five sounds of the menu's buttons as files in `game_folder`.
inline void write_button_sounds(const std::filesystem::path& game_folder) {
    using audio::frontend::ButtonSound;
    for (const ButtonSound sound :
         {ButtonSound::HOVER, ButtonSound::CLICK, ButtonSound::REFUSED, ButtonSound::YES, ButtonSound::NO}) {
        write_frontend_sample(game_folder, audio::frontend::button_sound_entry(sound), button_level(sound));
    }
}

// The level of every frame of the music: under the buttons' sounds, so the
// two playing together are neither.
inline constexpr std::int16_t MUSIC_LEVEL = 300;

// The level of the first frame the menu's own sound mixes from the files
// in `game_folder` at `rate` frames a second, once `play` has played on it.
inline std::int16_t first_level(const std::filesystem::path& game_folder, std::uint32_t rate,
                                const std::function<void(sound::MenuSound&)>& play) {
    const filesystem::GameFolder game(game_folder);
    sound::MenuSound menu([&game](std::string_view path) { return game.read(path); }, rate);
    play(menu);
    std::array<std::int16_t, 2> frame{};
    menu.render(frame);
    return frame[0];
}

// The level a button's sound from the files above is mixed at, at the
// sounds' volume `volume`, as the menu's own sound mixes it at `rate` frames a
// second.
inline std::int16_t button_level_at(audio::frontend::ButtonSound sound, std::int32_t volume,
                                    const std::filesystem::path& game_folder, std::uint32_t rate) {
    return first_level(game_folder, rate, [sound, volume](sound::MenuSound& menu) {
        menu.set_sounds_volume(volume);
        menu.play(sound);
    });
}

// The menu's music as a file in `game_folder`.
inline void write_menu_music(const std::filesystem::path& game_folder) {
    write_frontend_sample(game_folder, audio::frontend::MENU_LOOP_ENTRY, MUSIC_LEVEL);
}

// The level the music from the file above is mixed at, at the music's volume
// `volume`, as the menu's own sound mixes it at `rate` frames a second.
inline std::int16_t music_level_at(std::int32_t volume, const std::filesystem::path& game_folder, std::uint32_t rate) {
    return first_level(game_folder, rate, [volume](sound::MenuSound& menu) {
        menu.set_music_volume(volume);
        menu.play_music();
    });
}

}  // namespace wh::test
