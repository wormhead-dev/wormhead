// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio classic stereo: the game's ears around the camera (values from
// an independent model, also checked against WA.exe itself), and the stereo
// setting's off switch.
#include <wh/audio/classic/stereo.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using wh::audio::classic::hear;
using wh::audio::classic::hear_stereo;
using wh::audio::classic::Hearing;
using wh::audio::classic::Point;

namespace {

constexpr std::int32_t pixels(std::int32_t whole) { return whole * 0x10000; }

constexpr std::int32_t SCREEN = pixels(640);
constexpr Point CAMERA{.x = 0, .y = 0};

}  // namespace

TEST_CASE("a sound at the camera is heard at three quarters in the middle", "[stereo]") {
    CHECK(hear_stereo(CAMERA, CAMERA, SCREEN, 0x10000) == Hearing{.volume = 49151, .pan = 0});
    // The spacing is a ratio: a wider setting gives the same picture.
    CHECK(hear_stereo(CAMERA, CAMERA, SCREEN, 0x20000) == Hearing{.volume = 49151, .pan = 0});
}

TEST_CASE("a sound on an ear is full on that side", "[stereo]") {
    CHECK(hear_stereo(CAMERA, {.x = pixels(320), .y = 0}, SCREEN, 0x10000) == Hearing{.volume = 65536, .pan = 37450});
    CHECK(hear_stereo(CAMERA, {.x = pixels(-320), .y = 0}, SCREEN, 0x10000) == Hearing{.volume = 65536, .pan = -37450});
}

TEST_CASE("height above the camera quietens both ears alike", "[stereo]") {
    CHECK(hear_stereo(CAMERA, {.x = 0, .y = pixels(400)}, SCREEN, 0x10000) == Hearing{.volume = 35344, .pan = 0});
}

TEST_CASE("the listener need not be at the origin", "[stereo]") {
    CHECK(hear_stereo({.x = pixels(100), .y = pixels(50)}, {.x = pixels(1000), .y = pixels(50)}, SCREEN, 0x10000) ==
          Hearing{.volume = 31280, .pan = 20069});
}

TEST_CASE("a negative spacing swaps the ears", "[stereo]") {
    CHECK(hear_stereo(CAMERA, {.x = pixels(5), .y = 0}, -SCREEN, 0x10000) == Hearing{.volume = 49535, .pan = -768});
}

TEST_CASE("the spacing is held to 32 bits either way", "[stereo]") {
    const Hearing wide = hear_stereo(CAMERA, {.x = pixels(5), .y = 0}, 0x7FFF0000, 1);
    const Hearing wide_left = hear_stereo(CAMERA, {.x = pixels(5), .y = 0}, 0x7FFF0000, -1);
    CHECK(wide.volume == wide_left.volume);
    CHECK(wide.pan == -wide_left.pan);
    CHECK(wide.volume > 0);
}

TEST_CASE("where WA.exe divides by zero, the sound is silent", "[stereo]") {
    CHECK(hear_stereo(CAMERA, CAMERA, SCREEN, 0) == Hearing{.volume = 0, .pan = 0});
    CHECK(hear_stereo(CAMERA, CAMERA, 1, 0x10000) == Hearing{.volume = 0, .pan = 0});
    CHECK(hear_stereo(CAMERA, {.x = pixels(3), .y = 0}, 1, 0x10000) == Hearing{.volume = 0, .pan = 0});
}

TEST_CASE("a stereo setting of 0 hears everything fully in the middle", "[stereo]") {
    CHECK(hear(CAMERA, {.x = pixels(5000), .y = pixels(-90)}, 640, 0) == Hearing{.volume = 0x10000, .pan = 0});
    CHECK(hear(CAMERA, {.x = pixels(320), .y = 0}, 640, 0x10000) == Hearing{.volume = 65536, .pan = 37450});
}
