// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio frontend previews -- the sounds WA.exe 3.8.1's front end plays
// for the team editor: a country's fanfare and a random line of a speech
// bank (from the list of the bank's samples), each at the front end's
// effects level. Paths are relative to the game's data root, with WA.exe's
// backslashes; the folder's listing and the random draw are the caller's
// (the game's rand()).
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::audio::frontend {

// The team editor's list keeps 57 names.
inline constexpr std::size_t SPEECH_PREVIEW_LIMIT = 57;

// A file the folder's listing found, as _findfirst/_findnext report it.
struct ListedFile {
    std::string name;  // with its extension
    bool directory = false;
    std::int32_t size = 0;
};

// "user\Fanfare\<name>.wav": the country's fanfare, Simple outside 1-49.
[[nodiscard]] std::string fanfare_path(std::int32_t country);

// The names (without ".wav") of the bank folder's *.wav files, as listed,
// leaving out directories and empty files, at most 57.
[[nodiscard]] std::vector<std::string> speech_preview_names(std::span<const ListedFile> wav_files);

// "user\speech\<bank>\<name>.wav" for the line `draw` picks (draw % count,
// no draw for one name), nothing for no names.
[[nodiscard]] std::string speech_preview_path(std::string_view bank, std::span<const std::string> names,
                                              std::uint32_t draw);

// The front end's level for an effects volume of `percent` (0-100), in
// millibels (WA.exe's millibel table, the voices' own, at percent * 64 /
// 100).
[[nodiscard]] std::int32_t frontend_level(std::int32_t percent);

}  // namespace wh::audio::frontend
