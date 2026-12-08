// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/classic/stereo.hh>

#include <wh/math/wrapping.hh>

#include <cstdint>
#include <limits>

namespace wh::audio::classic {

using math::wrapping_add;
using math::wrapping_sub;

namespace {

constexpr std::int64_t UNIT = 0x10000;
constexpr std::int32_t FULL = 0x10000;
// sqrt(3) / 2 in 16.16 (0xDDB3): the ears' distance to the line of sources.
constexpr std::int64_t EAR_DISTANCE_RATIO = 56755;
constexpr std::int64_t SPACING_LIMIT = std::numeric_limits<std::int32_t>::max();

// A 16.16 square kept on 64 bits: a 64-bit multiply, then a 64-bit signed
// divide by 0x10000.
std::int64_t square(std::int32_t value) { return static_cast<std::int64_t>(value) * value / UNIT; }

// One ear: d^2 / (d^2 + dy^2 + dx^2), the low 32 bits of the quotient.
// WA.exe then caps it at 1, which it can never pass.
std::int32_t ear(std::int64_t near, std::int64_t height, std::int32_t across) {
    const std::int64_t denominator = near + height + square(across);
    if (denominator == 0) {
        return 0;
    }

    return static_cast<std::int32_t>(static_cast<std::uint32_t>((near * UNIT) / denominator));
}

}  // namespace

// The game's stereo ears.
Hearing hear_stereo(Point listener, Point source, std::int32_t width, std::int32_t separation) {
    if (separation == 0) {
        return {.volume = 0, .pan = 0};
    }

    const std::int32_t dx = wrapping_sub(source.x, listener.x);
    const std::int32_t dy = wrapping_sub(source.y, listener.y);
    std::int64_t spacing = static_cast<std::int64_t>(width) * UNIT / separation;
    if (spacing > SPACING_LIMIT) {
        spacing = SPACING_LIMIT;
    } else if (spacing < -SPACING_LIMIT) {
        spacing = -SPACING_LIMIT;
    }

    const auto ears = static_cast<std::int32_t>(spacing);
    const std::int32_t magnitude = ears < 0 ? -ears : ears;
    // A 16.16 product: the low 32 bits of the shifted product, signed.
    const auto distance = static_cast<std::int32_t>(static_cast<std::uint32_t>((EAR_DISTANCE_RATIO * magnitude) >> 16));
    const std::int64_t near = square(distance);
    const std::int64_t height = square(dy);
    const std::int32_t half = ears / 2;
    const std::int32_t left =
        ear(near, height, static_cast<std::int32_t>(0U - static_cast<std::uint32_t>(wrapping_add(half, dx))));
    const std::int32_t right = ear(near, height, wrapping_sub(half, dx));
    return {.volume = left > right ? left : right, .pan = wrapping_sub(right, left)};
}

// The falloff the stereo setting asks for.
Hearing hear(Point listener, Point source, std::int32_t display_width, std::int32_t stereo_setting) {
    if (stereo_setting == 0) {
        return {.volume = FULL, .pan = 0};
    }

    const auto width = static_cast<std::int32_t>(static_cast<std::uint32_t>(display_width) << 16U);
    return hear_stereo(listener, source, width, stereo_setting);
}

}  // namespace wh::audio::classic
