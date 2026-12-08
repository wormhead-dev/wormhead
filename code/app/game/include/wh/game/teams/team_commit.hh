// SPDX-License-Identifier: GPL-3.0-or-later
// The team WA.exe's Team editor saves: the team as edited, with its flag's and
// its own grave's pictures read again from their files.
#pragma once

#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/team_edit.hh>

namespace wh::game {

// `edit`'s team as the editor saves it from the game in `folder`:
// - with no listed flag its own (TeamEdit::flag_unlisted), the flag's
//   location byte 0xFF, which reads its file from User\Flags\Default;
// - the flag's picture read from its file (game::flag_file), kept as it was
//   when the file doesn't read, none for a new team;
// - an own grave's picture read from User\Graves, or the record's own
//   grave's when that file doesn't read (TeamEdit::record_grave), none for a
//   new team.
[[nodiscard]] assets::Team committed_team(const filesystem::GameFolder& folder, const TeamEdit& edit);

}  // namespace wh::game
