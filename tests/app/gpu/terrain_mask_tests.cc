// SPDX-License-Identifier: GPL-3.0-or-later
// Which map terrain a frame hands over can be read as a mask. The mask's
// uploads are checked through the presenter (presenter_tests.cc), which needs
// a GPU.
#include <colour/terrain_mask.hh>

#include <wh/renderer/gpu/effects.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

using wh::gpu::has_sky_terrain;
using wh::renderer::gpu::SkyTerrain;

namespace {

SkyTerrain terrain(std::span<const std::uint8_t> pixels, std::int32_t width, std::int32_t height, std::int32_t stride) {
    return {.pixels = pixels,
            .width = width,
            .height = height,
            .stride = stride,
            .revision = 1,
            .left = 0,
            .top = 0,
            .dirty = std::nullopt};
}

}  // namespace

TEST_CASE("a terrain mask is usable when its bytes hold every row of the map", "[gpu]") {
    // Three rows of four map pixels in rows of six bytes: the last row needs
    // only its four.
    const std::vector<std::uint8_t> pixels(16, 1);
    CHECK(has_sky_terrain(terrain(pixels, 4, 3, 6)));
    CHECK(has_sky_terrain(terrain(pixels, 4, 4, 4)));
    CHECK_FALSE(has_sky_terrain(terrain(std::span(pixels).first(15), 4, 3, 6)));
    CHECK_FALSE(has_sky_terrain(terrain(pixels, 4, 5, 4)));
}

TEST_CASE("a frame without a map, or with rows shorter than the map is wide, has no terrain mask", "[gpu]") {
    const std::vector<std::uint8_t> pixels(16, 1);
    CHECK_FALSE(has_sky_terrain(SkyTerrain{}));
    CHECK_FALSE(has_sky_terrain(terrain(pixels, 0, 4, 4)));
    CHECK_FALSE(has_sky_terrain(terrain(pixels, 4, 0, 4)));
    CHECK_FALSE(has_sky_terrain(terrain(pixels, 4, 4, 3)));
    CHECK_FALSE(has_sky_terrain(terrain(pixels, -4, -4, 4)));
}
