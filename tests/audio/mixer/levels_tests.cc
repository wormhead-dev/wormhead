// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio levels: DirectSound's millibel law in integers, checked against
// the floating-point formula, and the pan's attenuation of the other side.
#include <wh/audio/mixer/levels.hh>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <cstdlib>

using wh::audio::linear_gain;
using wh::audio::stereo_gain;
using wh::audio::StereoGain;
using wh::audio::UNITY_GAIN;

TEST_CASE("the gain is unity at 0 mB and silence at -10000 mB or beyond", "[levels]") {
    CHECK(linear_gain(0) == UNITY_GAIN);
    CHECK(linear_gain(500) == UNITY_GAIN);
    CHECK(linear_gain(-10000) == 0);
    CHECK(linear_gain(-20000) == 0);
}

TEST_CASE("every attenuation is within one step of 10^(mB / 2000)", "[levels]") {
    std::int32_t previous = UNITY_GAIN;

    for (std::int32_t millibels = -1; millibels > -10000; --millibels) {
        const std::int32_t gain = linear_gain(millibels);
        const double exact = 32768.0 * std::pow(10.0, millibels / 2000.0);
        CHECK(std::abs(gain - exact) <= 1.0);
        CHECK(gain <= previous);
        previous = gain;
    }
}

TEST_CASE("known levels: -6.02 dB is a half, -20 dB a tenth", "[levels]") {
    CHECK(linear_gain(-602) == 16385);  // 32768 * 10^-0.301 = 16385.05
    CHECK(linear_gain(-2000) == 3277);
}

TEST_CASE("a pan quietens the other side by its size", "[levels]") {
    CHECK(stereo_gain(0, 0) == StereoGain{.left = UNITY_GAIN, .right = UNITY_GAIN});
    CHECK(stereo_gain(0, 2000) == StereoGain{.left = 3277, .right = UNITY_GAIN});
    CHECK(stereo_gain(0, -2000) == StereoGain{.left = UNITY_GAIN, .right = 3277});
    CHECK(stereo_gain(-602, 602) == StereoGain{.left = linear_gain(-1204), .right = 16385});
}

TEST_CASE("levels and pans outside DirectSound's ranges are clamped", "[levels]") {
    CHECK(stereo_gain(100, 0) == stereo_gain(0, 0));
    CHECK(stereo_gain(-30000, 0) == StereoGain{});
    CHECK(stereo_gain(0, 30000) == StereoGain{.left = 0, .right = UNITY_GAIN});
    CHECK(stereo_gain(0, -30000) == StereoGain{.left = UNITY_GAIN, .right = 0});
}
