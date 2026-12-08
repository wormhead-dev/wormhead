// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio classic stereo -- how loud a sound at a point of the landscape
// is, and on which side, in WA.exe 3.8.1: two ears half a width either side
// of the camera, each hearing d^2 / (d^2 + dy^2 + dx_ear^2) with d = sqrt(3)/2
// of the width, all in 16.16 with 64-bit intermediates.
#pragma once

#include <cstdint>

namespace wh::audio::classic {

struct Point {
    std::int32_t x = 0;  // 16.16
    std::int32_t y = 0;
    friend bool operator==(const Point&, const Point&) = default;
};

// What a source sounds like from the listener: `volume` (16.16, 0..1) the
// louder ear's, `pan` (16.16, -1..1) right minus left.
struct Hearing {
    std::int32_t volume = 0x10000;
    std::int32_t pan = 0;
    friend bool operator==(const Hearing&, const Hearing&) = default;
};

// The game's stereo ears: `width` and `separation` are the numerator and
// denominator of the ear spacing, (width << 16) / separation. WA.exe
// divides by zero when the separation is 0, and when the ears touch (a
// spacing of at most 1/65536) with the source on one of them; both are
// silence here.
[[nodiscard]] Hearing hear_stereo(Point listener, Point source, std::int32_t width, std::int32_t separation);

// Full volume in the middle when the stereo setting is 0; otherwise
// hear_stereo with the display's width (whole pixels) as 16.16 and the
// setting as the separation.
[[nodiscard]] Hearing hear(Point listener, Point source, std::int32_t display_width, std::int32_t stereo_setting);

}  // namespace wh::audio::classic
