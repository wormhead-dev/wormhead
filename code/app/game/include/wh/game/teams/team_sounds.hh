// SPDX-License-Identifier: GPL-3.0-or-later
// The speech banks and fanfares WA.exe's Team editor lists: the installed
// data's first, then the game folder's own.
#pragma once

#include <wh/filesystem/game_folder.hh>

#include <cstddef>
#include <string>
#include <vector>

namespace wh::game {

// The most bytes a listed name has: the team record's field holds 32.
inline constexpr std::size_t MOST_TEAM_SOUND_NAME = 32;

// A speech bank or a fanfare the editor lists: the bank's folder name, or
// the fanfare's file name less ".wav", in the system's narrow encoding as
// the game's listing sees it, and whether it is the installed data's
// (Data\User), which the team record keeps as its built-in byte, or the game
// folder's (User).
struct TeamSound {
    std::string name;
    bool built_in = false;

    bool operator==(const TeamSound&) const = default;
};

// The speech banks: the folders in Data\User\Speech, then those in
// User\Speech, each folder's in order ignoring case, whose names are
// MOST_TEAM_SOUND_NAME bytes or fewer.
[[nodiscard]] std::vector<TeamSound> speech_banks(const filesystem::GameFolder& folder);

// The fanfares: the *.wav files in Data\User\Fanfare, then those in
// User\Fanfare, each folder's in order ignoring case, whose names less
// ".wav" are MOST_TEAM_SOUND_NAME bytes or fewer.
[[nodiscard]] std::vector<TeamSound> fanfares(const filesystem::GameFolder& folder);

}  // namespace wh::game
