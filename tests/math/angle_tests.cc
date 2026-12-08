// SPDX-License-Identifier: GPL-3.0-or-later
// wh::math sine, cosine, atan and atan2: the table, known angles, the
// interpolation, the quadrants and the round trip. Agreement with WA.exe on
// every angle was checked inside WA.exe.
#include <wh/math/angle.hh>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <numbers>

using wh::math::Angle;
using wh::math::Fixed;

namespace {

Angle angle(std::uint32_t units) { return Angle{static_cast<std::uint16_t>(units)}; }

// The shortest distance between two angles, in units.
int angle_error(Angle a, Angle b) {
    const int difference = static_cast<std::int16_t>(static_cast<std::uint16_t>(a.units - b.units));
    return std::abs(difference);
}

}  // namespace

TEST_CASE("the table is trunc(sin(2 pi i / 1024) * 65536)", "[angle]") {
    const auto& table = wh::math::sine_table();
    for (std::size_t index = 0; index < table.size(); ++index) {
        const double exact = std::sin(2 * std::numbers::pi * static_cast<double>(index) / 1024) * 65536;
        CHECK(table[index] == static_cast<std::int32_t>(exact));
    }
}

TEST_CASE("sine and cosine at the quarter turns", "[angle]") {
    CHECK(wh::math::sine(angle(0)) == Fixed::from_raw(0));
    CHECK(wh::math::sine(wh::math::QUARTER_TURN) == Fixed::from_int(1));
    CHECK(wh::math::sine(wh::math::HALF_TURN) == Fixed::from_raw(0));
    CHECK(wh::math::sine(angle(0xC000)) == Fixed::from_int(-1));
    CHECK(wh::math::cosine(angle(0)) == Fixed::from_int(1));
    CHECK(wh::math::cosine(wh::math::HALF_TURN) == Fixed::from_int(-1));
    CHECK(wh::math::cosine(angle(0xC000)) == Fixed::from_raw(0));
}

TEST_CASE("between table steps the value is interpolated", "[angle]") {
    // Half way through the first step: 402 / 2.
    CHECK(wh::math::sine(angle(32)) == Fixed::from_raw(201));
    // A step's end is the next step's start.
    CHECK(wh::math::sine(angle(64)) == Fixed::from_raw(402));
    // The last step of a turn interpolates toward the table's 1024th entry.
    CHECK(wh::math::sine(angle(0xFFFF)).raw() == -402 + (402 * (0x3F << 10) >> 16));

    // Cosine reads the same table a quarter ahead.
    for (std::uint32_t units = 0; units < 0x10000; units += 37) {
        CHECK(wh::math::cosine(angle(units)) == wh::math::sine(angle(units + 0x4000)));
    }
}

TEST_CASE("atan of slopes", "[angle]") {
    CHECK(wh::math::atan(Fixed::from_raw(0)) == angle(0));
    CHECK(angle_error(wh::math::atan(Fixed::from_int(1)), angle(0x2000)) <= 2);
    CHECK(angle_error(wh::math::atan(Fixed::from_int(-1)), angle(0xE000)) <= 2);
    // Steep slopes use the reciprocal and approach a quarter turn.
    CHECK(angle_error(wh::math::atan(Fixed::from_int(1000)), angle(0x4000)) <= 12);
    CHECK(angle_error(wh::math::atan(Fixed::from_int(-1000)), angle(0xC000)) <= 12);
    CHECK(angle_error(wh::math::atan(Fixed::from_int(2)), angle(0x2D1C)) <= 4);
}

TEST_CASE("atan2 in every quadrant", "[angle]") {
    const Fixed one = Fixed::from_int(1);
    const Fixed zero;
    CHECK(wh::math::atan2(zero, one) == angle(0));
    CHECK(angle_error(wh::math::atan2(one, zero), angle(0x4000)) <= 1);
    CHECK(angle_error(wh::math::atan2(zero, -one), angle(0x8000)) <= 1);
    CHECK(angle_error(wh::math::atan2(-one, zero), angle(0xC000)) <= 1);
    CHECK(angle_error(wh::math::atan2(one, one), angle(0x2000)) <= 2);
    CHECK(angle_error(wh::math::atan2(one, -one), angle(0x6000)) <= 2);
    CHECK(angle_error(wh::math::atan2(-one, -one), angle(0xA000)) <= 2);
    CHECK(angle_error(wh::math::atan2(-one, one), angle(0xE000)) <= 2);
    // Vectors shorter than 6 raw units in |x| + |y| have no direction.
    CHECK(wh::math::atan2(Fixed::from_raw(3), Fixed::from_raw(2)) == angle(0));
    CHECK(wh::math::atan2(Fixed::from_raw(-3), Fixed::from_raw(-3)) != angle(0));
}

TEST_CASE("atan2 of sine and cosine gives the angle back", "[angle]") {
    int worst = 0;

    for (std::uint32_t units = 0; units < 0x10000; ++units) {
        const Angle original = angle(units);
        const Angle back = wh::math::atan2(wh::math::sine(original), wh::math::cosine(original));
        worst = std::max(worst, angle_error(back, original));
    }

    CHECK(worst <= 12);
}
