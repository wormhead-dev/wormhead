// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/crater.hh>

#include <support/match_checks.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>

using namespace wh::sim;
using wh::sim::testing::solid_at;

namespace {

// A solid landscape `width` by `height` pixels, all of it cuttable.
MatchState solid(std::int32_t width, std::int32_t height) {
    MatchState state{};
    state.settings.logic_version = 400;
    CollisionMask& mask = state.landscape.mask;
    mask.width = width;
    mask.height = height;
    mask.stride = static_cast<std::size_t>((width + 31) / 32) * 4;
    mask.rows.assign(mask.stride * static_cast<std::size_t>(height), 0xFF);
    state.landscape.clip_right = width;
    state.landscape.clip_bottom = height;
    return state;
}

std::int32_t holes(const MatchState& state) {
    std::int32_t count = 0;

    for (std::int32_t y = 0; y < state.landscape.mask.height; ++y) {
        for (std::int32_t x = 0; x < state.landscape.mask.width; ++x) {
            count += solid_at(state, x, y) ? 0 : 1;
        }
    }

    return count;
}

// The pixels a filled circle of `radius` covers, as draws it.
std::int32_t disc_area(std::int32_t radius) {
    std::int32_t area = 0;

    for (std::int32_t row = 0; row < radius; ++row) {
        const std::int32_t half = half_width(radius, row);
        if (half > 0) {
            area += (row == 0 ? 1 : 2) * (2 * half - 1);
        }
    }

    return area;
}

}  // namespace

TEST_CASE("a filled circle's rows are floor(sqrt(r * r + r - k * (k + 1))) wide each side", "[crater]") {
    CHECK(half_width(0, 0) == 0);
    CHECK(half_width(1, 0) == 1);
    CHECK(half_width(3, 0) == 3);
    CHECK(half_width(3, 1) == 3);
    CHECK(half_width(3, 2) == 2);
    CHECK(half_width(31, 30) == 7);
    CHECK(half_width(-1, 0) == 0);
}

TEST_CASE("an explosion's crater is the size class's stencil disc", "[crater]") {
    MatchState state = solid(256, 256);
    // Radius 30: class 15 * 30 / 100 = 4, a disc of 94 * 4 / 15 + 6 = 31.
    cut_crater(state, 30, 128, 128);
    CHECK(holes(state) == disc_area(31));
    CHECK_FALSE(solid_at(state, 128, 128));
    CHECK_FALSE(solid_at(state, 128 + 30, 128));
    CHECK(solid_at(state, 128 + 31, 128));
    CHECK_FALSE(solid_at(state, 128, 128 - 30));
    CHECK(solid_at(state, 128, 128 - 31));
}

TEST_CASE("radii outside the stencils are clamped or cut as their own disc", "[crater]") {
    // Below 0 the smallest stencil, a disc of 6.
    MatchState small = solid(64, 64);
    cut_crater(small, -5, 32, 32);
    CHECK(holes(small) == disc_area(6));
    // Past 100 before logic version 6 the largest stencil, of 94 * 15 / 15 + 6.
    MatchState old = solid(512, 512);
    old.settings.logic_version = 5;
    cut_crater(old, 150, 256, 256);
    CHECK(holes(old) == disc_area(100));
    // From version 6 its own radius, up to 200.
    MatchState large = solid(512, 512);
    cut_crater(large, 150, 256, 256);
    CHECK(holes(large) == disc_area(150));
    MatchState huge = solid(512, 512);
    cut_crater(huge, 900, 256, 256);
    CHECK(holes(huge) == disc_area(200));
}

TEST_CASE("only the landscape's clip is cut, and nothing of an indestructible one", "[crater]") {
    MatchState state = solid(128, 128);
    state.landscape.clip_left = 64;
    state.landscape.clip_top = 64;
    cut_crater(state, 30, 64, 64);
    // A quarter of the disc, the quarter right of and below the centre.
    CHECK_FALSE(solid_at(state, 64, 64));
    CHECK(solid_at(state, 63, 64));
    CHECK(solid_at(state, 64, 63));
    CHECK_FALSE(solid_at(state, 94, 64));

    MatchState whole = solid(128, 128);
    whole.landscape.indestructible = true;
    cut_crater(whole, 30, 64, 64);
    CHECK(holes(whole) == 0);
}

TEST_CASE("a clip larger than the collision mask cuts only the mask", "[crater]") {
    MatchState state = solid(32, 32);
    state.landscape.clip_left = -100;
    state.landscape.clip_top = -100;
    state.landscape.clip_right = 1000;
    state.landscape.clip_bottom = 1000;
    cut_crater(state, 30, 0, 0);
    CHECK_FALSE(solid_at(state, 0, 0));
    CHECK_FALSE(solid_at(state, 30, 0));
    CHECK(solid_at(state, 31, 0));
    REQUIRE(state.unported.parts.size() == 1);
    CHECK(std::string(state.unported.parts[0]) == "a crater clip larger than the collision mask");
    // Rows the mask holds no bytes for are left alone.
    state.landscape.mask.rows.resize(state.landscape.mask.stride);
    cut_crater(state, 30, 16, 16);
    CHECK(state.landscape.mask.rows.size() == state.landscape.mask.stride);
}

