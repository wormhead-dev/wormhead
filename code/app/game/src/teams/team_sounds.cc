// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/teams/team_sounds.hh>

#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/team_folders.hh>
#include <wh/ids/ascii.hh>

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

namespace {

// A list's two folders: the installed data's, whose items are built in,
// then the game folder's.
constexpr std::array BUILT_IN_FIRST{true, false};
constexpr std::string_view WAV = ".wav";

}  // namespace

std::vector<TeamSound> speech_banks(const filesystem::GameFolder& folder) {
    std::vector<TeamSound> banks;
    for (const bool built_in : BUILT_IN_FIRST) {
        for (std::string& name : folder.entries(sound_path(SPEECH_BANKS, built_in), filesystem::EntryKind::FOLDERS)) {
            if (name.size() <= MOST_TEAM_SOUND_NAME) {
                banks.push_back({.name = std::move(name), .built_in = built_in});
            }
        }
    }

    return banks;
}

std::vector<TeamSound> fanfares(const filesystem::GameFolder& folder) {
    std::vector<TeamSound> sounds;
    for (const bool built_in : BUILT_IN_FIRST) {
        for (const std::string& file : folder.entries(sound_path(FANFARES, built_in), filesystem::EntryKind::FILES)) {
            if (ids::ends_with_ignoring_case(file, WAV) && file.size() - WAV.size() <= MOST_TEAM_SOUND_NAME) {
                sounds.push_back({.name = file.substr(0, file.size() - WAV.size()), .built_in = built_in});
            }
        }
    }

    return sounds;
}

}  // namespace wh::game
