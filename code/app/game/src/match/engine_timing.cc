// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/engine_timing.hh>

#include <wh/game/match/frame_clock.hh>
#include <wh/math/fixed.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace wh::game {

namespace {

// The longest time a displayed frame passes, or the frames it may cover
// when those are longer.
constexpr std::int64_t MOST_PASSED_MS = 250;
constexpr std::int64_t MOST_PASSED_FRAMES = 4;

// The real time the frames may take, as a share of the capped time.
constexpr std::uint64_t NS_A_MS = 1'000'000;
constexpr std::uint64_t ALLOWED_AT_NORMAL_SPEED = 3;
constexpr std::uint64_t ALLOWED_AT_OTHER_SPEEDS = 10;

std::int32_t above_zero(std::int32_t scale) { return scale > 0 ? scale : math::Fixed::ONE_RAW; }

}  // namespace

EngineTiming::EngineTiming(std::int32_t time_base)
    : normal_base_(above_zero(time_base))
    , time_scale_(math::Fixed::ONE_RAW)
    , time_base_(normal_base_) {}

bool EngineTiming::normal() const { return time_scale_ == math::Fixed::ONE_RAW && time_base_ == normal_base_; }

std::int64_t EngineTiming::period() const { return static_cast<std::int64_t>(FrameClock::FRAME_MS) * time_scale_; }

std::uint64_t EngineTiming::capped_ms(std::uint64_t passed_ms) const {
    const std::int64_t most = std::max(MOST_PASSED_MS * time_base_, MOST_PASSED_FRAMES * period());
    return std::min(passed_ms, static_cast<std::uint64_t>(most / time_base_));
}

std::int32_t EngineTiming::elapsed(std::uint64_t passed_ms) const {
    const std::uint64_t frames_16 = (capped_ms(passed_ms) << math::Fixed::WHOLE_SHIFT) / FrameClock::FRAME_MS;
    return static_cast<std::int32_t>(
        std::min(frames_16, static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())));
}

std::uint64_t EngineTiming::allowance_ns(std::uint64_t passed_ms) const {
    return capped_ms(passed_ms) * NS_A_MS * (normal() ? ALLOWED_AT_NORMAL_SPEED : ALLOWED_AT_OTHER_SPEEDS);
}

std::size_t EngineTiming::frames(std::uint64_t passed_ms) {
    if (allowed_ >= 0) {
        // A recording takes one of the allowed frames a displayed frame.
        left_ = 0;
        if (allowed_ == 0) {
            return 0;
        }

        --allowed_;
        return 1;
    }

    const std::int64_t frame = period();
    left_ += static_cast<std::int64_t>(capped_ms(passed_ms)) * time_base_;
    const std::int64_t whole = left_ / frame;
    left_ -= whole * frame;
    return static_cast<std::size_t>(whole);
}

void EngineTiming::set_speed(std::int32_t time_scale, std::int32_t time_base) {
    const std::int64_t old_period = period();
    // The share of a frame left, 16.16, then of the new frame.
    const std::int64_t share = left_ * math::Fixed::ONE_RAW / old_period;
    time_scale_ = above_zero(time_scale);
    time_base_ = above_zero(time_base);
    left_ = share * period() / math::Fixed::ONE_RAW;
    allowed_ = -1;
}

void EngineTiming::step() {
    time_scale_ = 1;
    time_base_ = 1;
    left_ = 0;
    ++allowed_;
}

std::int32_t EngineTiming::toward_next() const {
    return static_cast<std::int32_t>(left_ * math::Fixed::ONE_RAW / period());
}

}  // namespace wh::game
