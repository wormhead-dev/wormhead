// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/world_raster.hh>
#include <world_ops.hh>

#include <wh/game/world/draw_backend.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>

using wh::game::DrawBackend;
using wh::game::WorldPixels;
using wh::game::WorldRaster;
using wh::game::testing::pixels_of;
using wh::renderer::ClipRect;
using wh::renderer::IndexedSurface;

namespace {

constexpr std::int32_t WIDTH = 8;
constexpr std::int32_t HEIGHT = 6;
constexpr std::uint8_t DRAWN = 7;
constexpr ClipRect WHOLE{.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT};
constexpr ClipRect CORNER{.left = 0, .top = 0, .right = 2, .bottom = 2};

bool filled_with(const IndexedSurface& surface, std::uint8_t index) {
    return std::ranges::all_of(surface.pixels(), [index](std::uint8_t pixel) { return pixel == index; });
}

}  // namespace

TEST_CASE("a world the CPU draws, resized to the size it is, keeps its pixels and is clipped to itself again") {
    WorldRaster raster(DrawBackend::CPU, WIDTH, HEIGHT);
    raster.fill(WHOLE, DRAWN);
    raster.set_clip(CORNER);

    raster.resize(WIDTH, HEIGHT);

    CHECK(raster.clip() == WHOLE);
    CHECK(filled_with(pixels_of(raster.take()), DRAWN));
}

TEST_CASE("a world the CPU draws, resized to another size, draws on a new surface, all 0") {
    WorldRaster raster(DrawBackend::CPU, WIDTH, HEIGHT);
    raster.fill(WHOLE, DRAWN);

    raster.resize(WIDTH + 1, HEIGHT);

    const WorldPixels drawn = raster.take();
    const IndexedSurface& pixels = pixels_of(drawn);
    CHECK(pixels.width() == WIDTH + 1);
    CHECK(pixels.height() == HEIGHT);
    CHECK(filled_with(pixels, 0));
}
