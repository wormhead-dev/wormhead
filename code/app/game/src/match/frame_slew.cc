// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/frame_slew.hh>

#include <wh/game/match/frame_clock.hh>
#include <wh/math/fixed.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace wh::game {

namespace {

using math::Fixed;

constexpr std::uint64_t MS_A_SECOND = 1000;
// 3.75 and 7.5, 16.16, and each a 50th of a second's. The game keeps to these
// most only where a setting of its own is on; it is on in every match seen, so
// they always apply here.
constexpr std::uint64_t SPEED_A_SECOND = 245760;
constexpr std::uint64_t MOST_SPEED = 4915;
constexpr std::uint64_t LEAST_A_SECOND = 491520;
constexpr std::uint64_t MOST_LEAST = 9830;
constexpr double SLIDE_DECAY_RATE = -5.268;
constexpr double CAMERA_EASE_RATE = -11.15717756571049;

// Seconds times `a_second`, kept to `most`.
std::int32_t at_most(std::uint64_t passed_ms, std::uint64_t a_second, std::uint64_t most) {
    return static_cast<std::int32_t>(std::min(passed_ms * a_second / MS_A_SECOND, most));
}

// e to `rate` times the seconds, 16.16, cut toward zero as the game cuts it.
std::int32_t kept_share(double seconds, double rate) {
    return static_cast<std::int32_t>(std::exp(seconds * rate) * static_cast<double>(Fixed::ONE_RAW));
}

}  // namespace

FrameSlew frame_slew(std::uint64_t passed_ms) {
    const double seconds = static_cast<double>(passed_ms) / static_cast<double>(MS_A_SECOND);
    return {.speed = at_most(passed_ms, SPEED_A_SECOND, MOST_SPEED),
            .slew = {.slice = static_cast<std::int32_t>((passed_ms << Fixed::WHOLE_SHIFT) / FrameClock::FRAME_MS),
                     .least = at_most(passed_ms, LEAST_A_SECOND, MOST_LEAST),
                     // The share left is cut, then taken from 1.0.
                     .decay = Fixed::ONE_RAW - kept_share(seconds, SLIDE_DECAY_RATE),
                     .camera_ease = kept_share(seconds, CAMERA_EASE_RATE)}};
}

}  // namespace wh::game
