// SPDX-License-Identifier: GPL-3.0-or-later
// A new team as WA.exe's Team editor starts one.
#pragma once

#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>

namespace wh::game {

// A new team from `folder`: a cleared record, so no names and no
// statistics, then the editor's defaults: the flag of the United Kingdom,
// the default speech bank and fanfare, and Gravestone 1. A flag picture that
// doesn't read leaves the record's picture cleared.
[[nodiscard]] assets::Team new_team(const filesystem::GameFolder& folder);

}  // namespace wh::game
