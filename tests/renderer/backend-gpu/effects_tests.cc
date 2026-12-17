// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu effects: the layer planes and the base CPU specification,
// which shows the palette colours with the drop shadow and with no effect on
// the exact classic picture.
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

using wh::renderer::IndexedSurface;
using wh::renderer::Palette;
using wh::renderer::RgbaImage;
using wh::renderer::to_rgba;
using wh::renderer::gpu::DropShadow;
using wh::renderer::gpu::Layer;
using wh::renderer::gpu::LayerPlanes;
using wh::renderer::gpu::resolved;
using wh::renderer::gpu::Style;

namespace {

std::uint8_t channel(const RgbaImage& image, std::int32_t x, std::int32_t y, std::size_t colour) {
    const std::size_t at = (static_cast<std::size_t>((y * image.width) + x) * 4) + colour;
    return image.pixels.at(at);
}

Palette make_palette() {
    Palette palette{};
    palette.at(0) = {.red = 0, .green = 0, .blue = 0};
    palette.at(1) = {.red = 200, .green = 100, .blue = 51};
    palette.at(2) = {.red = 10, .green = 20, .blue = 30};
    palette.at(3) = {.red = 255, .green = 255, .blue = 255};
    return palette;
}

}  // namespace

TEST_CASE("a layer plane remembers the last layer written and whether a caster wrote it", "[effects]") {
    LayerPlanes planes(4, 2);
    const std::vector<std::uint8_t> back(8, static_cast<std::uint8_t>(Layer::BACK));
    CHECK(planes.width == 4);
    CHECK(planes.height == 2);
    CHECK(planes.layer == back);
    CHECK(planes.cast == std::vector<std::uint8_t>(8, 0));

    planes.wrote(1, 0, Layer::OBJECT);
    planes.wrote(2, 1, Layer::WATER_SHADOW);
    planes.wrote(3, 1, Layer::READABLE);
    CHECK(planes.layer.at(1) == std::to_underlying(Layer::OBJECT));
    CHECK(planes.cast.at(1) == 1);
    CHECK(planes.layer.at(6) == std::to_underlying(Layer::WATER_SHADOW));
    CHECK(planes.cast.at(6) == 0);
    CHECK(planes.layer.at(7) == std::to_underlying(Layer::READABLE));
    CHECK(planes.cast.at(7) == 1);

    // A later non-caster changes the layer but leaves the cast bit, as the
    // GPU's plain pipelines leave their cast target alone.
    planes.wrote(1, 0, Layer::BACK);
    CHECK(planes.layer.at(1) == std::to_underlying(Layer::BACK));
    CHECK(planes.cast.at(1) == 1);

    planes.new_frame();
    CHECK(planes.cast == std::vector<std::uint8_t>(8, 0));
    CHECK(planes.layer.at(1) == std::to_underlying(Layer::BACK));

    // Out-of-plane writes are ignored.
    const std::vector<std::uint8_t> layers_before = planes.layer;
    planes.wrote(-1, 0, Layer::LAND);
    planes.wrote(0, -1, Layer::LAND);
    planes.wrote(4, 0, Layer::LAND);
    planes.wrote(0, 2, Layer::LAND);
    CHECK(planes.layer == layers_before);
    CHECK(planes.cast == std::vector<std::uint8_t>(8, 0));

    // A plane of negative size is clamped to no pixels.
    LayerPlanes empty(-1, 3);
    CHECK(empty.width == 0);
    CHECK(empty.height == 3);
    CHECK(empty.layer.empty());
    CHECK(empty.cast.empty());
}

TEST_CASE("planes of another size than the target leave the palette colours unshaded", "[effects]") {
    IndexedSurface target(3, 2);
    target.fill_run(0, 0, 3, 1);
    const Palette palette = make_palette();
    const RgbaImage unchanged = to_rgba(target.view(), palette);

    LayerPlanes narrow(2, 2);
    narrow.wrote(0, 0, Layer::OBJECT);
    CHECK(resolved(target, narrow, palette, {.drop_shadow = DropShadow{}}).pixels == unchanged.pixels);

    LayerPlanes short_plane(3, 1);
    short_plane.wrote(0, 0, Layer::OBJECT);
    CHECK(resolved(target, short_plane, palette, {.drop_shadow = DropShadow{}}).pixels == unchanged.pixels);
}

TEST_CASE("with no effect on, the frame is the target in the palette's colours", "[effects]") {
    IndexedSurface target(3, 2);
    target.put_pixel(0, 0, 1);
    target.put_pixel(1, 0, 2);
    target.put_pixel(2, 1, 3);
    LayerPlanes planes(3, 2);
    planes.wrote(1, 0, Layer::OBJECT);
    const Palette palette = make_palette();
    const RgbaImage image = resolved(target, planes, palette, Style{});
    CHECK(image.width == 3);
    CHECK(image.height == 2);
    CHECK(image.pixels == to_rgba(target.view(), palette).pixels);
}

