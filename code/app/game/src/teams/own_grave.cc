// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/teams/own_grave.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/team_edit.hh>
#include <wh/game/teams/team_folders.hh>
#include <wh/ids/ascii.hh>

#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

namespace {

// The editor's list: User\Graves's *.bmp files, the name before ".bmp" at
// most 32 bytes, after the game's six graves, 150 pictures in all.
constexpr std::string_view BMP = ".bmp";
constexpr std::size_t MOST_GRAVE_NAME = 32;
constexpr std::size_t MOST_LISTED_GRAVES = 150;

}  // namespace

std::vector<OwnGrave> own_graves(const filesystem::GameFolder& folder) {
    std::vector<OwnGrave> graves;
    // The scan counts the pictures the list holds, the game's graves too.
    // WA.exe counts only those of the six that loaded; this counts all six,
    // as an intact game folder has them, so only one missing a built-in
    // grave lists fewer own graves here than WA.exe does.
    const auto listed = [&graves] { return static_cast<std::size_t>(BUILT_IN_GRAVES) + graves.size(); };
    for (const std::string& file : folder.entries(OWN_GRAVES, filesystem::EntryKind::FILES)) {
        if (ids::ends_with_ignoring_case(file, BMP) && file.size() - BMP.size() <= MOST_GRAVE_NAME) {
            if (const auto bytes = folder.read(std::format("{}\\{}", OWN_GRAVES, file))) {
                if (const auto read = assets::read_grave_picture(*bytes)) {
                    graves.push_back({.name = file.substr(0, file.size() - BMP.size()), .picture = read->picture});
                }
            }
        }

        // It stops after a file, once the list is full.
        if (listed() >= MOST_LISTED_GRAVES) {
            break;
        }
    }

    return graves;
}

}  // namespace wh::game
