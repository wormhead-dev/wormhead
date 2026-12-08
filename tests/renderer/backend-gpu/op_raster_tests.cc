// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu::testing::OpRaster: hand-made frames, each worked out by hand from
// the blit rules (blit.hh) and Raster::dither's: every blit rule and reading,
// the dither's checkerboard and reads, fills, pixels, the textures held and frames skipped.
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/gpu/texture.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <support/op_raster.hh>
#include <support/picture.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

using wh::renderer::BlitAxis;
using wh::renderer::BlitRule;
using wh::renderer::IndexedSurface;
using wh::renderer::gpu::Blit;
using wh::renderer::gpu::Dither;
using wh::renderer::gpu::Fill;
using wh::renderer::gpu::FrameOps;
using wh::renderer::gpu::Pixels;
using wh::renderer::gpu::Texture;
using wh::renderer::gpu::TextureId;
using wh::renderer::gpu::testing::OpRaster;
using wh::renderer::testing::picture;

namespace {

using Rows = std::vector<std::string>;

constexpr TextureId SOURCE{1};
constexpr TextureId TABLE{2};
constexpr std::int32_t TABLE_SIDE = 256;
constexpr auto TABLE_ROW = static_cast<std::size_t>(TABLE_SIDE);

// The blend of source s over destination d: 1 + (d + s) % 9.
Texture table() {
    Texture made{.id = TABLE, .width = TABLE_SIDE, .height = TABLE_SIDE, .stride = TABLE_SIDE, .pixels = {}};
    made.pixels.resize(TABLE_ROW * TABLE_ROW);
    for (std::size_t destination = 0; destination < TABLE_ROW; ++destination) {
        for (std::size_t source = 0; source < TABLE_ROW; ++source) {
            made.pixels[(destination * TABLE_ROW) + source] =
                static_cast<std::uint8_t>(1 + ((destination + source) % 9));
        }
    }

    return made;
}

struct Blitted {
    BlitRule rule = BlitRule::COPY;
    bool blends = false;
    std::int64_t written = 6;
    std::vector<std::uint8_t> row{0, 5, 0, 0, 7, 0};
    BlitAxis read_x{};
};

// Row 0 of a 6 by 1 target holding 0 1 0 1 0 1 after one blit of a 6 by 1
// picture.
std::string blitted(const Blitted& blit) {
    IndexedSurface target(6, 1);
    for (std::int32_t x = 0; x < 6; ++x) {
        target.row(x, 0, 1)[0] = static_cast<std::uint8_t>(x % 2);
    }

    FrameOps frame;
    frame.textures.push_back({.id = SOURCE, .width = 6, .height = 1, .stride = 6, .pixels = blit.row});
    frame.textures.push_back(table());
    frame.ops.emplace_back(Blit{.area = {.left = 0, .top = 0, .right = 6, .bottom = 1},
                                .source = SOURCE,
                                .read_x = blit.read_x,
                                .rule = blit.rule,
                                .table = blit.blends ? std::optional(TABLE) : std::nullopt,
                                .written = blit.written});
    OpRaster raster;
    raster.run(frame, target);
    return picture(target)[0];
}

}  // namespace

TEST_CASE("each blit rule writes as WA.exe's blitter writes", "[op-raster]") {
    CHECK(blitted({.rule = BlitRule::COPY}) == ".5..7.");
    CHECK(blitted({.rule = BlitRule::KEYED}) == ".5.171");
    CHECK(blitted({.rule = BlitRule::KEYED, .blends = true}) == ".7.181");
    CHECK(blitted({.rule = BlitRule::OVER_OPAQUE}) == ".5.1.1");
    CHECK(blitted({.rule = BlitRule::OVER_BACKGROUND}) == ".1.171");
    CHECK(blitted({.rule = BlitRule::CLEAR}) == "...1.1");
}

TEST_CASE("a grouped blit blends whole groups of four unless all four are 0, then keys the rest", "[op-raster]") {
    CHECK(blitted({.rule = BlitRule::GROUPED, .blends = true}) == "171281");
    CHECK(blitted({.rule = BlitRule::GROUPED, .blends = true, .row = {0, 0, 0, 0, 7, 0}}) == ".1.181");
}

