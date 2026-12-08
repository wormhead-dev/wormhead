// SPDX-License-Identifier: GPL-3.0-or-later
// wh::game::weapon_icon: the Weapon Options screen's icons, from a made-up
// program's bitmap resources by each weapon's id.
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/program/program_bitmap.hh>
#include <wh/game/menu/menu_icon.hh>
#include <wh/game/schemes/weapon_icons.hh>

#include <support/bytes_builder.hh>
#include <support/paletted_bmp.hh>
#include <support/program_file.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using wh::assets::Rgb;
using wh::assets::SchemeSuperWeapon;
using wh::assets::SchemeWeapon;
using wh::assets::test::Bytes;
using wh::assets::test::paletted_bmp;
using wh::assets::test::program_file;
using wh::assets::test::ProgramBitmap;
using wh::game::weapon_icon;
using wh::game::WEAPON_ICON_SIDE;

namespace {

constexpr std::size_t COLOURS = 256;
constexpr std::size_t RGBA = 4;
constexpr std::uint8_t FILL = 7;
constexpr std::uint8_t SEE_THROUGH = 0;
// The Bazooka's resource, the Mole Bomb's, Armageddon's and Freeze's.
constexpr std::uint32_t BAZOOKA = 139;
constexpr std::uint32_t MOLE_BOMB = 191;
constexpr std::uint32_t ARMAGEDDON = 337;
constexpr std::uint32_t FREEZE = 336;

using Palette = std::array<Rgb, COLOURS>;

Palette icon_palette() {
    Palette palette{};
    for (std::size_t index = 0; index < COLOURS; ++index) {
        const auto level = static_cast<std::uint8_t>(index);
        palette[index] = Rgb{.red = level, .green = static_cast<std::uint8_t>(0xFF - level), .blue = 0x40};
    }

    return palette;
}

// An icon's resource: the BMP without its file header, its top left pixel
// `corner` and the rest FILL.
Bytes icon_resource(std::int32_t side, std::uint8_t corner) {
    const Bytes file = paletted_bmp(side, side, icon_palette(), FILL, corner);
    return {file.begin() + static_cast<std::ptrdiff_t>(wh::assets::BMP_FILE_HEADER_SIZE), file.end()};
}

}  // namespace

TEST_CASE("a weapon's icon is the program's bitmap of its tile, drawn through its own colours", "[app]") {
    const std::vector<ProgramBitmap> bitmaps{
        {.id = BAZOOKA, .bytes = icon_resource(WEAPON_ICON_SIDE, SEE_THROUGH)},
        {.id = MOLE_BOMB, .bytes = icon_resource(WEAPON_ICON_SIDE, FILL)},
        {.id = ARMAGEDDON, .bytes = icon_resource(WEAPON_ICON_SIDE, 1)},
        {.id = FREEZE, .bytes = icon_resource(WEAPON_ICON_SIDE + 1, 1)},
    };
    const Bytes program = program_file(bitmaps);

    const auto read = weapon_icon(program, SchemeWeapon::BAZOOKA);
    REQUIRE(read.has_value());
    const wh::game::MenuIcon& bazooka = read.value();
    CHECK(bazooka.width == WEAPON_ICON_SIDE);
    CHECK(bazooka.height == WEAPON_ICON_SIDE);
    REQUIRE(bazooka.rgba.size() == static_cast<std::size_t>(WEAPON_ICON_SIDE * WEAPON_ICON_SIDE) * RGBA);
    // Index 0, the top left, is see-through; the rest is its colour.
    CHECK(bazooka.rgba[3] == 0);
    const Rgb fill = icon_palette()[FILL];
    CHECK(bazooka.rgba[RGBA] == fill.red);
    CHECK(bazooka.rgba[RGBA + 1] == fill.green);
    CHECK(bazooka.rgba[RGBA + 2] == fill.blue);
    CHECK(bazooka.rgba[RGBA + 3] == 0xFF);

    CHECK(weapon_icon(program, SchemeWeapon::MOLE_BOMB).has_value());
    const auto armageddon = weapon_icon(program, SchemeSuperWeapon::ARMAGEDDON);
    REQUIRE(armageddon.has_value());
    CHECK(armageddon.value().rgba[0] == icon_palette()[1].red);

    // Not 32 x 32, not in the program, or a utility the screen has no tile
    // for: none.
    CHECK_FALSE(weapon_icon(program, SchemeSuperWeapon::FREEZE).has_value());
    CHECK_FALSE(weapon_icon(program, SchemeWeapon::GRENADE).has_value());
    CHECK_FALSE(weapon_icon(program, SchemeWeapon::JET_PACK).has_value());
    CHECK_FALSE(weapon_icon(Bytes{}, SchemeWeapon::BAZOOKA).has_value());
}

TEST_CASE("an icon whose pixels go past its colour table, or that doesn't read, is none", "[app]") {
    // Two colours in the table and a pixel of index 7.
    Bytes resource = icon_resource(WEAPON_ICON_SIDE, SEE_THROUGH);
    wh::assets::test::put_u32(resource, 32, 2);
    const std::vector<ProgramBitmap> short_table{{.id = BAZOOKA, .bytes = resource}};
    CHECK_FALSE(weapon_icon(program_file(short_table), SchemeWeapon::BAZOOKA).has_value());

    const std::vector<ProgramBitmap> not_bmp{{.id = BAZOOKA, .bytes = Bytes{1, 2, 3}}};
    CHECK_FALSE(weapon_icon(program_file(not_bmp), SchemeWeapon::BAZOOKA).has_value());
}
