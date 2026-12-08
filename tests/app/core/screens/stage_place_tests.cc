// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/stage_place.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using wh::app::most_stage_scale;
using wh::app::stage_fits;
using wh::app::stage_place;
using wh::app::StagePlace;

namespace {

// A most that no room of these tests reaches.
constexpr std::int32_t NO_MOST = 100;

}  // namespace

TEST_CASE("the stage takes the middle of its room at the most whole pixels a pixel it fits at", "[app]") {
    // As wide and as tall as six times the picture, 120 by 88.
    CHECK(stage_place({.left = 100, .top = 50, .width = 720, .height = 528}, NO_MOST) ==
          StagePlace{.left = 100, .top = 50, .scale = 6});
    // The height runs out first, then the width.
    CHECK(stage_place({.left = 100, .top = 50, .width = 1000, .height = 200}, NO_MOST) ==
          StagePlace{.left = 480, .top = 62, .scale = 2});
    CHECK(stage_place({.left = 0, .top = 0, .width = 370, .height = 456}, NO_MOST) ==
          StagePlace{.left = 5, .top = 96, .scale = 3});
    // A pixel left over goes to the right and the bottom.
    CHECK(stage_place({.left = 10, .top = 20, .width = 241, .height = 177}, NO_MOST) ==
          StagePlace{.left = 10, .top = 20, .scale = 2});
}

TEST_CASE("the stage is no larger than its most pixels a pixel, in the middle of a room with more", "[app]") {
    // The room has six times the picture, and the stage may take four.
    CHECK(stage_place({.left = 100, .top = 50, .width = 720, .height = 528}, 4) ==
          StagePlace{.left = 220, .top = 138, .scale = 4});
    // A most the room doesn't reach changes nothing.
    CHECK(stage_place({.left = 100, .top = 50, .width = 720, .height = 528}, 6) ==
          StagePlace{.left = 100, .top = 50, .scale = 6});
    CHECK(stage_place({.left = 100, .top = 50, .width = 720, .height = 528}, 7) ==
          StagePlace{.left = 100, .top = 50, .scale = 6});
    // And none takes it under two.
    CHECK(stage_place({.left = 100, .top = 50, .width = 720, .height = 528}, 1) ==
          StagePlace{.left = 340, .top = 226, .scale = 2});
}

TEST_CASE("a room the stage doesn't fit at two pixels a pixel shows none", "[app]") {
    CHECK_FALSE(stage_fits({.left = 0, .top = 0, .width = 239, .height = 400}));
    CHECK_FALSE(stage_place({.left = 0, .top = 0, .width = 239, .height = 400}, NO_MOST));
    CHECK_FALSE(stage_fits({.left = 0, .top = 0, .width = 600, .height = 175}));
    CHECK_FALSE(stage_place({.left = 0, .top = 0, .width = 600, .height = 175}, NO_MOST));
    CHECK_FALSE(stage_fits({.left = 0, .top = 0, .width = 0, .height = 0}));
    CHECK_FALSE(stage_place({.left = 0, .top = 0, .width = 0, .height = 0}, NO_MOST));

    CHECK(stage_fits({.left = 0, .top = 0, .width = 240, .height = 176}));
    CHECK(stage_place({.left = 0, .top = 0, .width = 240, .height = 176}, NO_MOST).has_value());
}

TEST_CASE("the stage's pixel is at most three of the sky's on a screen", "[app]") {
    // The sky is the screen divided by a whole number, 540 rows or more.
    CHECK(most_stage_scale(1280, 720) == 3);
    CHECK(most_stage_scale(1920, 1080) == 6);
    CHECK(most_stage_scale(2560, 1440) == 6);
    CHECK(most_stage_scale(3840, 2160) == 12);
    // A screen smaller than the sky's least, and one of no size.
    CHECK(most_stage_scale(640, 480) == 3);
    CHECK(most_stage_scale(0, 0) == 3);
}
