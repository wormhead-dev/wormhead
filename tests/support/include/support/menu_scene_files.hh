// SPDX-License-Identifier: GPL-3.0-or-later
// A game folder's files for the menu's scene (game::MenuScene), for the app's
// tests: Gfx0.dir with the three cloud sprites, each a solid block in one
// colour, and the -Beach theme's Level.dir with a gradient.img of two
// colours, top half and bottom half.
#pragma once

#include <wh/assets/pictures/rgb.hh>

#include <support/archive_builder.hh>
#include <support/level_archive_builder.hh>
#include <support/sprite_record.hh>
#include <support/synthetic_game.hh>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace wh::testing {

inline constexpr std::string_view MENU_GFX_ARCHIVE = "DATA\\Gfx\\Gfx0.dir";
inline constexpr std::string_view MENU_THEME_LEVEL = "DATA\\Level\\-Beach\\Level.dir";

// The gradient's two halves, and the clouds' one colour (sprite_record's
// first).
inline constexpr assets::Rgb MENU_SKY_TOP{.red = 20, .green = 40, .blue = 120};
inline constexpr assets::Rgb MENU_SKY_BOTTOM{.red = 200, .green = 150, .blue = 90};
inline constexpr assets::Rgb MENU_CLOUD{.red = 1, .green = 7, .blue = 13};

inline constexpr std::uint16_t MENU_GRADIENT_WIDTH = 8;
inline constexpr std::uint16_t MENU_GRADIENT_HEIGHT = 64;
inline constexpr std::int16_t MENU_CLOUD_WIDTH = 16;
inline constexpr std::int16_t MENU_CLOUD_HEIGHT = 8;

inline std::vector<std::uint8_t> menu_cloud_sprite() {
    const std::vector<std::uint8_t> solid(static_cast<std::size_t>(MENU_CLOUD_WIDTH) * MENU_CLOUD_HEIGHT, 1);
    return renderer::testing::sprite_record(
        MENU_CLOUD_WIDTH, MENU_CLOUD_HEIGHT,
        {{.left = 0, .top = 0, .right = MENU_CLOUD_WIDTH, .bottom = MENU_CLOUD_HEIGHT, .pixels = solid}});
}

inline std::vector<assets::test::ArchiveRecord> menu_gfx_records() {
    return {
        {"clouds.spr", menu_cloud_sprite()}, {"cloudm.spr", menu_cloud_sprite()}, {"cloudl.spr", menu_cloud_sprite()}};
}

inline std::vector<assets::test::ArchiveRecord> menu_level_records() {
    const auto half = [](std::uint16_t /*x*/, std::uint16_t y) {
        return y < MENU_GRADIENT_HEIGHT / 2 ? std::uint8_t{1} : std::uint8_t{2};
    };
    return {{"gradient.img", assets::test::palette_picture(MENU_GRADIENT_WIDTH, MENU_GRADIENT_HEIGHT,
                                                           {MENU_SKY_TOP, MENU_SKY_BOTTOM}, half)}};
}

// The scene's files in `game`'s folder.
inline void install_menu_scene_files(const match_setup::test::SyntheticGame& game) {
    game.archive(MENU_GFX_ARCHIVE, menu_gfx_records());
    game.archive(MENU_THEME_LEVEL, menu_level_records());
}

}  // namespace wh::testing
