// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/engine_timing.hh>

#include <wh/math/fixed.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>

using wh::game::EngineTiming;

namespace {

constexpr std::int32_t ONE = wh::math::Fixed::ONE_RAW;
constexpr std::int32_t HALF = ONE / 2;
constexpr std::uint64_t SECOND_MS = 1000;
constexpr std::uint64_t FRAME_MS = 20;
constexpr std::uint64_t QUARTER_SECOND_MS = 250;

// The frames a second of time makes, a 50th of a second at a time.
std::size_t frames_a_second(EngineTiming& timing) {
    std::size_t frames = 0;
    for (std::uint64_t passed = 0; passed < SECOND_MS; passed += FRAME_MS) {
        frames += timing.frames(FRAME_MS);
    }

    return frames;
}

}  // namespace

TEST_CASE("a recording's engine runs 50 frames a second at the speed it started at", "[game]") {
    EngineTiming timing(ONE);
    CHECK(timing.normal());
    CHECK(timing.frames(0) == 0);
    CHECK(timing.frames(19) == 0);
    CHECK(timing.toward_next() == ONE * 19 / 20);
    CHECK(timing.frames(1) == 1);
    CHECK(timing.toward_next() == 0);
    CHECK(frames_a_second(timing) == 50);

    // A scale that isn't above 0 is 1.0.
    EngineTiming unscaled(0);
    CHECK(frames_a_second(unscaled) == 50);
}

TEST_CASE("a digit's speed runs the engine faster or slower, as its frame-time scale over the normal one", "[game]") {
    // The settings' frame time scale.
    constexpr std::int32_t NORMAL = ONE;
    EngineTiming timing(NORMAL);

    // 3: four halves, twice as fast.
    timing.set_speed(ONE, NORMAL * 4 / 2);
    CHECK_FALSE(timing.normal());
    CHECK(frames_a_second(timing) == 100);

    // Shift and 3: half as fast.
    timing.set_speed(4 * HALF, NORMAL);
    CHECK(frames_a_second(timing) == 25);

    // 1: as recorded.
    timing.set_speed(ONE, NORMAL);
    CHECK(timing.normal());
    CHECK(frames_a_second(timing) == 50);
}

TEST_CASE("a new speed keeps the share of a frame already passed", "[game]") {
    EngineTiming timing(ONE);
    CHECK(timing.frames(10) == 0);
    CHECK(timing.toward_next() == HALF);
    timing.set_speed(ONE, 2 * ONE);
    CHECK(timing.toward_next() == HALF);
    // Half of a 10 ms frame is left.
    CHECK(timing.frames(4) == 0);
    CHECK(timing.frames(1) == 1);
}

TEST_CASE("a displayed frame's time is capped at a quarter second, or four frames when those are longer", "[game]") {
    EngineTiming timing(ONE);
    CHECK(timing.frames(SECOND_MS) == 12);
    // A slow motion's four frames are longer: 8 a frame's 20 ms.
    constexpr std::int32_t EIGHTH = 8;
    timing.set_speed(EIGHTH * ONE, ONE);
    CHECK(timing.frames(SECOND_MS) == 4);
    // The longest time passed doesn't overflow at the fastest speed.
    timing.set_speed(ONE, 0x7FFF'FFFF);
    CHECK(timing.frames(UINT64_MAX) > 0);
}

TEST_CASE("S pauses the engine, and each S after allows one frame on", "[game]") {
    EngineTiming timing(ONE);
    CHECK(timing.frames(10) == 0);
    timing.step();
    CHECK(timing.toward_next() == 0);
    CHECK(timing.frames(SECOND_MS) == 0);

    // A frame a displayed frame, as many as were allowed.
    timing.step();
    timing.step();
    CHECK(timing.frames(FRAME_MS) == 1);
    CHECK(timing.frames(FRAME_MS) == 1);
    CHECK(timing.frames(FRAME_MS) == 0);

    // A digit runs it free again.
    timing.set_speed(ONE, ONE);
    CHECK(frames_a_second(timing) == 50);
}

TEST_CASE("the time a displayed frame's input reads is capped as its frames are", "[game]") {
    EngineTiming timing(ONE);
    CHECK(timing.capped_ms(FRAME_MS) == FRAME_MS);
    CHECK(timing.elapsed(FRAME_MS) == ONE);
    CHECK(timing.elapsed(FRAME_MS / 2) == HALF);
    // A quarter of a second, 12.5 frames.
    CHECK(timing.capped_ms(SECOND_MS) == QUARTER_SECOND_MS);
    CHECK(timing.elapsed(SECOND_MS) == ONE * 25 / 2);
    // The longest time passed is still a quarter of a second.
    CHECK(timing.elapsed(UINT64_MAX) == ONE * 25 / 2);

    // A slow motion's four frames are longer: 8 a frame's 20 ms.
    constexpr std::int32_t EIGHTH = 8;
    timing.set_speed(EIGHTH * ONE, ONE);
    CHECK(timing.capped_ms(SECOND_MS) == FRAME_MS * 4 * EIGHTH);
    CHECK(timing.elapsed(SECOND_MS) == 4 * EIGHTH * ONE);
}

TEST_CASE("the engine frames may take three times their time, ten at a speed of the keys'", "[game]") {
    constexpr std::uint64_t NS_A_MS = 1'000'000;
    EngineTiming timing(ONE);
    CHECK(timing.allowance_ns(FRAME_MS) == 3 * FRAME_MS * NS_A_MS);
    // The capped time, not the time passed.
    CHECK(timing.allowance_ns(SECOND_MS) == 3 * QUARTER_SECOND_MS * NS_A_MS);

    timing.set_speed(ONE, 2 * ONE);
    CHECK(timing.allowance_ns(FRAME_MS) == 10 * FRAME_MS * NS_A_MS);
    timing.set_speed(ONE, ONE);
    CHECK(timing.allowance_ns(FRAME_MS) == 3 * FRAME_MS * NS_A_MS);

    // S sets a speed of its own, 1 over 1.
    timing.step();
    CHECK_FALSE(timing.normal());
    CHECK(timing.allowance_ns(FRAME_MS) == 10 * FRAME_MS * NS_A_MS);
}

TEST_CASE("S's speed is a frame's 20 ms, whatever the speed before", "[game]") {
    EngineTiming timing(ONE);
    // A slow motion's cap is its four frames.
    constexpr std::int32_t EIGHTH = 8;
    timing.set_speed(EIGHTH * ONE, ONE);
    CHECK(timing.capped_ms(SECOND_MS) == FRAME_MS * 4 * EIGHTH);
    timing.step();
    timing.step();
    CHECK(timing.capped_ms(SECOND_MS) == QUARTER_SECOND_MS);
    CHECK(timing.frames(FRAME_MS) == 1);
    CHECK(timing.frames(FRAME_MS) == 0);
}
