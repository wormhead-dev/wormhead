// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>

#include <string>
#include <vector>

namespace wh::game {

// A grave of the team's own the editor can give it: the name of its file in
// User\Graves, and its picture as the team keeps it.
struct OwnGrave {
    std::string name;
    assets::GravePicture picture;

    bool operator==(const OwnGrave&) const = default;
};

// The graves of User\Graves the game's editor lists after its own six: its
// *.bmp files, by their names in the system's narrow encoding as the game's
// listing sees them, whose names less ".bmp" are 32 bytes or fewer, that read
// as a team's grave picture (assets::read_grave_picture, exactly 24 x 32), in
// order ignoring case, until the list holds 150 pictures with the game's six:
// 144 of them.
[[nodiscard]] std::vector<OwnGrave> own_graves(const filesystem::GameFolder& folder);

}  // namespace wh::game