TEST_CASE("the shadow falls on the background and water behind the land, down and right of a caster", "[effects]") {
    IndexedSurface target(5, 4);
    for (std::int32_t y = 0; y < 4; ++y) {
        target.fill_run(0, y, 5, 1);
    }

    LayerPlanes planes(5, 4);
    planes.wrote(1, 1, Layer::OBJECT);
    planes.wrote(2, 1, Layer::READABLE);
    planes.wrote(2, 0, Layer::READABLE);
    planes.wrote(3, 3, Layer::WATER_SHADOW);
    planes.wrote(4, 3, Layer::HUD);
    planes.wrote(0, 1, Layer::FRONT);
    const Palette palette = make_palette();

    const RgbaImage image = resolved(target, planes, palette, {.drop_shadow = DropShadow{}});
    // The object at (1, 1) shades the water behind the land at (3, 3).
    CHECK(channel(image, 3, 3, 0) == 100);
    CHECK(channel(image, 3, 3, 1) == 50);
    CHECK(channel(image, 3, 3, 2) == 25);
    // The readable mark at (2, 0) casts onto the background at (4, 2).
    CHECK(channel(image, 4, 2, 0) == 100);
    // The readable mark at (2, 1) would shade (4, 3), which is HUD.
    CHECK(channel(image, 4, 3, 0) == 200);
    // The front pixel at (0, 1) does not cast onto (2, 3), and the object
    // itself is not shaded.
    CHECK(channel(image, 0, 1, 0) == 200);
    CHECK(channel(image, 2, 3, 0) == 200);
    CHECK(channel(image, 1, 1, 0) == 200);
}

TEST_CASE(
    "the shadow keeps at most the whole colour, handles negative and off-picture offsets, and has only picture pixels",
    "[effects]") {
    IndexedSurface target(3, 3);
    for (std::int32_t y = 0; y < 3; ++y) {
        target.fill_run(0, y, 3, 1);
    }

    LayerPlanes planes(3, 3);
    planes.wrote(1, 1, Layer::LAND);
    const Palette palette = make_palette();

    // kept above 256 keeps the whole colour.
    const RgbaImage whole =
        resolved(target, planes, palette, {.drop_shadow = DropShadow{.right = 1, .down = 1, .kept = 300}});
    CHECK(channel(whole, 2, 2, 0) == 200);

    // A shadow pointing off the picture leaves every pixel as it is,
    // including offsets at the ends of the integer range, whose subtraction
    // must not wrap into the picture.
    const RgbaImage unchanged = to_rgba(target.view(), palette);
    constexpr std::int32_t LEAST = std::numeric_limits<std::int32_t>::min();
    constexpr std::int32_t MOST = std::numeric_limits<std::int32_t>::max();
    const RgbaImage off = resolved(target, planes, palette, {.drop_shadow = DropShadow{.right = 9, .down = 0}});
    CHECK(off.pixels == unchanged.pixels);
    for (const DropShadow extremes : {DropShadow{.right = LEAST, .down = 0}, DropShadow{.right = MOST, .down = 0},
                                      DropShadow{.right = 0, .down = LEAST}, DropShadow{.right = 0, .down = MOST},
                                      DropShadow{.right = LEAST, .down = MOST}}) {
        CHECK(resolved(target, planes, palette, {.drop_shadow = extremes}).pixels == unchanged.pixels);
    }

    // A shadow pointing left or up falls on the left or upper neighbour.
    const RgbaImage left = resolved(target, planes, palette, {.drop_shadow = DropShadow{.right = -1, .down = 0}});
    CHECK(channel(left, 0, 1, 0) == 100);
    CHECK(channel(left, 2, 1, 0) == 200);
    const RgbaImage up = resolved(target, planes, palette, {.drop_shadow = DropShadow{.right = 0, .down = -1}});
    CHECK(channel(up, 1, 0, 0) == 100);
    CHECK(channel(up, 1, 2, 0) == 200);

    // A caster's own pixel is never shaded by itself, and a pixel outside the
    // source range is not read past the picture.
    const RgbaImage own = resolved(target, planes, palette, {.drop_shadow = DropShadow{.right = 0, .down = 0}});
    CHECK(channel(own, 1, 1, 0) == 200);
    const RgbaImage edge = resolved(target, planes, palette, {.drop_shadow = DropShadow{.right = -2, .down = -2}});
    CHECK(edge.pixels == to_rgba(target.view(), palette).pixels);
}
