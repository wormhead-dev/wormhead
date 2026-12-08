// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/match/frame_clock.hh>

#include <wh/math/fixed.hh>

#include <cstddef>
#include <cstdint>

namespace wh::game {

std::size_t FrameClock::advance(std::uint64_t now_ms) {
    passed_ms_ = last_ms_ && now_ms > *last_ms_ ? now_ms - *last_ms_ : 0;
    last_ms_ = now_ms;

    std::size_t frames = 0;
    if (!clock_ms_ || now_ms < *clock_ms_ || now_ms - *clock_ms_ > MOST_GAP_MS) {
        clock_ms_ = now_ms;
    } else {
        const std::uint64_t whole = (now_ms - *clock_ms_) / FRAME_MS;
        *clock_ms_ += whole * FRAME_MS;
        frames = static_cast<std::size_t>(whole);
    }

    toward_next_ =
        static_cast<std::int32_t>((now_ms - *clock_ms_) * static_cast<std::uint64_t>(math::Fixed::ONE_RAW) / FRAME_MS);
    return frames;
}

}  // namespace wh::game
