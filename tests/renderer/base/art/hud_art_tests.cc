// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's HUD art: the weapon panel's pictures and the teams' flags and
// gravestones.
#include <wh/renderer/art/hud_art.hh>

#include <support/image_record.hh>
#include <support/test_archive.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

using wh::assets::PaletteRegistry;
using wh::assets::Rgb;
using wh::ids::Weapon;
using wh::renderer::testing::image_record;
using wh::renderer::testing::test_archive;

namespace {

constexpr Rgb RED{200, 0, 0};
constexpr Rgb BLUE{0, 0, 200};
constexpr Rgb WHITE{0xFF, 0xFF, 0xFF};

std::vector<std::uint8_t> picture(std::uint16_t width, std::uint16_t height, Rgb colour) {
    return image_record(width, height, {colour},
                        std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height, 1));
}

struct Team {
    std::array<std::uint8_t, std::size_t{wh::renderer::FLAG_WIDTH} * wh::renderer::FLAG_HEIGHT> flag{};
    std::array<std::uint8_t, wh::renderer::TEAM_PALETTE_SIZE> flag_palette{};
    std::array<std::uint8_t, std::size_t{wh::renderer::GRAVE_WIDTH} * wh::renderer::GRAVE_HEIGHT> grave{};
    std::array<std::uint8_t, wh::renderer::TEAM_PALETTE_SIZE> grave_palette{};

    [[nodiscard]] wh::renderer::TeamPictures pictures(bool standard) const {
        return {.flag = flag,
                .flag_palette = flag_palette,
                .standard_grave = standard,
                .grave = grave,
                .grave_palette = grave_palette};
    }
};

void set_colour(std::array<std::uint8_t, wh::renderer::TEAM_PALETTE_SIZE>& palette, std::size_t index, Rgb colour) {
    palette.at(index * 3) = colour.red;
    palette.at((index * 3) + 1) = colour.green;
    palette.at((index * 3) + 2) = colour.blue;
}

}  // namespace

TEST_CASE("the weapon icons are WA.exe's 68, one per kind but 0, 69 and 70", "[hud-art]") {
    const auto icons = wh::renderer::weapon_icons();
    REQUIRE(icons.size() == 68);
    CHECK(icons.front().kind == Weapon::MAD_COW);
    CHECK(icons.front().name == "cow");
    CHECK(icons.back().kind == Weapon::LOWGRAVITY);
    std::set<Weapon> kinds;

    for (const auto& icon : icons) {
        kinds.insert(icon.kind);
    }

    CHECK(kinds.size() == 68);
    CHECK_FALSE(kinds.contains(Weapon::NONE));
    CHECK_FALSE(kinds.contains(Weapon::DOUBLE_TIME));
    CHECK_FALSE(kinds.contains(Weapon::CRATE_SHOWER));
}

