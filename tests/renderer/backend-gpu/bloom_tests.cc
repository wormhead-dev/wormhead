// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu's bloom: the coarse grid over the target, how it blurs
// and how a pixel reads it, the bright source and the add-back, and the
// bloom's place after the drop shadow in resolved().
#include <wh/renderer/gpu/bloom.hh>
#include <wh/renderer/gpu/effects.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

using wh::renderer::IndexedSurface;
using wh::renderer::Palette;
using wh::renderer::RgbaImage;
using wh::renderer::gpu::Between;
using wh::renderer::gpu::between;
using wh::renderer::gpu::Bloom;
using wh::renderer::gpu::bloom;
using wh::renderer::gpu::bloom_source;
using wh::renderer::gpu::blurred;
using wh::renderer::gpu::DropShadow;
using wh::renderer::gpu::GlowGrid;
using wh::renderer::gpu::grid_at;
using wh::renderer::gpu::grid_cells;
using wh::renderer::gpu::Layer;
using wh::renderer::gpu::LayerPlanes;
using wh::renderer::gpu::resolved;
using wh::renderer::gpu::Style;

namespace {

// A `width` by `height` picture of colour `level` and planes of the back, the
// pixels in `hud` the HUD's.
struct Picture {
    Picture(std::int32_t width, std::int32_t height, std::uint8_t level)
        : image{.width = width,
                .height = height,
                .pixels = std::vector<std::uint8_t>(static_cast<std::size_t>(width * height) * 4, level)}
        , planes(width, height) {}

    void set(std::int32_t x, std::int32_t y, std::array<std::uint8_t, 3> colour) {
        const auto at = static_cast<std::size_t>((y * image.width) + x) * 4;

        for (std::size_t channel = 0; channel < 3; ++channel) {
            image.pixels.at(at + channel) = colour.at(channel);
        }
    }

    void hud(std::int32_t x, std::int32_t y) { planes.wrote(x, y, Layer::HUD); }

    [[nodiscard]] std::uint8_t channel(std::int32_t x, std::int32_t y, std::size_t channel) const {
        return image.pixels.at((static_cast<std::size_t>((y * image.width) + x) * 4) + channel);
    }

    RgbaImage image;
    LayerPlanes planes;
};

// A grid of `columns` by `rows` cells `cell` pixels square, all none but
// the red of the cell at (column, row), `red`.
GlowGrid one_red(std::int32_t columns, std::int32_t rows, std::int32_t cell, std::int32_t column, std::int32_t row,
                 std::uint32_t red) {
    GlowGrid grid{.cell = cell,
                  .columns = columns,
                  .rows = rows,
                  .channels = std::vector<std::uint32_t>(static_cast<std::size_t>(columns * rows) * 3)};
    grid.channels.at(static_cast<std::size_t>((row * columns) + column) * 3) = red;
    return grid;
}

std::uint32_t red_of(const GlowGrid& grid, std::int32_t column, std::int32_t row) {
    return grid.channels.at(static_cast<std::size_t>((row * grid.columns) + column) * 3);
}

}  // namespace

TEST_CASE("a grid has the cells that cover the target, the last one partly", "[glow]") {
    CHECK(grid_cells(0, 4) == 0);
    CHECK(grid_cells(-3, 4) == 0);
    CHECK(grid_cells(4, 0) == 0);
    CHECK(grid_cells(1, 4) == 1);
    CHECK(grid_cells(4, 4) == 1);
    CHECK(grid_cells(5, 4) == 2);
    CHECK(grid_cells(640, 1) == 640);
}

TEST_CASE("a pixel's centre lies between two cells' centres, the edge cells standing for those past them", "[glow]") {
    // Cells of 4: the centres at 2, 6, 10.
    CHECK(between(2, 0, 4, 3) == Between{.first = 0, .second = 1, .on = 32});
    CHECK(between(5, 0, 4, 3) == Between{.first = 0, .second = 1, .on = 224});
    CHECK(between(6, 0, 4, 3) == Between{.first = 1, .second = 2, .on = 32});
    CHECK(between(0, 0, 4, 3) == Between{.first = 0, .second = 0, .on = 160});
    CHECK(between(11, 0, 4, 3) == Between{.first = 2, .second = 2, .on = 96});
    // From another origin.
    CHECK(between(7, 5, 4, 3) == Between{.first = 0, .second = 1, .on = 32});
    // Past the last centre, before the first and at no cells.
    CHECK(between(-100, 0, 4, 3) == Between{.first = 0, .second = 0, .on = 160});
    CHECK(between(100, 0, 4, 3) == Between{.first = 2, .second = 2, .on = 160});
    CHECK(between(2, 0, 0, 3) == Between{});
    CHECK(between(2, 0, 4, 0) == Between{});
    CHECK(between(2, 0, -4, 3) == Between{});
}

