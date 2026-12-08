// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/menu/menu_icon.hh>
#include <wh/game/teams/own_grave.hh>
#include <wh/game/teams/team_edit.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::game {

// A grave's picture in the Team editor: the room every grave of the match
// stands in, its foot on the bottom row and centred.
inline constexpr std::int32_t GRAVE_ICON_WIDTH = 30;
inline constexpr std::int32_t GRAVE_ICON_HEIGHT = 33;

// The side of a special weapon's picture in the Team editor.
inline constexpr std::int32_t SPECIAL_WEAPON_ICON_SIDE = 64;

// The special weapon's picture from the file WA's Team editor shows:
// Graphics\CreateTeam\Specials\sw1.bmp to sw8.bmp, 68 x 68, read by WA's own
// reader with no palette, so its indices are drawn raw through the editor's
// palette, Graphics\CreateTeam\speech.bmp's. WA shows the whole file, a weapon
// on a black field in a grey frame two pixels wide. The picture here is what is
// inside the frame, see-through where the black field shows, as the grave's is
// round its grave. None when either file doesn't read.
[[nodiscard]] std::optional<MenuIcon> special_weapon_icon(const filesystem::GameFolder& folder,
                                                          assets::TeamWeapon weapon);

// The pictures of the six built-in graves, Gravestone 1's first.
using BuiltInGraveIcons = std::array<std::optional<MenuIcon>, static_cast<std::size_t>(BUILT_IN_GRAVES)>;

// The built-in graves as the match draws them: the first frame of
// grave1.spr to grave6.spr in Gfx0.dir, in its own colours, see-through
// where the match's is. Gfx0.dir is read once for the six. None for a grave
// Gfx0.dir doesn't have.
[[nodiscard]] BuiltInGraveIcons built_in_grave_icons(const filesystem::GameFolder& folder);

// The team's grave: one of `built_in`, or its own, the picture the team
// keeps, see-through where the match's is. That picture is drawn in its own
// colours, where the match draws each in the nearest colour its sprites
// have. None for a grave past the sixth, or one below zero with no picture
// of its own.
[[nodiscard]] std::optional<MenuIcon> grave_icon(const BuiltInGraveIcons& built_in, const assets::Team& team);

}  // namespace wh::game
