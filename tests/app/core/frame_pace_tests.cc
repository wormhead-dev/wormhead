// SPDX-License-Identifier: GPL-3.0-or-later
#include <frame_pace.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <limits>
#include <optional>
#include <tuple>

using wh::app::FramePace;

namespace {

constexpr std::uint64_t START_NS = 5'000'000'000;
// A frame's time at 50 frames a second, and at FALLBACK_RATE, 60, to the
// nearest nanosecond.
constexpr std::uint64_t FRAME_AT_50_NS = 20'000'000;
constexpr std::uint64_t FRAME_AT_60_NS = 16'666'667;

}  // namespace

TEST_CASE("the first frame starts at once, and each after it a frame's time after the last", "[frame_pace]") {
    FramePace pace;
    CHECK(pace.next_start_ns(START_NS, 50.0F) == START_NS);
    CHECK(pace.next_start_ns(START_NS + 1, 50.0F) == START_NS + FRAME_AT_50_NS);
    // A frame drawn in no time waits as long; one that took a while waits
    // what's left of its frame's time.
    CHECK(pace.next_start_ns(START_NS + FRAME_AT_50_NS, 50.0F) == START_NS + (2 * FRAME_AT_50_NS));
    CHECK(pace.next_start_ns(START_NS + (3 * FRAME_AT_50_NS) - 1, 50.0F) == START_NS + (3 * FRAME_AT_50_NS));
}

TEST_CASE("a loop a frame or more behind starts its next frame at once, and goes on from there", "[frame_pace]") {
    FramePace pace;
    std::ignore = pace.next_start_ns(START_NS, 50.0F);
    const std::uint64_t late = START_NS + (5 * FRAME_AT_50_NS) + 1;
    CHECK(pace.next_start_ns(late, 50.0F) == late);
    CHECK(pace.next_start_ns(late + 1, 50.0F) == late + FRAME_AT_50_NS);
}

TEST_CASE("frames come at the screen's own rate, and at 60 a second when it says none", "[frame_pace]") {
    const std::optional<float> rate =
        GENERATE(std::optional<float>(), std::optional(0.0F), std::optional(-1.0F),
                 std::optional(std::numeric_limits<float>::quiet_NaN()), std::optional(FramePace::FALLBACK_RATE));
    FramePace pace;
    std::ignore = pace.next_start_ns(START_NS, rate);
    CHECK(pace.next_start_ns(START_NS, rate) == START_NS + FRAME_AT_60_NS);
}