TEST_CASE("a grid blurs along its rows then down its columns, by a tent of its radius", "[glow]") {
    const GlowGrid grid = one_red(3, 1, 1, 1, 0, 100);
    // Across: 25, 50, 25; then down a single row, each kept 2 / 4 of.
    const GlowGrid once = blurred(grid, 1);
    CHECK(red_of(once, 0, 0) == 12);
    CHECK(red_of(once, 1, 0) == 25);
    CHECK(red_of(once, 2, 0) == 12);
    CHECK(once.cell == 1);
    CHECK(once.columns == 3);
    CHECK(once.rows == 1);
    // Radius 0 leaves it as it is; below 0 is 0.
    CHECK(blurred(grid, 0).channels == grid.channels);
    CHECK(blurred(grid, -4).channels == grid.channels);
    // Down a column, the same.
    const GlowGrid column = blurred(one_red(1, 3, 1, 0, 1, 100), 1);
    CHECK(red_of(column, 0, 0) == 12);
    CHECK(red_of(column, 0, 1) == 25);
    // A radius past the most is the most: 17 cells each way are 16.
    const GlowGrid wide = one_red(40, 40, 1, 20, 20, 65535);
    CHECK(blurred(wide, 99).channels == blurred(wide, 16).channels);
    CHECK(red_of(blurred(wide, 16), 3, 20) == 0);
    CHECK(red_of(blurred(wide, 16), 4, 20) != 0);
    // Nothing to blur.
    CHECK(blurred(GlowGrid{}, 2).channels.empty());
}

TEST_CASE("a pixel reads the grid between the centres of the cells around it", "[glow]") {
    GlowGrid grid = one_red(2, 1, 4, 1, 0, 200);
    // Before the first centre: the first cell's alone.
    CHECK(grid_at(grid, 1, 0) == std::array<std::uint32_t, 3>{0, 0, 0});
    // 96 256ths of the way to the second.
    CHECK(grid_at(grid, 3, 0) == std::array<std::uint32_t, 3>{75, 0, 0});
    CHECK(grid_at(grid, 7, 3) == std::array<std::uint32_t, 3>{200, 0, 0});
    // Down a column.
    const GlowGrid tall = one_red(1, 2, 4, 0, 1, 200);
    CHECK(grid_at(tall, 0, 3).at(0) == 75);
    // No cells, nothing.
    CHECK(grid_at(GlowGrid{}, 0, 0) == std::array<std::uint32_t, 3>{});
    CHECK(grid_at(GlowGrid{.cell = 1, .columns = 1, .rows = 0, .channels = {}}, 0, 0) ==
          std::array<std::uint32_t, 3>{});
    CHECK(grid_at(GlowGrid{.cell = 1, .columns = 0, .rows = 1, .channels = {}}, 0, 0) ==
          std::array<std::uint32_t, 3>{});
}

TEST_CASE("the bloom's source is what of the world is brighter than the threshold, a cell's mean", "[glow]") {
    Picture picture(3, 2, 0);
    picture.set(0, 0, {255, 255, 255});
    picture.set(1, 0, {210, 210, 210});
    picture.set(2, 0, {255, 0, 0});
    picture.set(0, 1, {255, 255, 255});
    picture.hud(0, 1);
    // A cell a pixel: white whole, 210 grey 10 / 55 of it, pure red under the
    // threshold, the HUD none.
    const GlowGrid each = bloom_source(picture.image, picture.planes, Bloom{.threshold = 200, .cell = 1});
    CHECK(each.columns == 3);
    CHECK(each.rows == 2);
    CHECK(red_of(each, 0, 0) == 255);
    CHECK(each.channels.at(2) == 255);
    CHECK(red_of(each, 1, 0) == 38);
    CHECK(red_of(each, 2, 0) == 0);
    CHECK(red_of(each, 0, 1) == 0);
    // Cells of 2: the sums over 4.
    const GlowGrid pairs = bloom_source(picture.image, picture.planes, Bloom{.threshold = 200, .cell = 2});
    CHECK(pairs.columns == 2);
    CHECK(pairs.rows == 1);
    CHECK(red_of(pairs, 0, 0) == (255 + 38) / 4);
    CHECK(red_of(pairs, 1, 0) == 0);
    // The threshold at most 254, the cell 1..16.
    CHECK(red_of(bloom_source(picture.image, picture.planes, Bloom{.threshold = 900, .cell = 1}), 0, 0) == 255);
    CHECK(red_of(bloom_source(picture.image, picture.planes, Bloom{.threshold = 900, .cell = 1}), 1, 0) == 0);
    CHECK(bloom_source(picture.image, picture.planes, Bloom{.cell = 0}).columns == 3);
    CHECK(bloom_source(picture.image, picture.planes, Bloom{.cell = 99}).columns == 1);
    // Planes of another size make no grid.
    Picture narrow(2, 2, 255);
    CHECK(bloom_source(picture.image, narrow.planes, Bloom{.threshold = 0}).columns == 0);
    Picture short_plane(3, 1, 255);
    CHECK(bloom_source(picture.image, short_plane.planes, Bloom{.threshold = 0}).columns == 0);
}

