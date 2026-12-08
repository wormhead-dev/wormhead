// SPDX-License-Identifier: GPL-3.0-or-later
// The map's indestructible border (setup/map_border.hh).
#include <wh/sim/setup/map_border.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>

using namespace wh::sim;
using namespace wh::sim::setup;

namespace {

Landscape open_land(std::int32_t width, std::int32_t height) {
    Landscape landscape;
    const auto stride = static_cast<std::size_t>(width + 31) / 32 * 4;
    landscape.mask = {.width = width,
                      .height = height,
                      .stride = stride,
                      .rows = std::vector<std::uint8_t>(stride * static_cast<std::size_t>(height))};
    landscape.clip_right = width;
    landscape.clip_bottom = height;
    return landscape;
}

bool solid(const Landscape& landscape, std::int32_t x, std::int32_t y) {
    const CollisionMask& mask = landscape.mask;
    const auto at = static_cast<std::size_t>(y) * mask.stride + static_cast<std::size_t>(x / 8);
    return ((mask.rows[at] >> (x % 8)) & 1) != 0;
}

}  // namespace

TEST_CASE("an indestructible border is an 8-pixel strip on every side, latched", "[setup][border]") {
    const auto settings = std::make_unique<SettingsBlock>();
    settings->indestructible_border = 1;
    MatchSetup setup;
    Landscape landscape = open_land(40, 20);
    apply_map_border(*settings, setup, landscape);
    CHECK(setup.has_border);
    CHECK(landscape.clip_left == 8);
    CHECK(landscape.clip_top == 8);
    CHECK(landscape.clip_right == 32);
    CHECK(landscape.clip_bottom == 12);
    CHECK(solid(landscape, 0, 10));
    CHECK(solid(landscape, 7, 10));
    CHECK_FALSE(solid(landscape, 8, 10));
    CHECK_FALSE(solid(landscape, 31, 10));
    CHECK(solid(landscape, 32, 10));
    CHECK(solid(landscape, 39, 10));
    CHECK(solid(landscape, 20, 7));
    CHECK_FALSE(solid(landscape, 20, 8));
    CHECK_FALSE(solid(landscape, 20, 11));
    CHECK(solid(landscape, 20, 12));
    CHECK(solid(landscape, 20, 19));
}

TEST_CASE("a land.dat border without the scheme's gets its top strip only", "[setup][border]") {
    const auto settings = std::make_unique<SettingsBlock>();
    MatchSetup setup;
    setup.has_border = true;
    Landscape landscape = open_land(40, 20);
    apply_map_border(*settings, setup, landscape);
    CHECK(setup.has_border);
    CHECK(landscape.clip_left == 0);
    CHECK(landscape.clip_top == 8);
    CHECK(landscape.clip_right == 40);
    CHECK(landscape.clip_bottom == 20);
    CHECK(solid(landscape, 20, 0));
    CHECK(solid(landscape, 20, 7));
    CHECK_FALSE(solid(landscape, 0, 10));
    CHECK_FALSE(solid(landscape, 20, 19));
}

TEST_CASE("a map without a border is left as it is", "[setup][border]") {
    const auto settings = std::make_unique<SettingsBlock>();
    MatchSetup setup;
    Landscape landscape = open_land(40, 20);
    const Landscape before = landscape;
    apply_map_border(*settings, setup, landscape);
    CHECK_FALSE(setup.has_border);
    CHECK(landscape == before);
}

TEST_CASE("strips past a map smaller than them are cut to the mask", "[setup][border]") {
    const auto settings = std::make_unique<SettingsBlock>();
    settings->indestructible_border = 1;
    MatchSetup setup;
    Landscape landscape = open_land(4, 4);
    apply_map_border(*settings, setup, landscape);
    CHECK(landscape.clip_right == -4);
    CHECK(landscape.clip_bottom == -4);

    for (std::int32_t y = 0; y < 4; ++y) {
        for (std::int32_t x = 0; x < 4; ++x) {
            CHECK(solid(landscape, x, y));
        }
    }

    // The mask's padding past its width stays clear.
    CHECK(landscape.mask.rows[0] == 0x0F);
}
