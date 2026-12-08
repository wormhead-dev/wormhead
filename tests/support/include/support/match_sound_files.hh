// SPDX-License-Identifier: GPL-3.0-or-later
// A game folder's match sounds for the app's tests: each effect, or some,
// each line of the default speech bank and each track of the music a tone at
// one level, at the app's own rate; and a match's sound on such a folder,
// the first explosion playing. Only for test executables that link wh-app-sound and wh-filesystem.
#pragma once

#include <wh/assets/sound/sound_tables.hh>
#include <wh/assets/sound/speech_banks.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/ids/sound_ids.hh>
#include <wh/match_setup/team_speech.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sound/match_sound.hh>
#include <wh/sound/sound_rate.hh>

#include <support/wave_files.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <string_view>
#include <vector>

namespace wh::test {

// The level every frame of a match's sound is at.
inline constexpr std::int16_t MATCH_SOUND_LEVEL = 4000;

// How many frames each sound is, unless told.
inline constexpr std::size_t MATCH_SOUND_FRAMES = 2000;

// A sound's file: `frames` frames at that level.
inline audio::test::Bytes match_sound_wave(std::size_t frames) {
    const std::vector<std::int16_t> tone(frames, MATCH_SOUND_LEVEL);
    return audio::test::wave(
        {.channels = 1, .rate = sound::SOUND_RATE, .bits = 16, .data = audio::test::samples16(tone)});
}

// One effect's sound in `game_folder`.
inline void write_match_sound(const std::filesystem::path& game_folder, ids::EffectSample effect,
                              std::size_t frames = MATCH_SOUND_FRAMES) {
    REQUIRE(filesystem::GameFolder(game_folder).write(assets::effect_path(effect).value(), match_sound_wave(frames)));
}

// A match's sounds in `game_folder`, each `frames` frames long.
inline void write_match_sounds(const std::filesystem::path& game_folder, std::size_t frames = MATCH_SOUND_FRAMES) {
    const filesystem::GameFolder folder(game_folder);
    const auto wav = match_sound_wave(frames);
    for (const assets::EffectFile& effect : assets::effect_files()) {
        REQUIRE(folder.write(assets::effect_path(effect.id).value(), wav));
    }

    for (const assets::SpeechFile& line : assets::speech_files()) {
        REQUIRE(folder.write(std::format("{}\\{}\\{}.wav", assets::DATA_SPEECH_BASE,
                                         assets::default_speech_bank(match_setup::PLAYER_COUNTRY), line.name),
                             wav));
    }
}

// Each track of a match's music in `game_folder`'s DATA\Streams, `frames`
// frames long.
inline void write_match_music(const std::filesystem::path& game_folder, std::size_t frames = MATCH_SOUND_FRAMES) {
    const filesystem::GameFolder folder(game_folder);
    const auto wav = match_sound_wave(frames);
    for (std::int32_t track = 1; const auto file = assets::match_track_file(track); ++track) {
        REQUIRE(folder.write(std::format("DATA\\Streams\\{}", *file), wav));
    }
}

// The sounds of a match on the files in `game_folder`, the first explosion
// playing from the step that just ended.
inline std::shared_ptr<sound::MatchSound> exploded(const std::filesystem::path& game_folder) {
    const filesystem::GameFolder folder(game_folder);
    auto match = sound::MatchSound::load([folder](std::string_view path) { return folder.read(path); }, {},
                                         {.base = "Data\\user\\speech", .bank = "English"}, sound::SOUND_RATE);
    REQUIRE(match.has_value());
    sim::MatchState state{};
    state.data.frame.frame = 1;
    (*match)->frame(state, {});
    (*match)->on_event(sim::SoundStarted{.sound = ids::EffectSample::EXPLOSION1});
    (*match)->end_step(state);
    return *match;
}

// The sounds of a match on the files in `game_folder`, the first track of
// its music playing.
inline std::shared_ptr<sound::MatchSound> with_music(const std::filesystem::path& game_folder) {
    const filesystem::GameFolder folder(game_folder);
    constexpr std::array<std::int32_t, 1> PLAYLIST{1};
    auto match =
        sound::MatchSound::load([folder](std::string_view path) { return folder.read(path); }, {},
                                {.base = "Data\\user\\speech", .bank = "English"}, sound::SOUND_RATE, PLAYLIST);
    REQUIRE(match.has_value());
    return *match;
}

// The level the match's music is mixed at, its share of the match's full
// volume `music_volume`.
inline std::int16_t match_music_level_at(const std::filesystem::path& game_folder, std::int32_t music_volume) {
    const auto match = with_music(game_folder);
    match->set_music_volume(music_volume);
    std::array<std::int16_t, 2> frame{};
    match->mix_into(frame);
    return frame[0];
}

// The level the first explosion is mixed at, at the match's volume `volume`.
inline std::int16_t explosion_level_at(const std::filesystem::path& game_folder, std::int32_t volume) {
    const auto match = exploded(game_folder);
    match->set_volume(volume);
    std::array<std::int16_t, 2> frame{};
    match->mix_into(frame);
    return frame[0];
}

}  // namespace wh::test
