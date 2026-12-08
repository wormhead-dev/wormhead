// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/world/scene_picture.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using wh::game::scene_picture;
using wh::game::ScenePicture;

TEST_CASE("a world's picture is the screen divided by a whole number, at least 540 rows high", "[game]") {
    const auto check = [](std::int32_t width, std::int32_t height, ScenePicture expected) {
        CAPTURE(width, height);
        const ScenePicture picture = scene_picture(width, height);
        CHECK(picture.width == expected.width);
        CHECK(picture.height == expected.height);
        CHECK(picture.scale == expected.scale);
    };

    check(1280, 720, {.width = 1280, .height = 720, .scale = 1});
    check(1920, 1080, {.width = 960, .height = 540, .scale = 2});
    check(2560, 1440, {.width = 1280, .height = 720, .scale = 2});
    check(3840, 2160, {.width = 960, .height = 540, .scale = 4});
    // Rounded up, so the picture covers the screen.
    check(1921, 1081, {.width = 961, .height = 541, .scale = 2});
    check(640, 480, {.width = 640, .height = 480, .scale = 1});
    check(0, 0, {.width = 1, .height = 1, .scale = 1});
}
