// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/teams/team_flags.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/team_folders.hh>
#include <wh/ids/ascii.hh>

#include <array>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

namespace {

constexpr std::string_view BMP = ".bmp";

}  // namespace

std::vector<ListedFlag> flags(const filesystem::GameFolder& folder) {
    std::vector<ListedFlag> listed;
    // The editor fills the list from the default folder first.
    constexpr std::array FOLDERS{DEFAULT_FLAGS, OWN_FLAGS};
    for (const std::string_view flags_folder : FOLDERS) {
        for (const std::string& file : folder.entries(flags_folder, filesystem::EntryKind::FILES)) {
            if (ids::ends_with_ignoring_case(file, BMP) && file.size() - BMP.size() <= MOST_FLAG_NAME) {
                const auto bytes = folder.read(std::format("{}\\{}", flags_folder, file));
                if (bytes && assets::read_flag_picture(*bytes)) {
                    listed.push_back(
                        {.name = file.substr(0, file.size() - BMP.size()), .built_in = flags_folder == DEFAULT_FLAGS});
                }
            }

            // The scan stops after a file once the list holds the most,
            // counting what the folder before put in it, so a folder's first
            // file is tried whatever the list holds.
            if (listed.size() >= MOST_FLAGS) {
                break;
            }
        }
    }

    return listed;
}

std::string flag_file(const assets::Team& team) {
    return std::format("{}\\{}.bmp", team.flag_built_in != 0 ? DEFAULT_FLAGS : OWN_FLAGS,
                       assets::team_text(team.flag_file));
}

}  // namespace wh::game