TEST_CASE("the bloom adds the bright part, spread, to the world around it and leaves the HUD", "[glow]") {
    Picture picture(9, 1, 100);
    picture.set(4, 0, {255, 255, 255});
    picture.hud(8, 0);
    const Bloom look{.threshold = 200, .cell = 1, .radius = 2, .strength = 256};
    bloom(picture.image, picture.planes, look);
    // The white pixel's 255 spread by a tent of 1, 2, 3, 2, 1 over 9 each
    // way, the column's 3 of 9 down its single row.
    CHECK(picture.channel(4, 0, 0) == 255);
    CHECK(picture.channel(3, 0, 0) == 100 + ((255 * 2 / 9) * 3 / 9));
    CHECK(picture.channel(2, 0, 0) == 100 + ((255 / 9) * 3 / 9));
    CHECK(picture.channel(1, 0, 0) == 100);
    // The HUD keeps its colour.
    CHECK(picture.channel(8, 0, 0) == 100);
    // Half the strength, half the glow; past the most is the most.
    Picture half(9, 1, 100);
    half.set(4, 0, {255, 255, 255});
    bloom(half.image, half.planes, Bloom{.threshold = 200, .cell = 1, .radius = 2, .strength = 128});
    CHECK(half.channel(3, 0, 0) == 100 + (((255 * 2 / 9) * 3 / 9) / 2));
    Picture most(9, 1, 100);
    most.set(4, 0, {255, 255, 255});
    bloom(most.image, most.planes, Bloom{.threshold = 200, .cell = 1, .radius = 2, .strength = 999});
    CHECK(most.channel(2, 0, 0) == 100 + (((255 / 9) * 3 / 9) * 2));
    // Nothing bright, nothing changes.
    Picture dim(9, 1, 100);
    const RgbaImage before = dim.image;
    bloom(dim.image, dim.planes, look);
    CHECK(dim.image.pixels == before.pixels);
    // A fully bright pixel saturates at 255.
    Picture saturated(9, 1, 255);
    bloom(saturated.image, saturated.planes, look);
    CHECK(saturated.channel(4, 0, 0) == 255);
    // Planes of another size leave the image as it is.
    Picture mismatched(9, 1, 100);
    Picture narrow(8, 1, 255);
    const RgbaImage unchanged = mismatched.image;
    bloom(mismatched.image, narrow.planes, look);
    CHECK(mismatched.image.pixels == unchanged.pixels);
    Picture short_plane(9, 1, 100);
    bloom(short_plane.image, LayerPlanes(9, 0), look);
    CHECK(short_plane.image.pixels == unchanged.pixels);
}

TEST_CASE("the frame takes the bloom after the drop shadow", "[glow]") {
    IndexedSurface target(6, 5);
    for (std::int32_t y = 0; y < 5; ++y) {
        target.fill_run(0, y, 6, 1);
    }

    target.put_pixel(2, 2, 2);
    LayerPlanes planes(6, 5);
    for (std::int32_t y = 0; y < 5; ++y) {
        for (std::int32_t x = 0; x < 6; ++x) {
            planes.wrote(x, y, Layer::BACK);
        }
    }

    planes.wrote(2, 2, Layer::OBJECT);
    Palette palette{};
    palette.at(1) = {.red = 40, .green = 40, .blue = 40};
    palette.at(2) = {.red = 255, .green = 255, .blue = 255};
    const Bloom look{.threshold = 128, .cell = 2, .radius = 1, .strength = 256};
    const DropShadow shadow{};
    RgbaImage expected = resolved(target, planes, palette, Style{.drop_shadow = shadow});
    bloom(expected, planes, look);
    const RgbaImage made = resolved(target, planes, palette, Style{.drop_shadow = shadow, .bloom = look});
    CHECK(made.pixels == expected.pixels);
    CHECK(made.pixels != resolved(target, planes, palette, Style{.drop_shadow = shadow}).pixels);
}
