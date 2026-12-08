// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/scheme.hh>
#include <wh/game/menu/menu_icon.hh>

#include <cstdint>
#include <optional>
#include <span>

namespace wh::game {

// The side of a weapon's icon on WA's Weapon Options screen, in pixels.
inline constexpr std::int32_t WEAPON_ICON_SIDE = 32;

// A weapon's icon as WA's Weapon Options screen shows it: a bitmap resource of
// WA.exe's own, `program`'s bytes, 32 x 32 at 8 bits, its indices drawn raw
// with index 0 see-through. Its colours are its own colour table's, which 55 of
// the 58 share and the rest differ from only where the editor's palette
// decides. None for a weapon the screen has no tile for (the utilities), or
// when the resource doesn't read or isn't 32 x 32.
[[nodiscard]] std::optional<MenuIcon> weapon_icon(std::span<const std::uint8_t> program, assets::SchemeWeapon weapon);
[[nodiscard]] std::optional<MenuIcon> weapon_icon(std::span<const std::uint8_t> program,
                                                  assets::SchemeSuperWeapon weapon);

}  // namespace wh::game
