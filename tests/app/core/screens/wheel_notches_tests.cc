// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/wheel_notches.hh>

#include <catch2/catch_test_macros.hpp>

#include <limits>

using wh::app::WheelNotches;

TEST_CASE("a wheel's turns of a notch are a notch each, either way", "[app]") {
    WheelNotches wheel;
    CHECK(wheel.turn(1.0F) == 1);
    CHECK(wheel.turn(-1.0F) == -1);
    CHECK(wheel.turn(3.0F) == 3);
    CHECK(wheel.turn(0.0F) == 0);
}

TEST_CASE("a wheel's parts of a notch are a notch once they add up to one", "[app]") {
    WheelNotches wheel;
    CHECK(wheel.turn(0.5F) == 0);
    CHECK(wheel.turn(0.5F) == 1);
    // A quarter less is carried back, and the last quarter is a notch back.
    CHECK(wheel.turn(-0.75F) == 0);
    CHECK(wheel.turn(-0.25F) == -1);
    // A part carried keeps its way: one and a half is one, and a half more two.
    CHECK(wheel.turn(1.5F) == 1);
    CHECK(wheel.turn(0.5F) == 1);
}

TEST_CASE("a wheel turned further than any wheel turns carries no more than its most", "[app]") {
    WheelNotches wheel;
    CHECK(wheel.turn(1e10F) == static_cast<int>(WheelNotches::MOST_CARRIED));
    CHECK(wheel.turn(std::numeric_limits<float>::max()) == static_cast<int>(WheelNotches::MOST_CARRIED));
    // Nothing of them is carried on.
    CHECK(wheel.turn(-1.0F) == -1);
    CHECK(wheel.turn(std::numeric_limits<float>::lowest()) == -static_cast<int>(WheelNotches::MOST_CARRIED));
    CHECK(wheel.turn(1.0F) == 1);
}

TEST_CASE("a wheel's turn that is no number is none, and keeps what was carried", "[app]") {
    for (const float turn : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                             -std::numeric_limits<float>::infinity()}) {
        CAPTURE(turn);
        WheelNotches wheel;
        CHECK(wheel.turn(0.5F) == 0);
        CHECK(wheel.turn(turn) == 0);
        CHECK(wheel.turn(0.5F) == 1);
        CHECK(wheel.turn(turn) == 0);
        CHECK(wheel.turn(-1.0F) == -1);
    }
}
