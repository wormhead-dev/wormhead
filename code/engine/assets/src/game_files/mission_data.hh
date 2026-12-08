// SPDX-License-Identifier: GPL-3.0-or-later
// The mission reader's tables (mission_data.cc), private to wh-assets.
#pragma once

#include <wh/assets/game_files/mission.hh>
#include <wh/assets/text/language_ids.hh>
#include <wh/ids/weapon.hh>

#include <cstdint>
#include <span>
#include <string_view>

namespace wh::assets::mission_data {

// An Ammo_<name> or Delay_<name> key and the weapon kind it sets.
struct TeamWeaponKey {
    std::string_view name;
    ids::Weapon kind = ids::Weapon::NONE;
};

[[nodiscard]] std::span<const ids::Weapon, 69> file_weapon_kinds();
[[nodiscard]] std::span<const EventCode, 19> event_codes();
[[nodiscard]] std::span<const LanguageString, 11> team_names();
[[nodiscard]] std::span<const LanguageString, 12> worm_names();
[[nodiscard]] std::span<const LanguageString, 117> event_texts();
[[nodiscard]] std::span<const LanguageString, 49> titles();
[[nodiscard]] std::span<const LanguageString, 49> details();
[[nodiscard]] std::span<const std::string_view, 17> training_images();  // numbers 1..16
[[nodiscard]] std::span<const std::string_view, 34> mission_images();   // numbers 1..33
[[nodiscard]] std::span<const TeamWeaponKey, 69> ammo_keys();         // in the game's order
[[nodiscard]] std::span<const TeamWeaponKey, 69> delay_keys();

}  // namespace wh::assets::mission_data
