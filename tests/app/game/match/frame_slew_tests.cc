// SPDX-License-Identifier: GPL-3.0-or-later
// wh::game::frame_slew: the engine timing's numbers for a displayed frame, as
// WA.exe works them out from the frame's time.
#include <match/frame_slew.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using wh::game::frame_slew;

TEST_CASE("an engine frame's time slides the menu by 0.075, the confirmation by 0.15 and the camera's weight is 0.8",
          "[game]") {
    constexpr std::uint64_t FRAME_MS = 20;
    const wh::game::FrameSlew slew = frame_slew(FRAME_MS);
    CHECK(slew.speed == 4915);
    CHECK(slew.slew.slice == 0x10000);
    CHECK(slew.slew.least == 9830);
    // 1.0 less e to -5.268 times 0.02 s, which is cut before it is taken
    // away: 65536 - 58982.
    CHECK(slew.slew.decay == 6554);
    CHECK(slew.slew.camera_ease == 52428);
}

TEST_CASE("a frame's share of the distance takes the share left from 1.0 after cutting it", "[game]") {
    CHECK(frame_slew(1).slew.decay == 345);
    CHECK(frame_slew(16).slew.decay == 5298);
    CHECK(frame_slew(33).slew.decay == 10458);
    CHECK(frame_slew(0).slew.decay == 0);
    CHECK(frame_slew(0).slew.camera_ease == 0x10000);
}

TEST_CASE("a short frame slides by its seconds, and a long one by an engine frame's at most", "[game]") {
    const wh::game::FrameSlew short_frame = frame_slew(10);
    CHECK(short_frame.speed == 2457);
    CHECK(short_frame.slew.least == 4915);
    CHECK(short_frame.slew.slice == 0x8000);

    const wh::game::FrameSlew long_frame = frame_slew(100);
    CHECK(long_frame.speed == 4915);
    CHECK(long_frame.slew.least == 9830);
    // The frame's length isn't kept to an engine frame's.
    CHECK(long_frame.slew.slice == 0x50000);
    CHECK(long_frame.slew.decay == 26838);
    CHECK(long_frame.slew.camera_ease == 21474);
}
