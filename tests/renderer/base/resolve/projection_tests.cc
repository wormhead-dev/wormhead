// SPDX-License-Identifier: GPL-3.0-or-later
// The drain's projections: whole-pixel differences from the camera, the
// saturation where the subtraction wraps, the depth factor with its refusal
// and fault, and the parallax origin between the anchor and the camera.
#include <resolve/projection.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <optional>

using wh::math::Fixed;
using wh::renderer::Camera;
using wh::renderer::DrainError;
using wh::renderer::ViewPoint;

namespace {

constexpr std::int32_t MOST_NEGATIVE = std::numeric_limits<std::int32_t>::min();
constexpr std::int32_t MOST_POSITIVE = std::numeric_limits<std::int32_t>::max();

constexpr Fixed raw(std::int32_t value) { return Fixed::from_raw(value); }

constexpr Fixed pixels(std::int32_t value) { return Fixed::from_int(value); }

constexpr ViewPoint point(std::int32_t x, std::int32_t y) { return {raw(x), raw(y)}; }

// The factor of a depth, or nothing when it is refused; a fault fails the test.
std::optional<Fixed> factor_of(Fixed depth) {
    const auto factor = wh::renderer::depth_factor(depth);
    REQUIRE(factor.has_value());
    return *factor;
}

}  // namespace

TEST_CASE("the view projection drops both fractions", "[projection]") {
    const Camera camera{.x = raw(0x648000), .y = pixels(50), .anchor_x = {}, .anchor_y = {}};  // 100.5, 50
    CHECK(wh::renderer::project_to_view(camera, raw(0x6EC000), pixels(40)) == point(0xA0000, -0xA0000));
}

TEST_CASE("a difference that wraps is pinned to the end of the range", "[projection]") {
    const Camera camera{.x = pixels(-1), .y = pixels(1), .anchor_x = {}, .anchor_y = {}};
    // 0x7FFF0000 - (-1.0) wraps negative: pinned high. A negative y minus a
    // positive camera that wraps positive: pinned low.
    CHECK(wh::renderer::project_to_view(camera, raw(0x7FFF0000), raw(MOST_NEGATIVE)) ==
          point(MOST_POSITIVE, MOST_NEGATIVE));
    // A difference that does not wrap is kept.
    CHECK(wh::renderer::project_to_view(camera, pixels(-5), pixels(5)) == point(-0x40000, 0x40000));
}

TEST_CASE("the depth factor is 0x1000000 over depth + 0x1000000", "[projection]") {
    CHECK(factor_of(Fixed{}) == wh::renderer::DEPTH_ZERO_FACTOR);
    CHECK(factor_of(raw(0x1000000)) == raw(0x8000));
    CHECK(factor_of(raw(-0x800000)) == raw(0x20000));
    // Sum 513, the smallest that fits: 2^40 / 513.
    CHECK(factor_of(raw(-0xFFFDFF)) == raw(2143297520));
}

TEST_CASE("a depth whose sum with 0x1000000 is not positive is refused", "[projection]") {
    CHECK(factor_of(raw(-0x1000000)) == std::nullopt);
    CHECK(factor_of(raw(-0x1000001)) == std::nullopt);
    // The sum wraps in 32 bits: a large positive depth turns it negative.
    CHECK(factor_of(raw(0x7F000001)) == std::nullopt);
}

TEST_CASE("a depth factor that does not fit in 32 bits is WA.exe's divide fault", "[projection]") {
    // Sums of 1 and 512 overflow the 16.16 division's quotient.
    CHECK(wh::renderer::depth_factor(raw(-0xFFFFFF)) == std::unexpected(DrainError::DEPTH_DIVIDE_FAULT));
    CHECK(wh::renderer::depth_factor(raw(-0xFFFE00)) == std::unexpected(DrainError::DEPTH_DIVIDE_FAULT));
}

TEST_CASE("a whole depth is refused or not, but never faults", "[projection]") {
    CHECK(wh::renderer::whole_depth_factor(raw(0x1000000)) == raw(0x8000));
    CHECK(wh::renderer::whole_depth_factor(raw(-0x1000000)) == std::nullopt);
    // The nearest whole depth to the fault: a sum of 0x10000.
    CHECK(wh::renderer::whole_depth_factor(raw(-0xFF0000)) == raw(0x1000000));
}

TEST_CASE("the scaled projection multiplies the difference by the factor", "[projection]") {
    const Camera camera{.x = pixels(10), .y = pixels(20), .anchor_x = {}, .anchor_y = {}};
    CHECK(wh::renderer::project_scaled(camera, pixels(110), pixels(220), wh::renderer::DEPTH_ZERO_FACTOR) ==
          point(0x640000, 0xC80000));
    CHECK(wh::renderer::project_scaled(camera, pixels(110), pixels(220), raw(0x8000)) == point(0x320000, 0x640000));
    CHECK(wh::renderer::project_scaled(camera, pixels(110), pixels(220), raw(0x20000)) == point(0xC80000, 0x1900000));
}

TEST_CASE("the parallax origin lies between the anchor and the camera", "[projection]") {
    const Camera camera{.x = raw(0x12C8000), .y = pixels(200), .anchor_x = pixels(100), .anchor_y = pixels(100)};
    // Factor 1: the origin is the camera's whole pixel, the position keeps its fraction.
    CHECK(wh::renderer::project_parallax(camera, raw(0x15E4000), pixels(250), wh::renderer::DEPTH_ZERO_FACTOR) ==
          point(0x324000, 0x320000));
    // Half way: origin x = (300 - 100) / 2 + 100, origin y = (200 - 100) / 2 + 100.
    CHECK(wh::renderer::project_parallax(camera, raw(0x15E4000), pixels(250), raw(0x8000)) ==
          point(0x964000, 0x640000));
}

TEST_CASE("the parallax difference saturates where it wraps", "[projection]") {
    const Camera camera{.x = pixels(5), .y = pixels(-5), .anchor_x = pixels(5), .anchor_y = pixels(-5)};
    CHECK(wh::renderer::project_parallax(camera, raw(MOST_NEGATIVE), raw(MOST_POSITIVE),
                                         wh::renderer::DEPTH_ZERO_FACTOR) == point(MOST_NEGATIVE, MOST_POSITIVE));
}
