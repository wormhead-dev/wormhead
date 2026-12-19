// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu's bloom: the coarse grid over the target, how it blurs
// and how a pixel reads it, the bright source and the add-back, and the
// bloom's place at the end of resolved().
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
using wh::renderer::gpu::Blend;
using wh::renderer::gpu::Bloom;
using wh::renderer::gpu::bloom;
using wh::renderer::gpu::bloom_source;
using wh::renderer::gpu::blurred;
using wh::renderer::gpu::DropShadow;
using wh::renderer::gpu::EffectInputs;
using wh::renderer::gpu::GlowGrid;
using wh::renderer::gpu::grid_at;
using wh::renderer::gpu::grid_cells;
using wh::renderer::gpu::Layer;
using wh::renderer::gpu::LayerPlanes;
using wh::renderer::gpu::Lighting;
using wh::renderer::gpu::Particle;
using wh::renderer::gpu::Particles;
using wh::renderer::gpu::resolved;
using wh::renderer::gpu::Style;

namespace {

// A `width` by `height` picture of colour `level` and planes of the back, the
// pixels in `hud` the HUD's.
struct Picture {
    Picture(std::int32_t width, std::int32_t height, std::uint8_t level)
        : image{.width = width,
                .height = height,
                .pixels =
                    [&] {
                        std::vector<std::uint8_t> pixels(
                            static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 255);
                        for (std::size_t at = 0; at < pixels.size(); at += 4) {
                            pixels.at(at) = level;
                            pixels.at(at + 1) = level;
                            pixels.at(at + 2) = level;
                        }
                        return pixels;
                    }()}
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

TEST_CASE("a grid has the cells that cover the target, the last one partly", "[effects]") {
    CHECK(grid_cells(0, 4) == 0);
    CHECK(grid_cells(-3, 4) == 0);
    CHECK(grid_cells(4, 0) == 0);
    CHECK(grid_cells(1, 4) == 1);
    CHECK(grid_cells(4, 4) == 1);
    CHECK(grid_cells(5, 4) == 2);
    CHECK(grid_cells(640, 1) == 640);
}

TEST_CASE("a pixel's centre lies between two cells' centres, the edge cells standing for those past them",
          "[effects]") {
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

TEST_CASE("a grid blurs along its rows then down its columns, by a tent of its radius", "[effects]") {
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
    // The lower left becomes 4 along its row, then gives 1 to the upper
    // left. Going down first truncates both upper cells to 1, giving 0.
    const GlowGrid uneven{.cell = 1, .columns = 2, .rows = 2, .channels = {0, 0, 0, 0, 0, 0, 5, 0, 0, 6, 0, 0}};
    CHECK(red_of(blurred(uneven, 1), 0, 0) == 1);
    // A radius past the most is the most: 17 cells each way are 16.
    const GlowGrid wide = one_red(40, 40, 1, 20, 20, 65535);
    CHECK(blurred(wide, 99).channels == blurred(wide, 16).channels);
    CHECK(red_of(blurred(wide, 16), 3, 20) == 0);
    CHECK(red_of(blurred(wide, 16), 4, 20) != 0);
    // Nothing to blur.
    CHECK(blurred(GlowGrid{}, 2).channels.empty());
}

TEST_CASE("a pixel reads the grid between the centres of the cells around it", "[effects]") {
    GlowGrid grid = one_red(2, 1, 4, 1, 0, 200);
    // Before the first centre: the first cell's alone.
    CHECK(grid_at(grid, 1, 0) == std::array<std::uint32_t, 3>{0, 0, 0});
    // 96 256ths of the way to the second.
    CHECK(grid_at(grid, 3, 0) == std::array<std::uint32_t, 3>{75, 0, 0});
    CHECK(grid_at(grid, 7, 3) == std::array<std::uint32_t, 3>{200, 0, 0});
    // Down a column.
    const GlowGrid tall = one_red(1, 2, 4, 0, 1, 200);
    CHECK(grid_at(tall, 0, 3).at(0) == 75);
    // All four cells around a pixel, weighed on both axes: (160/256,
    // 96/256) across and down, truncated after the whole sum.
    const GlowGrid square{.cell = 4, .columns = 2, .rows = 2, .channels = {100, 0, 0, 200, 0, 0, 300, 0, 0, 400, 0, 0}};
    CHECK(grid_at(square, 3, 3) == std::array<std::uint32_t, 3>{212, 0, 0});
    // No cells, nothing: no dimensions or a non-positive cell.
    CHECK(grid_at(GlowGrid{}, 0, 0) == std::array<std::uint32_t, 3>{});
    CHECK(grid_at(GlowGrid{.cell = 1, .columns = 1, .rows = 0, .channels = {}}, 0, 0) ==
          std::array<std::uint32_t, 3>{});
    CHECK(grid_at(GlowGrid{.cell = 1, .columns = 0, .rows = 1, .channels = {}}, 0, 0) ==
          std::array<std::uint32_t, 3>{});
    CHECK(grid_at(GlowGrid{.cell = 0, .columns = 1, .rows = 1, .channels = {200, 0, 0}}, 0, 0) ==
          std::array<std::uint32_t, 3>{});
    CHECK(grid_at(GlowGrid{.cell = -4, .columns = 1, .rows = 1, .channels = {200, 0, 0}}, 0, 0) ==
          std::array<std::uint32_t, 3>{});
}

TEST_CASE("the bloom's source weighs each channel by its luma and a partial cell still has its full area",
          "[effects]") {
    Picture weights(3, 1, 0);
    weights.set(0, 0, {255, 0, 0});
    weights.set(1, 0, {0, 255, 0});
    weights.set(2, 0, {0, 0, 255});
    const GlowGrid made = bloom_source(weights.image, weights.planes, Bloom{.threshold = 0, .cell = 1});
    // Luma weights 77, 150 and 29: 76, 149 and 28 (all whole); at threshold
    // 0 each channel's own brightness is that luma when its channel is 255.
    CHECK(made.channels.at(0) == 76);
    CHECK(made.channels.at(4) == 149);
    CHECK(made.channels.at(8) == 28);

    // A 3x1 image at cell 2 has a second cell two pixels square, holding one
    // white pixel: 255 over 2 * 2, not over the pixels the cell covers.
    Picture part(3, 1, 0);
    part.set(2, 0, {255, 255, 255});
    const GlowGrid cell2 = bloom_source(part.image, part.planes, Bloom{.threshold = 200, .cell = 2});
    CHECK(cell2.columns == 2);
    CHECK(cell2.rows == 1);
    CHECK(red_of(cell2, 1, 0) == 63);

    // Luma exactly at the threshold does not glow; one below it does.
    Picture edge(1, 1, 200);
    CHECK(bloom_source(edge.image, edge.planes, Bloom{.threshold = 200, .cell = 1}).channels.at(0) == 0);
    CHECK(bloom_source(edge.image, edge.planes, Bloom{.threshold = 199, .cell = 1}).channels.at(0) == 3);

    // A 1x1 target still gets its cell, and an empty target has none.
    Picture tiny(1, 1, 0);
    tiny.set(0, 0, {255, 255, 255});
    const GlowGrid one = bloom_source(tiny.image, tiny.planes, Bloom{.threshold = 200, .cell = 4});
    CHECK(one.columns == 1);
    CHECK(one.rows == 1);
    CHECK(red_of(one, 0, 0) == 15);
    Picture none(0, 0, 0);
    const GlowGrid empty = bloom_source(none.image, none.planes, Bloom{.threshold = 0, .cell = 1});
    CHECK(empty.columns == 0);
    CHECK(empty.rows == 0);
    CHECK(empty.channels.empty());
    bloom(none.image, none.planes, Bloom{});
}

TEST_CASE("the bloom leaves front pixels, readable marks, the HUD and alpha alone", "[effects]") {
    Picture picture(3, 3, 100);
    picture.set(1, 1, {255, 255, 255});
    picture.planes.wrote(0, 1, Layer::FRONT);
    picture.planes.wrote(2, 1, Layer::READABLE);
    picture.hud(1, 0);
    picture.image.pixels.at(31) = 77;  // Alpha of the world neighbour at (1, 2).
    bloom(picture.image, picture.planes, Bloom{.threshold = 200, .cell = 1, .radius = 1, .strength = 256});
    for (std::size_t channel = 0; channel < 3; ++channel) {
        CHECK(picture.channel(0, 1, channel) == 100);
        CHECK(picture.channel(2, 1, channel) == 100);
        CHECK(picture.channel(1, 0, channel) == 100);
        // The world neighbour is the same distance from the same source.
        CHECK(picture.channel(1, 2, channel) == 131);
    }
    CHECK(picture.channel(2, 1, 3) == 255);
    CHECK(picture.channel(1, 2, 3) == 77);
}

TEST_CASE("the bloom's source is what of the world is brighter than the threshold, a cell's mean", "[effects]") {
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

TEST_CASE("the bloom adds the bright part, spread, to the world around it and leaves the HUD", "[effects]") {
    Picture picture(9, 1, 100);
    picture.set(4, 0, {255, 255, 255});
    picture.hud(5, 0);
    const Bloom look{.threshold = 200, .cell = 1, .radius = 2, .strength = 256};
    bloom(picture.image, picture.planes, look);
    // The white pixel's 255 spread by a tent of 1, 2, 3, 2, 1 over 9 each
    // way, the column's 3 of 9 down its single row.
    CHECK(picture.channel(4, 0, 0) == 255);
    CHECK(picture.channel(3, 0, 0) == 100 + ((255 * 2 / 9) * 3 / 9));
    CHECK(picture.channel(2, 0, 0) == 100 + ((255 / 9) * 3 / 9));
    CHECK(picture.channel(1, 0, 0) == 100);
    // The HUD keeps its colour.
    CHECK(picture.channel(5, 0, 0) == 100);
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

TEST_CASE("the frame takes the bloom after the drop shadow", "[effects]") {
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

TEST_CASE("the bloom sees the lit world and the particles over it", "[effects]") {
    IndexedSurface target(6, 5);
    for (std::int32_t y = 0; y < 5; ++y) {
        target.fill_run(0, y, 6, 1);
    }

    LayerPlanes planes(6, 5);
    Palette palette{};
    palette.at(1) = {.red = 120, .green = 120, .blue = 120};
    const EffectInputs inputs{.lights = {{.x = 1, .y = 1, .radius = 2}},
                              .particles = {{.x = (4 * 16) + 8, .y = (3 * 16) + 8}}};
    Style style{.lighting = Lighting{.back_share = 256, .most = 512}, .particles = Particles{}};
    const RgbaImage without_bloom = resolved(target, planes, palette, style, inputs);

    const Bloom look{.threshold = 128, .cell = 2, .radius = 1, .strength = 256};
    RgbaImage expected = without_bloom;
    bloom(expected, planes, look);
    style.bloom = look;
    CHECK(resolved(target, planes, palette, style, inputs).pixels == expected.pixels);
    CHECK(expected.pixels != without_bloom.pixels);
}

TEST_CASE("lighting past full white reaches the bloom before the picture is capped", "[effects]") {
    IndexedSurface target(3, 1);
    target.fill_run(0, 0, 3, 1);
    target.put_pixel(1, 0, 2);
    LayerPlanes planes(3, 1);
    Palette palette{};
    palette.at(2) = {.red = 255, .green = 100, .blue = 0};
    const EffectInputs inputs{.lights = {{.x = 1, .y = 0, .radius = 1}}};
    Style style{.lighting = Lighting{.ambient = {256, 256, 256}, .back_share = 256, .most = 512}};
    const std::vector<std::uint8_t> capped{0, 0, 0, 255, 255, 199, 0, 255, 0, 0, 0, 255};
    CHECK(resolved(target, planes, palette, style, inputs).pixels == capped);

    // The lit pixel is (509, 199, 0), luma 269; capping it first would
    // bring it below the threshold of 200 and leave its neighbours black.
    style.bloom = Bloom{.cell = 1, .radius = 1, .strength = 256};
    const std::vector<std::uint8_t> glowing{79, 31, 0, 255, 255, 255, 0, 255, 79, 31, 0, 255};
    CHECK(resolved(target, planes, palette, style, inputs).pixels == glowing);
}

TEST_CASE("the bloom sees the overbright sum of the embers after other particles blend over it", "[effects]") {
    IndexedSurface target(3, 1);
    target.fill_run(0, 0, 3, 1);
    LayerPlanes planes(3, 1);
    Palette palette{};
    palette.at(1) = {.red = 0, .green = 0, .blue = 0};
    const Particle ember{.x = 24, .y = 8, .blend = Blend::ADD};
    const Particle dust{.x = 24, .y = 8, .colour = {.red = 0, .green = 0, .blue = 0}, .strength = 128};
    const EffectInputs inputs{.particles = {ember, ember, dust}};
    Style style{.particles = Particles{}};
    const std::vector<std::uint8_t> capped{0, 0, 0, 255, 128, 128, 128, 255, 0, 0, 0, 255};
    CHECK(resolved(target, planes, palette, style, inputs).pixels == capped);

    // The embers add to 510, then the dust halves it to 255. The white
    // source spreads 1/4 horizontally and 2/4 vertically to each neighbour.
    style.bloom = Bloom{.cell = 1, .radius = 1, .strength = 256};
    const std::vector<std::uint8_t> glowing{31, 31, 31, 255, 255, 255, 255, 255, 31, 31, 31, 255};
    CHECK(resolved(target, planes, palette, style, inputs).pixels == glowing);

    style.bloom->strength = 0;
    CHECK(resolved(target, planes, palette, style, inputs).pixels == capped);
}