TEST_CASE("a clip only taller than the collision mask is noted too", "[crater]") {
    MatchState state = solid(32, 32);
    // As wide as the mask's rows, but taller.
    state.landscape.clip_bottom = 40;
    cut_crater(state, 30, 16, 16);
    REQUIRE(state.unported.parts.size() == 1);
    CHECK(std::string(state.unported.parts[0]) == "a crater clip larger than the collision mask");
    CHECK_FALSE(solid_at(state, 16, 31));
}

TEST_CASE("the rows of a crater below the clip are left whole", "[crater]") {
    MatchState state = solid(64, 64);
    state.landscape.clip_bottom = 40;
    // A disc of 31 around (32, 32) reaches down to row 62.
    cut_crater(state, 30, 32, 32);
    CHECK_FALSE(solid_at(state, 32, 39));
    CHECK(solid_at(state, 32, 40));
    CHECK(solid_at(state, 32, 50));
    CHECK_FALSE(solid_at(state, 32, 2));
}

TEST_CASE("a square root the doubles round up is brought back down to its floor", "[crater]") {
    // r * r + r - k * (k + 1) for these is (2^27 + 1)^2 - 1, whose square
    // root as a double rounds up to 2^27 + 1.
    CHECK(half_width(167772160, 100663295) == 134217728);
}

// ---- the landscape's cut shapes ----

namespace {

// A cut shape of 4 x 3 pixels, its hotspot at (1, 1): its middle row is
// solid but for its last pixel.
CollisionShape small_cut() {
    CollisionShape shape;
    shape.hot_x = 1;
    shape.hot_y = 1;
    shape.mask.width = 4;
    shape.mask.height = 3;
    shape.mask.stride = 4;
    shape.mask.rows.assign(12, 0);
    shape.mask.rows[4] = 0b0111;
    return shape;
}

}  // namespace

TEST_CASE("a cut shape clears the mask under it, hotspot on the point", "[crater]") {
    MatchState state = solid(20, 20);
    state.setup.landscape_cuts[3] = small_cut();
    cut_landscape_mask(state, 3, 10, 5);
    CHECK_FALSE(solid_at(state, 9, 5));
    CHECK_FALSE(solid_at(state, 10, 5));
    CHECK_FALSE(solid_at(state, 11, 5));
    CHECK(solid_at(state, 12, 5));
    CHECK(solid_at(state, 10, 4));
    CHECK(holes(state) == 3);
}

TEST_CASE("a cut shape cuts only inside the clip, and nothing of an indestructible landscape", "[crater]") {
    MatchState clipped = solid(20, 20);
    clipped.setup.landscape_cuts[3] = small_cut();
    clipped.landscape.clip_left = 10;
    cut_landscape_mask(clipped, 3, 10, 5);
    CHECK(holes(clipped) == 2);
    clipped.landscape.clip_top = 6;
    cut_landscape_mask(clipped, 3, 15, 5);
    CHECK(holes(clipped) == 2);
    clipped.landscape.clip_top = 0;
    clipped.landscape.clip_right = 15;
    clipped.landscape.clip_bottom = 5;
    // Of the row at y 4 only x 14 is inside; y 5 is past the bottom.
    cut_landscape_mask(clipped, 3, 15, 4);
    cut_landscape_mask(clipped, 3, 15, 5);
    CHECK(holes(clipped) == 3);

    MatchState whole = solid(20, 20);
    whole.setup.landscape_cuts[3] = small_cut();
    whole.landscape.indestructible = true;
    cut_landscape_mask(whole, 3, 10, 5);
    CHECK(holes(whole) == 0);
}

TEST_CASE("a cut shape the game data did not give is reported", "[crater]") {
    MatchState state = solid(20, 20);
    cut_landscape_mask(state, 3, 10, 5);
    CHECK(holes(state) == 0);
    REQUIRE(state.unported.parts.size() == 1);
    CHECK(state.unported.parts[0] == "a landscape cut shape the game data did not give, as the land is cut");
}

TEST_CASE("a cut shape meets the landscape where one of its own pixels is over a solid one", "[crater]") {
    MatchState state = solid(20, 20);
    state.setup.landscape_cuts[3] = small_cut();
    // The shape's first row has no pixels of its own; its middle row does.
    CHECK(cut_meets_landscape(state, 3, 10, 5));
    // Over cleared landscape it meets nothing.
    cut_landscape_mask(state, 3, 10, 5);
    CHECK_FALSE(cut_meets_landscape(state, 3, 10, 5));
    CHECK(state.unported.parts.empty());
}

TEST_CASE("a cut shape the game data did not give meets nothing, and is reported", "[crater]") {
    MatchState state = solid(20, 20);
    CHECK_FALSE(cut_meets_landscape(state, 3, 10, 5));
    REQUIRE(state.unported.parts.size() == 1);
    CHECK(state.unported.parts[0] == "a landscape cut shape the game data did not give, tested against the landscape");
}
