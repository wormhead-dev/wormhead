// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/scheme.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_weapons.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/picture.hh>
#include <wh/rmlui/ui.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wh::app {

// The data model the scheme's weapons page (pages/scheme-weapons.rml)
// reads.
inline constexpr std::string_view SCHEME_WEAPONS_MODEL = "weapons";

// What the page shows of `scheme` with the value `shown` chosen and the
// control `lit`: `shown` ("ammo", "power", "delay" or "crates"), `about`,
// the lit tile's or switch's id ("weapon-3", "super-5", "team-weapons"), the
// value's control's ("weapon-show"), or empty, so the card and the footer
// tell about it, `lit_tile`, whether `about` is a weapon or super tile,
// `lit_off`, whether the lit tile is off, `scheme_name`, `back_hint`, the
// two switches' `team_weapons` and `super_weapons` ("On" or "Off"), and the
// tiles, `weapons` and `super_weapons_tiles`, a row each with its `id`,
// `name`, its `icon`'s source ("picture:" and its id), all four values in
// words (`ammo`, `power`, `delay`, `crates`) and as the tile shows them
// (`ammo_tile`, ...), whether its bar is `on`, and the `action` a press of
// it asks for and the `less_action` a right click does, both empty while
// it is off.
[[nodiscard]] rmlui::PageValues scheme_weapons_values(const game::MatchScheme& scheme, match_setup::WeaponValue shown,
                                                      std::string_view lit, bool over_lobby = false);

// The page's model, `icons` false. Made once, before the page shows.
[[nodiscard]] std::expected<void, std::string> add_scheme_weapons_model(rmlui::UI& ui);

// The page shows `scheme`'s weapons with the value `shown` chosen, `lit`
// lit, opened over the lobby when `over_lobby` is true.
void show_scheme_weapons(rmlui::UI& ui, const game::MatchScheme& scheme, match_setup::WeaponValue shown,
                         std::string_view lit, bool over_lobby = false);
// The page's card and footer tell about `lit`, as `about`, `lit_tile` and
// `lit_off`.
void show_lit_weapon(rmlui::UI& ui, const game::MatchScheme& scheme, std::string_view lit);

// The tiles' icons read from `program`, WA.exe's bytes (game/weapon_icons.hh):
// the pictures their tiles show, by name ("weapon-0" on, then "super-0" on),
// and how many of them read. With one missing there are none, as a gap
// would show in the tiles' line of icons.
struct WeaponIcons {
    std::vector<std::pair<std::string, rmlui::Picture>> pictures;
    std::size_t read = 0;
};

[[nodiscard]] WeaponIcons weapon_icons(std::span<const std::uint8_t> program);
// The tiles show `program`'s icons, `icons` true, once all of them read.
void show_weapon_icons(rmlui::UI& ui, std::span<const std::uint8_t> program);

// The control lit as the one with the id `focused` has the focus, `before`
// lit until then: a tile, switch or the value's control ("weapon-show")
// itself, none for another control, as a tab, and still `before` while none
// has the focus, as when the pointer left a tile for the footer.
[[nodiscard]] std::string lit_weapon(std::string_view focused, std::string_view before);

// A change the page asks of the scheme: a weapon's chosen value stepped, or
// a switch turned.
using SchemeWeaponTile = std::variant<assets::SchemeWeapon, assets::SchemeSuperWeapon>;

struct WeaponStep {
    SchemeWeaponTile tile{};
    match_setup::StepWay way{};

    bool operator==(const WeaponStep&) const = default;
};

enum class WeaponSwitch : std::uint8_t {
    TEAM_WEAPONS,
    SUPER_WEAPONS,
};

using WeaponChange = std::variant<WeaponStep, WeaponSwitch>;

// The change an action asks for: "weapons:more:" and a tile's id
// ("weapon-3", "super-5"), as a press of the tile asks, or "weapons:less:"
// and its id, as a right click on it does; "weapons:more", Y's, or
// "weapons:less", X's, of the tile `lit`, the id of the lit control;
// "weapons:team" or "weapons:super". None for any other action, or a tile
// that isn't one.
[[nodiscard]] std::optional<WeaponChange> weapon_change(std::string_view action, std::string_view lit);

// The scheme after the change, unless it is a step of a bar that is off:
// whether it changed.
bool change_weapons(game::MatchScheme& scheme, const WeaponChange& change, match_setup::WeaponValue shown);

// The value an action chooses, `shown` chosen until then: "weapons:show:"
// and its name, as a click on its key does, or "weapons:next-value", the one
// after `shown`, going round, as a middle click on a tile does, or
// "weapons:previous-value", the one before it. None for any other action.
[[nodiscard]] std::optional<match_setup::WeaponValue> weapon_value_chosen(std::string_view action,
                                                                          match_setup::WeaponValue shown);

}  // namespace wh::app
