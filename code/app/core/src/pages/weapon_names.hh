// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/team.hh>

#include <string_view>

namespace wh::app {

// A scheme's weapon as the pages name it.
[[nodiscard]] std::string_view scheme_weapon_name(assets::SchemeWeapon weapon);
// A super weapon as the pages name it.
[[nodiscard]] std::string_view super_weapon_name(assets::SchemeSuperWeapon weapon);
// The scheme's weapon a team's own weapon is.
[[nodiscard]] assets::SchemeWeapon scheme_weapon_of(assets::TeamWeapon weapon);

}  // namespace wh::app
