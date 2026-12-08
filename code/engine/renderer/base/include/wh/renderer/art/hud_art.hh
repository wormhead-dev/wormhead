// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's HUD art, as the game builds it while a match loads, after the
// water's fill colour:
// - the weapon panel's pictures: each weapon's low and high
//   resolution icon, the wind arrows, the stop sign and the girders, all in
//   the sprites' bank, and the wind bar's blank picture;
// - each team's flag and gravestone, the team file's pictures matched
//   to the colours the banks already hold.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/ids/weapon.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace wh::renderer {

struct WeaponIcon {
    ids::Weapon kind = ids::Weapon::NONE;
    std::string_view name{};  // lo\<name>.img and hi\<name>.img
};

// The game's table of weapon panel pictures, in its order (kinds 0, 69 and 70
// have none).
[[nodiscard]] std::span<const WeaponIcon> weapon_icons();

inline constexpr std::size_t GIRDER_COUNT = 9;

struct WeaponIconPictures {
    std::optional<assets::Image> low{};
    std::optional<assets::Image> high{};
};

struct PanelArt {
    std::array<WeaponIconPictures, ids::WEAPON_COUNT> weapons{};  // by kind
    std::optional<assets::Image> wind_left{};   // windl.img
    std::optional<assets::Image> wind_right{};  // windr.img
    std::optional<assets::Image> stop_sign{};   // stopsign.img
    std::array<std::optional<assets::Image>, GIRDER_COUNT> short_girders{};  // grds0.img to grds8.img
    std::array<std::optional<assets::Image>, GIRDER_COUNT> long_girders{};   // grdl0.img to grdl8.img
    assets::Image wind_bar{};  // 181 by 17, drawn into every frame
};

// The weapon panel's pictures from `gfx` into `sprites`. From logic 44 on
// grds4.img is cut to its top left 70 by 20 (a missing one becomes a blank 70
// by 20).
[[nodiscard]] PanelArt load_panel_art(const assets::DirArchive& gfx, assets::PaletteRegistry& sprites,
                                      std::int32_t logic_version);

inline constexpr std::uint16_t FLAG_WIDTH = 20;
inline constexpr std::uint16_t FLAG_HEIGHT = 17;
inline constexpr std::uint16_t GRAVE_WIDTH = 24;
inline constexpr std::uint16_t GRAVE_HEIGHT = 32;
inline constexpr std::size_t TEAM_PALETTE_SIZE = std::size_t{256} * 3;

// A team file's flag and gravestone: rows of indices into its own palettes
// of 256 RGB triples.
struct TeamPictures {
    std::span<const std::uint8_t, std::size_t{FLAG_WIDTH} * FLAG_HEIGHT> flag;
    std::span<const std::uint8_t, TEAM_PALETTE_SIZE> flag_palette;
    bool standard_grave = true;  // the team draws a stock gravestone
    std::span<const std::uint8_t, std::size_t{GRAVE_WIDTH} * GRAVE_HEIGHT> grave;
    std::span<const std::uint8_t, TEAM_PALETTE_SIZE> grave_palette;
};

// A team's flag: filled with `border` (the UI's entry 8), its inner 18 by 15
// the nearest colours of `sprites`.
[[nodiscard]] assets::Image team_flag(const TeamPictures& team, const assets::PaletteRegistry& sprites,
                                      std::uint8_t border);

struct TeamGrave {
    assets::Image standing{};  // in the sprites' colours
    assets::Image drowned{};   // each colour halfway to the water's, in the water's
};

// A team's own gravestone; nothing for a stock one. Index 0 stays clear.
// `water_colour` is fill.img's index in `water` (black when it holds none).
[[nodiscard]] std::optional<TeamGrave> team_grave(const TeamPictures& team, const assets::PaletteRegistry& sprites,
                                                  const assets::PaletteRegistry& water, std::int32_t water_colour);

}  // namespace wh::renderer
