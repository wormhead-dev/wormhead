// SPDX-License-Identifier: GPL-3.0-or-later
// The landscape decor as the match setup scatters it (effects/decor_scatter.hh);
// the recordings prove the 32-sprite layout on four map sizes, these the
// pattern's shape and the bordered count no recording reaches.
#include <effects/decor_construct.hh>

#include <wh/sim/effects/decor_scatter.hh>
#include <wh/sim/effects/decor_step.hh>

#include <catch2/catch_test_macros.hpp>

using namespace wh::sim;
using wh::math::Fixed;

TEST_CASE("the decor is scattered in a fixed pattern from the map's bounds", "[decor]") {
    const auto open = scatter_decor(Fixed::from_int(0), Fixed::from_int(1920), 696, false);
    REQUIRE(open.size() == 32);
    CHECK(open.front().depth == Fixed::from_raw(0x190000));
    CHECK(open.back().depth == Fixed::from_raw(0x190000 - 31));
    CHECK(open.front().sprite == 618);
    CHECK(open.front().frame_step == 204);
    CHECK(open[11].sprite == 617);
    CHECK(open.back().sprite == 616);
    CHECK(open.front().y == Fixed::from_int(696 / 16 - 256));

    for (const DecorBlock& block : open) {
        CHECK(block.x >= Fixed::from_int(0));
        CHECK(block.x < Fixed::from_int(1920));
        CHECK(block.frame == 0);
        CHECK(block.wind == Fixed{});
    }

    // The first sprite's x is the seed's low word modulo the width.
    CHECK(open.front().x == Fixed::from_int(0x5678 % 1920));
}

TEST_CASE("on a bordered map the decor would be ten sprites from the map's top", "[decor]") {
    const auto bordered = scatter_decor(Fixed::from_int(-64), Fixed::from_int(1984), 696, true);
    REQUIRE(bordered.size() == 10);
    CHECK(bordered.front().y == Fixed::from_int(696 / 16));
    CHECK(bordered.front().x == Fixed::from_int(0x5678 % 2048 - 64));
    CHECK(bordered[3].sprite == 618);
    CHECK(bordered[4].sprite == 617);
    CHECK(bordered[9].sprite == 616);
}

TEST_CASE("the decor's drift goes either way", "[decor]") {
    const auto open = scatter_decor(Fixed::from_int(0), Fixed::from_int(4000), 2000, false);
    bool left = false;
    bool right = false;
    for (const DecorBlock& block : open) {
        left = left || block.drift < Fixed{};
        right = right || block.drift > Fixed{};
        CHECK(block.drift.raw() != 0);
    }

    CHECK(left);
    CHECK(right);
}

TEST_CASE("a frame animates the decor and drifts it by its drift and ten times its wind", "[decor]") {
    DecorBlock block{.depth = Fixed::from_raw(0x190000),
                     .frame = 0xFF00,
                     .frame_step = 512,
                     .sprite = 616,
                     .x = Fixed::from_int(100),
                     .y = Fixed::from_int(-200),
                     .drift = Fixed::from_raw(0x8000),
                     .wind = Fixed::from_raw(0x100),
                     .target_wind = Fixed::from_raw(0x100)};
    step_decor(block, Fixed::from_int(0), Fixed::from_int(640));

    CHECK(block.frame == 0xFF00 + 512);
    CHECK(block.x == Fixed::from_raw(Fixed::from_int(100).raw() + 0x8000 + (10 * 0x100)));
    CHECK(block.y == Fixed::from_int(-200));
    CHECK(block.wind == Fixed::from_raw(0x100));
}

TEST_CASE("the decor comes back on the far side 128 pixels past the map's sides", "[decor]") {
    DecorBlock leaving{.depth = {},
                       .frame = 0,
                       .frame_step = 204,
                       .sprite = 618,
                       .x = Fixed::from_int(-128),
                       .y = {},
                       .drift = Fixed::from_int(-1),
                       .wind = {},
                       .target_wind = {}};
    step_decor(leaving, Fixed::from_int(0), Fixed::from_int(640));
    CHECK(leaving.x == Fixed::from_int(640 + 128));

    DecorBlock right = leaving;
    right.x = Fixed::from_int(640 + 128);
    right.drift = Fixed::from_int(1);
    step_decor(right, Fixed::from_int(0), Fixed::from_int(640));
    CHECK(right.x == Fixed::from_int(-128));

    // Right on the margin it stays.
    DecorBlock edge = leaving;
    edge.x = Fixed::from_int(-127);
    step_decor(edge, Fixed::from_int(0), Fixed::from_int(640));
    CHECK(edge.x == Fixed::from_int(-128));
}

TEST_CASE("the decor's wind eases toward its target", "[decor]") {
    DecorBlock block{.depth = {},
                     .frame = 0,
                     .frame_step = 358,
                     .sprite = 617,
                     .x = {},
                     .y = {},
                     .drift = {},
                     .wind = {},
                     .target_wind = Fixed::from_int(1)};
    step_decor(block, Fixed::from_int(0), Fixed::from_int(640));
    CHECK(block.wind > Fixed{});
    CHECK(block.wind < Fixed::from_int(1));
}
