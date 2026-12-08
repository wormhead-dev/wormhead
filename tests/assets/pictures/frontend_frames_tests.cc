// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::frontend_frames: numbered frame names and strip slicing.
#include <wh/assets/pictures/frontend_frames.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

using wh::assets::FrameRect;

TEST_CASE("numbered frames count from the first in steps", "[frontend_frames]") {
    CHECK(wh::assets::numbered_frame_paths({.folder = "graphics\\x", .first = 2, .count = 2, .step = 2}) ==
          std::vector<std::string>{"graphics\\x\\000002.bmp", "graphics\\x\\000004.bmp"});
    CHECK(wh::assets::numbered_frame_paths(
              {.folder = "graphics\\gameoptions\\SuddenDeathModes\\", .digits = 5, .first = 1, .count = 1}) ==
          std::vector<std::string>{"graphics\\gameoptions\\SuddenDeathModes\\00001.bmp"});
    CHECK(wh::assets::numbered_frame_paths({.folder = "f", .prefix = "blue", .digits = 2, .first = 7, .count = 1}) ==
          std::vector<std::string>{"f\\blue07.bmp"});
    CHECK(wh::assets::numbered_frame_paths({.folder = "f", .digits = 1, .first = 123, .count = 1}) ==
          std::vector<std::string>{"f\\123.bmp"});
    CHECK(wh::assets::numbered_frame_paths({.folder = "f", .digits = 3, .first = -1, .count = 1}) ==
          std::vector<std::string>{"f\\-001.bmp"});
    CHECK(wh::assets::numbered_frame_paths({.folder = "f", .count = 0}).empty());
    // An empty folder still gets the separator.
    CHECK(wh::assets::numbered_frame_paths({.folder = "", .prefix = "p", .count = 1}) ==
          std::vector<std::string>{"\\p000000.bmp"});
}

TEST_CASE("a strip is cut into cells along its longer side", "[frontend_frames]") {
    const auto across = wh::assets::strip_frames(80, 16, 16);
    REQUIRE(across.has_value());
    REQUIRE(across->size() == 5);
    CHECK((*across)[4] == FrameRect{64, 0, 16, 16});
    const auto down = wh::assets::strip_frames(24, 3096, 24);
    REQUIRE(down.has_value());
    CHECK(down->size() == 129);
    CHECK(down->back() == FrameRect{0, 128 * 24, 24, 24});
    CHECK(wh::assets::strip_frames(10, 30, 7)->size() == 4);  // what does not fill a cell is dropped
    CHECK(wh::assets::strip_frames(10, 10, 0).error() == wh::assets::FrameError::ZERO_CELL);
    // Negative sizes, among them INT32_MIN / -1, which faults in WA.exe's
    // signed divide.
    CHECK(wh::assets::strip_frames(std::numeric_limits<std::int32_t>::min(), 1, -1).error() ==
          wh::assets::FrameError::NEGATIVE_SIZE);
    CHECK(wh::assets::strip_frames(10, -1, 2).error() == wh::assets::FrameError::NEGATIVE_SIZE);
    CHECK(wh::assets::strip_frames(10, 1, -2).error() == wh::assets::FrameError::NEGATIVE_SIZE);
    CHECK(wh::assets::strip_frames(0x10001, 1, 1).error() == wh::assets::FrameError::TOO_MANY_FRAMES);
    CHECK(wh::assets::strip_frames(0x10000, 1, 1)->size() == 0x10000);
}
