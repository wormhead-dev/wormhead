// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/schemes/weapon_icons.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/pictures/bmp.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/program/program_bitmap.hh>
#include <wh/game/menu/menu_icon.hh>
#include <wh/ids/weapon.hh>
#include <wh/ids/weapon_icons.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace wh::game {

namespace {

using assets::SchemeSuperWeapon;
using assets::SchemeWeapon;

constexpr std::uint8_t SEE_THROUGH = 0;
constexpr std::uint8_t OPAQUE = 0xFF;
constexpr std::size_t RGBA = 4;

// Resource `resource` of `program` as an icon, none unless it reads as one.
std::optional<MenuIcon> icon_of(std::span<const std::uint8_t> program, std::uint32_t resource) {
    const auto bitmap = assets::program_bitmap(program, resource);
    if (!bitmap) {
        return std::nullopt;
    }

    const auto picture = assets::read_bmp(assets::bmp_file_of(*bitmap), assets::BmpReader::WA);
    if (!picture || picture->width != WEAPON_ICON_SIDE || picture->height != WEAPON_ICON_SIDE) {
        return std::nullopt;
    }

    MenuIcon icon{.width = picture->width, .height = picture->height, .rgba = {}};
    icon.rgba.reserve(picture->pixels.size() * RGBA);
    for (const std::uint8_t index : picture->pixels) {
        if (index >= picture->colour_table.size()) {
            return std::nullopt;
        }

        const assets::Rgb& colour = picture->colour_table[index];
        icon.rgba.insert(icon.rgba.end(),
                         {colour.red, colour.green, colour.blue, index == SEE_THROUGH ? SEE_THROUGH : OPAQUE});
    }

    return icon;
}

// The icon of kind `kind`, none for a kind without one.
std::optional<MenuIcon> kind_icon(std::span<const std::uint8_t> program, ids::Weapon kind) {
    const auto resource = ids::weapon_icon_resource(kind);
    return resource ? icon_of(program, *resource) : std::nullopt;
}

}  // namespace

std::optional<MenuIcon> weapon_icon(std::span<const std::uint8_t> program, SchemeWeapon weapon) {
    return kind_icon(program, assets::weapon_kind(weapon));
}

std::optional<MenuIcon> weapon_icon(std::span<const std::uint8_t> program, SchemeSuperWeapon weapon) {
    return kind_icon(program, assets::weapon_kind(weapon));
}

}  // namespace wh::game
