// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/teams/team_commit.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/team_edit.hh>
#include <wh/game/teams/team_flags.hh>
#include <wh/game/teams/team_folders.hh>

#include <cstdint>
#include <format>
#include <string_view>

namespace wh::game {

namespace {

// The location byte Commit writes from an empty selection: the list's -1.
constexpr std::uint8_t UNLISTED_FLAG = 0xFF;

}  // namespace

assets::Team committed_team(const filesystem::GameFolder& folder, const TeamEdit& edit) {
    assets::Team team = edit.team();
    if (edit.flag_unlisted()) {
        team.flag_built_in = UNLISTED_FLAG;
    }

    // The picture's read leaves the record's picture as it was when it fails,
    // and the save clears a new team's slot first.
    if (edit.is_new()) {
        team.flag = {};
    }

    if (const auto bytes = folder.read(flag_file(team))) {
        if (const auto read = assets::read_flag_picture(*bytes)) {
            team.flag = read->picture;
        }
    }

    if (team.grave >= 0 || !team.custom_grave) {
        return team;
    }

    if (const auto bytes =
            folder.read(std::format("{}\\{}.bmp", OWN_GRAVES, assets::team_text(team.custom_grave->file)))) {
        if (const auto read = assets::read_grave_picture(*bytes)) {
            team.custom_grave->picture = read->picture;
            return team;
        }
    }

    // The record's own picture stays; a new team's slot is cleared first.
    const auto& record = edit.record_grave();
    team.custom_grave->picture = record ? record->picture : assets::GravePicture{};
    return team;
}

}  // namespace wh::game