TEST_CASE("the panel's pictures load into the sprites' bank, grds4 cut from logic 44", "[hud-art]") {
    const auto gfx = test_archive({{.name = "lo\\bazooka.img", .record = picture(2, 2, RED)},
                                   {.name = "hi\\bazooka.img", .record = picture(4, 4, BLUE)},
                                   {.name = "windl.img", .record = picture(3, 1, RED)},
                                   {.name = "windr.img", .record = picture(3, 1, RED)},
                                   {.name = "stopsign.img", .record = picture(5, 5, WHITE)},
                                   {.name = "grds4.img", .record = picture(100, 30, WHITE)},
                                   {.name = "grdl8.img", .record = picture(8, 8, WHITE)}});
    PaletteRegistry sprites(1, 105);
    const auto panel = wh::renderer::load_panel_art(gfx, sprites, 44);
    const auto& bazooka = panel.weapons.at(wh::ids::weapon_index(Weapon::BAZOOKA));
    CHECK(bazooka.low.value().width == 2);
    CHECK(bazooka.high.value().pixel(0, 0) == 2);  // red took 1
    CHECK_FALSE(panel.weapons.at(wh::ids::weapon_index(Weapon::GRENADE)).low.has_value());
    CHECK(panel.wind_left.has_value());
    CHECK(panel.wind_right.has_value());
    CHECK(panel.stop_sign.value().pixel(0, 0) == 3);
    const auto& cut = panel.short_girders.at(4).value();
    CHECK(cut.width == 70);
    CHECK(cut.height == 20);
    CHECK(cut.pixel(69, 19) == 3);
    CHECK_FALSE(panel.short_girders.at(0).has_value());
    CHECK(panel.long_girders.at(8).has_value());
    CHECK(panel.wind_bar.width == 181);
    CHECK(panel.wind_bar.height == 17);
    CHECK(panel.wind_bar.pixel(180, 16) == 0);

    // Before logic 44 grds4 stays whole; a missing one is cut to a blank.
    PaletteRegistry again(1, 105);
    CHECK(wh::renderer::load_panel_art(gfx, again, 43).short_girders.at(4).value().width == 100);
    const auto small = test_archive({{.name = "grds4.img", .record = picture(10, 4, RED)}});
    const auto small_cut = wh::renderer::load_panel_art(small, again, 44).short_girders.at(4).value();
    CHECK(small_cut.pixel(9, 3) != 0);
    CHECK(small_cut.pixel(10, 3) == 0);
    const auto none = test_archive({{.name = "windl.img", .record = picture(3, 1, RED)}});
    const auto blank_cut = wh::renderer::load_panel_art(none, again, 44).short_girders.at(4).value();
    CHECK(blank_cut.width == 70);
    CHECK(blank_cut.pixel(0, 0) == 0);
}

TEST_CASE("a flag is bordered with the UI's colour and matched to the sprites' colours", "[hud-art]") {
    PaletteRegistry sprites(1, 105);
    const std::uint8_t sprite_red = sprites.find_or_add(RED).value();
    const std::uint8_t sprite_blue = sprites.find_or_add(BLUE).value();
    Team team;
    set_colour(team.flag_palette, 1, Rgb{210, 10, 0});
    set_colour(team.flag_palette, 2, Rgb{0, 0, 190});
    std::fill(team.flag.begin(), team.flag.end(), std::uint8_t{1});
    team.flag.at((2 * wh::renderer::FLAG_WIDTH) + 3) = 2;
    const auto flag = wh::renderer::team_flag(team.pictures(true), sprites, 9);
    CHECK(flag.width == 20);
    CHECK(flag.pixel(0, 0) == 9);
    CHECK(flag.pixel(19, 16) == 9);
    CHECK(flag.pixel(1, 1) == sprite_red);
    CHECK(flag.pixel(3, 2) == sprite_blue);
    // A bank with no colours gives index 0.
    const PaletteRegistry empty(1, 105);
    CHECK(wh::renderer::team_flag(team.pictures(true), empty, 9).pixel(1, 1) == 0);
}

TEST_CASE("a team's own grave stands in the sprites' colours and drowns halfway to the water's", "[hud-art]") {
    PaletteRegistry sprites(1, 105);
    const std::uint8_t sprite_red = sprites.find_or_add(RED).value();
    PaletteRegistry water(106, 137);
    const std::uint8_t fill = water.find_or_add(BLUE).value();
    const std::uint8_t purple = water.find_or_add(Rgb{100, 0, 100}).value();
    const std::uint8_t dark = water.find_or_add(Rgb{100, 0, 0}).value();
    Team team;
    set_colour(team.grave_palette, 1, RED);
    team.grave.at(5) = 1;
    CHECK_FALSE(wh::renderer::team_grave(team.pictures(true), sprites, water, fill).has_value());
    const auto grave = wh::renderer::team_grave(team.pictures(false), sprites, water, fill);
    REQUIRE(grave.has_value());
    CHECK(grave.value().standing.pixel(5, 0) == sprite_red);
    CHECK(grave.value().drowned.pixel(5, 0) == purple);  // (200 + 0) / 2, (0 + 200) / 2
    CHECK(grave.value().standing.pixel(4, 0) == 0);
    CHECK(grave.value().drowned.pixel(4, 0) == 0);

    // A water colour the bank does not hold blends with black.
    for (const std::int32_t outside : {0, 120, 200}) {
        CHECK(wh::renderer::team_grave(team.pictures(false), sprites, water, outside).value().drowned.pixel(5, 0) ==
              dark);
    }
}