TEST_CASE("a blit writes only its first written pixels and reads along its axes", "[op-raster]") {
    CHECK(blitted({.rule = BlitRule::COPY, .written = 3}) == ".5.1.1");
    CHECK(blitted({.rule = BlitRule::COPY, .read_x = {.from_rows = false, .backward = true}}) == ".7..5.");

    // Each axis of the picture read from the area's other one: transposed.
    IndexedSurface target(2, 2);
    FrameOps frame;
    frame.textures.push_back({.id = SOURCE, .width = 2, .height = 2, .stride = 2, .pixels = {1, 2, 3, 4}});
    frame.ops.emplace_back(Blit{.area = {.left = 0, .top = 0, .right = 2, .bottom = 2},
                                .source = SOURCE,
                                .read_x = {.from_rows = true, .backward = false},
                                .read_y = {.from_rows = false, .backward = false},
                                .written = 4});
    OpRaster raster;
    raster.run(frame, target);
    CHECK(picture(target) == Rows{"13", "24"});
}

TEST_CASE("a dither draws the texture's non-zero pixels inside it on one colour of the checkerboard", "[op-raster]") {
    // A 2 by 2 picture whose last pixel lies past its bytes.
    IndexedSurface target(6, 4);
    FrameOps frame;
    frame.textures.push_back({.id = SOURCE, .width = 2, .height = 2, .stride = 2, .pixels = {9, 0, 8}});
    // x ^ y ^ 1 has bit 0 set where x + y is even; (2, 2) reads (0, 1), and
    // (3, 1) reads the picture's 0.
    frame.ops.emplace_back(Dither{.area = {.left = 0, .top = 0, .right = 6, .bottom = 4},
                                  .source = SOURCE,
                                  .origin_x = -2,
                                  .origin_y = -1,
                                  .parity = 1});
    // (3, 2) reads (1, 1), past the bytes.
    frame.ops.emplace_back(
        Dither{.area = {.left = 3, .top = 2, .right = 4, .bottom = 3}, .source = SOURCE, .origin_x = 1, .origin_y = 1});
    OpRaster raster;
    raster.run(frame, target);
    CHECK(picture(target) == Rows{"......", "......", "..8...", "......"});
}

TEST_CASE("fills and pixels write their colours in order, and retired textures are let go", "[op-raster]") {
    IndexedSurface target(4, 3);
    FrameOps frame;
    frame.textures.push_back({.id = SOURCE, .width = 1, .height = 1, .stride = 1, .pixels = {9}});
    frame.textures.push_back({.id = TABLE, .width = 1, .height = 1, .stride = 1, .pixels = {9}});
    frame.ops.emplace_back(Fill{.area = {.left = 1, .top = 0, .right = 3, .bottom = 2}, .colour = 6});
    frame.ops.emplace_back(Pixels{.pixels = {{.x = 0, .y = 2, .colour = 3}, {.x = 0, .y = 2, .colour = 4}}});
    frame.retired.push_back(SOURCE);
    OpRaster raster;
    raster.run(frame, target);
    CHECK(picture(target) == Rows{".66.", ".66.", "4..."});
    CHECK(raster.textures() == 1);

    raster.run({.textures = {}, .ops = {}, .retired = {TABLE}}, target);
    CHECK(raster.textures() == 0);
}

TEST_CASE("a skipped frame draws nothing, yet holds and lets go of textures as a run does", "[op-raster]") {
    IndexedSurface target(2, 1);
    FrameOps skipped;
    skipped.textures.push_back({.id = SOURCE, .width = 2, .height = 1, .stride = 2, .pixels = {5, 7}});
    skipped.textures.push_back({.id = TABLE, .width = 1, .height = 1, .stride = 1, .pixels = {9}});
    skipped.ops.emplace_back(Fill{.area = {.left = 0, .top = 0, .right = 2, .bottom = 1}, .colour = 6});
    skipped.retired.push_back(TABLE);
    OpRaster raster;
    raster.skip(skipped);
    CHECK(picture(target) == Rows{".."});
    CHECK(raster.textures() == 1);

    // The next frame reads the texture the skipped one brought.
    FrameOps drawn;
    drawn.ops.emplace_back(
        Blit{.area = {.left = 0, .top = 0, .right = 2, .bottom = 1}, .source = SOURCE, .written = 2});
    raster.run(drawn, target);
    CHECK(picture(target) == Rows{"57"});
}
