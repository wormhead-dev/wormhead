// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/match/frame_clock.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>

using wh::game::FrameClock;

TEST_CASE("the clock starts with no frame due, then gives one every 20 ms", "[game]") {
    FrameClock clock;
    CHECK(clock.advance(1000) == 0);
    CHECK(clock.advance(1019) == 0);
    CHECK(clock.advance(1020) == 1);
    CHECK(clock.advance(1039) == 0);
    CHECK(clock.advance(1059) == 1);
    CHECK(clock.advance(1060) == 1);
}

TEST_CASE("a second of the app's time is 50 frames, however it's cut", "[game]") {
    constexpr std::uint64_t START_MS = 5;
    constexpr std::uint64_t SECOND_MS = 1000;
    constexpr std::size_t FRAMES_A_SECOND = 50;
    // Off the frames' beat, as a display's frames are.
    constexpr std::uint64_t EVERY_MS = 17;

    FrameClock every_millisecond;
    FrameClock every_frame_or_so;
    std::size_t one = every_millisecond.advance(START_MS);
    std::size_t other = every_frame_or_so.advance(START_MS);
    for (std::uint64_t now = START_MS + 1; now <= START_MS + SECOND_MS; ++now) {
        one += every_millisecond.advance(now);
        if (now % EVERY_MS == 0 || now == START_MS + SECOND_MS) {
            other += every_frame_or_so.advance(now);
        }
    }

    CHECK(one == FRAMES_A_SECOND);
    CHECK(other == FRAMES_A_SECOND);
}

TEST_CASE("frames a little late are caught up together", "[game]") {
    FrameClock clock;
    CHECK(clock.advance(0) == 0);
    CHECK(clock.advance(65) == 3);
    // On the clock's own times: the next is due at 80, not 85.
    CHECK(clock.advance(79) == 0);
    CHECK(clock.advance(80) == 1);
}

TEST_CASE("a gap up to 250 ms is caught up in whole frames, 12 at most", "[game]") {
    constexpr std::size_t MOST_FRAMES = 12;

    FrameClock clock;
    CHECK(clock.advance(0) == 0);
    CHECK(clock.advance(FrameClock::MOST_GAP_MS) == MOST_FRAMES);
    CHECK(clock.advance(259) == 0);
    CHECK(clock.advance(260) == 1);
}

TEST_CASE("a longer gap sets the clock to now with no frame, and it goes on from then", "[game]") {
    FrameClock clock;
    CHECK(clock.advance(0) == 0);
    CHECK(clock.advance(2000) == 0);
    CHECK(clock.advance(2019) == 0);
    CHECK(clock.advance(2020) == 1);
    CHECK(clock.advance(2250) == 11);
    // The gap is from the last frame counted: 251 ms past the one at 2240.
    CHECK(clock.advance(2491) == 0);
    CHECK(clock.advance(2511) == 1);
}

TEST_CASE("time that goes back gives no frame, and the clock goes on from then", "[game]") {
    FrameClock clock;
    CHECK(clock.advance(500) == 0);
    CHECK(clock.advance(100) == 0);
    CHECK(clock.advance(119) == 0);
    CHECK(clock.advance(120) == 1);
}

TEST_CASE("the clock says how far the time is toward the next frame", "[game]") {
    constexpr std::int32_t WHOLE = 0x10000;

    FrameClock clock;
    CHECK(clock.toward_next() == 0);
    CHECK(clock.advance(1000) == 0);
    CHECK(clock.toward_next() == 0);
    CHECK(clock.advance(1005) == 0);
    CHECK(clock.toward_next() == WHOLE / 4);
    CHECK(clock.advance(1019) == 0);
    CHECK(clock.toward_next() == WHOLE * 19 / 20);
    // On a frame's own time the picture is the frame's.
    CHECK(clock.advance(1020) == 1);
    CHECK(clock.toward_next() == 0);
    CHECK(clock.advance(1070) == 2);
    CHECK(clock.toward_next() == WHOLE / 2);
}

TEST_CASE("after a long gap, and when the time goes back, the picture is a frame's own", "[game]") {
    FrameClock clock;
    CHECK(clock.advance(0) == 0);
    CHECK(clock.advance(2007) == 0);
    CHECK(clock.toward_next() == 0);
    CHECK(clock.advance(1000) == 0);
    CHECK(clock.toward_next() == 0);
}

TEST_CASE("the clock says how long the app took between two advances", "[game]") {
    FrameClock clock;
    CHECK(clock.passed_ms() == 0);
    CHECK(clock.advance(1000) == 0);
    CHECK(clock.passed_ms() == 0);
    CHECK(clock.advance(1017) == 0);
    CHECK(clock.passed_ms() == 17);
    CHECK(clock.advance(1400) == 0);
    CHECK(clock.passed_ms() == 383);
    CHECK(clock.advance(1300) == 0);
    CHECK(clock.passed_ms() == 0);
    CHECK(clock.advance(1310) == 0);
    CHECK(clock.passed_ms() == 10);
}
