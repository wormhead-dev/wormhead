// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::sound_tables -- which sound files the game loads and under
// which numbers: the match's effects, the team speech lines, the front
// end's start-up samples (all three in sound_table_data.cc), and the
// defaults the game picks from the player's country.
//
// Paths are the game's, relative to the game folder with backslashes; Windows
// resolves them without regard to case, and 67 of the 126 effect names differ
// from the retail files in case only.
#pragma once

#include <wh/assets/sound/sound_ids.hh>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace wh::assets {

// The sample numbers the match's sound keeps (it refuses to load others);
// speech samples are numbered from 127 in load order.
inline constexpr std::uint16_t MAX_SAMPLE_ID = 499;
inline constexpr std::uint16_t FIRST_SPEECH_SAMPLE_ID = 127;

// What the match reads above a sample number as it plays it.
enum class PlayFlag : std::uint32_t {
    LOOP = 0x10000,
    FULL_VOLUME = 0x20000,  // the master volume is not applied
};

struct EffectFile {
    EffectSample id;
    std::string_view name;
};

struct SpeechFile {
    SpeechCategory category;
    std::string_view name;
};

struct FrontendSampleFile {
    std::string_view path;  // relative to the game folder
    std::int32_t focus = 0;  // -1: never plays in the background (menu-loop)
};

// The effects in the order the game loads them.
[[nodiscard]] std::span<const EffectFile> effect_files();
// The speech files in the game's order; neighbours with the same category are
// alternatives, tried in turn.
[[nodiscard]] std::span<const SpeechFile> speech_files();
// The 28 samples the front end loads at start-up; any failure stops the game
// (START_SOUND_LOAD_ERROR).
[[nodiscard]] std::span<const FrontendSampleFile> frontend_sample_files();

// "data\wav\Effects\<name>.wav" for an effect; nothing for a number the
// game has no effect for.
[[nodiscard]] std::optional<std::string> effect_path(EffectSample id);

// The speech bank the game picks for a country as a player's choice stores
// it, from country 2: English outside 2-49.
[[nodiscard]] std::string_view default_speech_bank(std::int32_t country);
// The fanfare the game picks for a country: Simple outside 1-49.
[[nodiscard]] std::string_view default_fanfare(std::int32_t country);
// The in-match music of track 1-13 in DATA\Streams.
[[nodiscard]] std::optional<std::string_view> match_track_file(std::int32_t track);

}  // namespace wh::assets
