// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::speech_banks -- which speech file each team's lines come from
// and under which sample numbers, as WA.exe 3.8.1 loads them at match
// start.
//
// For each team, for each category of the speech table, WA.exe tries
// "<base>\<bank>\<name>.wav" for each alternative name in turn; when every
// alternative fails it tries the LAST alternative's name in the common bank
// (the default bank, chosen from the player's country), and otherwise the
// line stays silent. Samples are numbered from 127 in load order and shared:
// a file whose "<bank>\<name>.wav" was loaded before (compared exactly, case
// included, against the first 63 characters kept) reuses that number.
//
// The loading itself is the caller's: `load` gets each full path in WA.exe's
// order with the number it would load into, and says whether WA.exe's
// sample load succeeded (a file it read, or a valid one without data) or
// not.
#pragma once

#include <wh/assets/load_step.hh>
#include <wh/assets/sound/sound_ids.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::assets {

// A bank's place: the folder the banks are in and the bank's folder name
// (fields of 129 and 65 bytes in WA.exe, for the common bank and for each
// team).
struct SpeechBankPlace {
    std::string base;  // at most 128 characters, e.g. "Data\user\speech"
    std::string bank;  // at most 64 characters, e.g. "English"
};

// The installed data root's speech folder ("%s\\user\\speech" with
// the installed data root "Data") and the game folder's own.
inline constexpr std::string_view DATA_SPEECH_BASE = "Data\\user\\speech";
inline constexpr std::string_view USER_SPEECH_BASE = "user\\speech";

// A team's bank place as its team record keeps it: the data root's folder
// for a built-in bank, else the game folder's, and the bank's name up to
// its first 0.
[[nodiscard]] SpeechBankPlace team_speech_place(bool built_in, std::span<const std::uint8_t> bank);

inline constexpr std::size_t MAX_SPEECH_TEAMS = 6;
inline constexpr std::size_t SPEECH_CATEGORY_SLOTS = 60;  // per team
inline constexpr std::size_t SPEECH_KEY_CHARACTERS = 63;

struct SpeechSample {
    std::uint16_t id = 0;
    std::string key;   // "<bank>\<name>.wav", cut to 63 characters as WA.exe keeps it
    std::string path;  // "<base>\<bank>\<name>.wav"
};

struct TeamSpeech {
    // Per team, per category, the sample number; 0 for a silent line.
    std::vector<std::array<std::uint16_t, SPEECH_CATEGORY_SLOTS>> sample_ids;
    std::vector<SpeechSample> samples;  // in number order: 127, 128, ...
};

enum class SpeechBankError : std::uint8_t {
    TOO_MANY_TEAMS,  // over 6 (WA.exe's table holds 6)
    NAME_TOO_LONG,   // a base over 128 or a bank over 64 characters
};

using SampleLoader = std::function<bool(std::string_view path, std::uint16_t sample_id)>;

// `step` is called each time a line's sample is settled, loaded or the same
// file reused; a file that doesn't load is no step.
[[nodiscard]] std::expected<TeamSpeech, SpeechBankError> load_team_speech(std::span<const SpeechBankPlace> teams,
                                                                          const SpeechBankPlace& common,
                                                                          const SampleLoader& load,
                                                                          const LoadStep& step = {});

}  // namespace wh::assets
