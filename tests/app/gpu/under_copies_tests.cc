// SPDX-License-Identifier: GPL-3.0-or-later
#include <under_copies.hh>

#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/gpu/texture.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <cstdint>
#include <variant>
#include <vector>

using wh::gpu::plan_under_copies;
using wh::gpu::reads_under;
using wh::gpu::UnderCopy;
using wh::renderer::BlitRule;
using wh::renderer::ClipRect;
using wh::renderer::gpu::Blit;
using wh::renderer::gpu::Dither;
using wh::renderer::gpu::Fill;
using wh::renderer::gpu::Op;
using wh::renderer::gpu::Pixel;
using wh::renderer::gpu::Pixels;
using wh::renderer::gpu::TextureId;

namespace {

constexpr std::int32_t WIDTH = 100;
constexpr std::int32_t HEIGHT = 60;
constexpr TextureId PICTURE{1};
constexpr TextureId TABLE{2};
// Three areas in tiles of their own.
constexpr ClipRect FIRST{.left = 0, .top = 0, .right = 16, .bottom = 16};
constexpr ClipRect SECOND{.left = 16, .top = 0, .right = 32, .bottom = 16};
constexpr ClipRect THIRD{.left = 0, .top = 16, .right = 16, .bottom = 32};
// Over the first and the second.
constexpr ClipRect ACROSS{.left = 10, .top = 4, .right = 20, .bottom = 8};

Blit over(const ClipRect& area) {
    return {.area = area, .source = PICTURE, .rule = BlitRule::OVER_OPAQUE, .written = 1};
}

bool same(const std::vector<UnderCopy>& copies, const std::vector<UnderCopy>& expected) {
    if (copies.size() != expected.size()) {
        return false;
    }

    for (std::size_t index = 0; index < copies.size(); ++index) {
        if (copies[index].before != expected[index].before || copies[index].areas != expected[index].areas) {
            return false;
        }
    }

    return true;
}

}  // namespace

TEST_CASE("a blit reads what it draws over when it blends through a table or keeps what is there", "[under]") {
    const auto [rule, blends, reads] = GENERATE(table<BlitRule, bool, bool>({
        {BlitRule::COPY, false, false},
        {BlitRule::COPY, true, false},
        {BlitRule::KEYED, false, false},
        {BlitRule::KEYED, true, true},
        {BlitRule::GROUPED, false, false},
        {BlitRule::GROUPED, true, true},
        {BlitRule::OVER_OPAQUE, false, true},
        {BlitRule::OVER_BACKGROUND, false, true},
        {BlitRule::CLEAR, false, false},
        {BlitRule::CLEAR, true, false},
    }));

    Blit blit{.area = FIRST, .source = PICTURE, .rule = rule, .written = 1};
    if (blends) {
        blit.table = TABLE;
    }

    CHECK(reads_under(blit) == reads);
}

TEST_CASE("frames whose blits read nothing they draw over, or draw nothing, need no copy", "[under]") {
    const std::vector<Op> ops{
        Fill{.area = FIRST, .colour = 1},
        Pixels{.pixels = {Pixel{.x = 1, .y = 1, .colour = 2}}},
        Blit{.area = FIRST, .source = PICTURE, .rule = BlitRule::KEYED, .written = 1},
        Dither{.area = FIRST, .source = PICTURE},
        Blit{.area = {.left = 5, .top = 5, .right = 5, .bottom = 9}, .source = PICTURE, .rule = BlitRule::OVER_OPAQUE},
    };

    CHECK(plan_under_copies(ops, WIDTH, HEIGHT).empty());
}

TEST_CASE("blits share a copy until one reads where an op drew since it", "[under]") {
    SECTION("blits over areas nothing drew into since") {
        const std::vector<Op> ops{Fill{.area = FIRST, .colour = 1}, over(SECOND), over(THIRD)};
        CHECK(same(plan_under_copies(ops, WIDTH, HEIGHT), {{.before = 1, .areas = {SECOND, THIRD}}}));
    }

    SECTION("a blit over what a fill, an earlier blit or a dither drew") {
        const auto drawn = GENERATE(Op{Fill{.area = FIRST, .colour = 1}}, Op{over(FIRST)},
                                    Op{Blit{.area = FIRST, .source = PICTURE, .written = 1}},
                                    Op{Dither{.area = FIRST, .source = PICTURE}});
        const std::vector<Op> ops{over(THIRD), drawn, over(ACROSS)};
        const std::vector<ClipRect> first_areas =
            std::holds_alternative<Blit>(drawn) && reads_under(std::get<Blit>(drawn)) ? std::vector{THIRD, FIRST}
                                                                                      : std::vector{THIRD};
        CHECK(same(plan_under_copies(ops, WIDTH, HEIGHT),
                   {{.before = 0, .areas = first_areas}, {.before = 2, .areas = {ACROSS}}}));
    }

    SECTION("a blit over a pixel plotted since, and not over one plotted elsewhere") {
        const auto [x, y, copies] = GENERATE(table<std::int32_t, std::int32_t, std::size_t>({
            {3, 3, std::size_t{2}},
            {17, 2, std::size_t{1}},
            {40, 40, std::size_t{1}},
        }));
        const std::vector<Op> ops{over(THIRD), Pixels{.pixels = {Pixel{.x = x, .y = y, .colour = 1}}}, over(FIRST)};
        CHECK(plan_under_copies(ops, WIDTH, HEIGHT).size() == copies);
    }

    SECTION("a blit over itself") {
        const std::vector<Op> ops{over(FIRST), over(FIRST), over(SECOND)};
        CHECK(same(plan_under_copies(ops, WIDTH, HEIGHT),
                   {{.before = 0, .areas = {FIRST}}, {.before = 1, .areas = {FIRST, SECOND}}}));
    }
}

TEST_CASE("ops at the target's edges count in the tiles on its edges", "[under]") {
    constexpr ClipRect CORNER{.left = WIDTH - 1, .top = HEIGHT - 1, .right = WIDTH, .bottom = HEIGHT};
    const std::vector<Op> ops{over(FIRST), Fill{.area = CORNER, .colour = 1}, over(CORNER)};
    CHECK(same(plan_under_copies(ops, WIDTH, HEIGHT),
               {{.before = 0, .areas = {FIRST}}, {.before = 2, .areas = {CORNER}}}));
    CHECK(plan_under_copies(ops, 1, 1).size() == 2);
}
