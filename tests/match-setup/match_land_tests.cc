// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/land.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/match_setup/match_land.hh>

#include <support/synthetic_game.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace assets = wh::assets;

constexpr std::string_view THEME = "Data\\Level\\Snow";

// A one-row picture of `width` pixels, all 0.
assets::Image blank(std::uint8_t bits, std::size_t width) {
    assets::Image picture;
    picture.bits_per_pixel = bits;
    picture.flags = bits;
    picture.width = static_cast<std::uint16_t>(width);
    picture.height = 1;
    picture.stride = ((bits * width + 7) / 8 + 3) & ~std::size_t{3};
    picture.pixels.assign(picture.stride + assets::IMAGE_SLACK, 0);
    return picture;
}

// land.dat whose one-row art paints `colours` colours, one a pixel.
std::vector<std::uint8_t> land_with(std::size_t colours, std::uint32_t theme_art_flag) {
    assets::PaletteRegistry registry(1, 255);
    assets::Land land;
    land.theme_art_flag = theme_art_flag;
    land.art = blank(8, colours);
    land.collision = blank(1, colours);
    land.mask = blank(1, colours);

    for (std::size_t colour = 0; colour < colours; ++colour) {
        land.art.pixels[colour] =
            registry.find_or_add(assets::Rgb{.red = static_cast<std::uint8_t>(colour + 1), .green = 7, .blue = 9})
                .value();
    }

    land.theme_directory = std::string(THEME);
    land.water_directory = "Data\\Water\\blue";
    return assets::write_land(land, registry).value();
}

std::string level_directory(std::size_t colours, std::uint32_t theme_art_flag) {
    return wh::match_setup::read_land_facts(land_with(colours, theme_art_flag)).value().level_directory;
}

}  // namespace

TEST_CASE("a land.dat of few colours takes its theme's art without the flag", "[setup][land]") {
    // The landscape takes it with the flag, or 0x40 colours at most in the
    // landscape's palette bank.
    CHECK(level_directory(0x40, 0) == THEME);
    CHECK(level_directory(0x41, 0).empty());
    CHECK(level_directory(0x41, 18) == THEME);
    CHECK(level_directory(1, 18) == THEME);
}

TEST_CASE("a map of the map library is read with its picture and the seed given it, or isn't there", "[setup][land]") {
    constexpr std::uint32_t SEED = 0x1234'5678;
    const wh::match_setup::test::SyntheticGame game;
    const std::vector<std::uint8_t> picture{1, 2, 3};
    game.write(wh::assets::named_map_path("Bridge"), picture);
    const auto read = wh::match_setup::read_named_map(game.folder(), "Bridge", SEED);
    CHECK(read == std::optional(wh::assets::NamedMap{.name = "Bridge", .picture = picture, .rolling_seed = SEED}));
    CHECK_FALSE(wh::match_setup::read_named_map(game.folder(), "Nowhere", SEED).has_value());
}
