// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/match_zoom.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace wh::app {

namespace {

// Within this many notches of its aim the scale shown settles on it.
constexpr double SETTLED = 0.01;
constexpr double MS_A_SECOND = 1000.0;

double clamped(double notch) { return std::clamp(notch, 0.0, static_cast<double>(MatchZoom::MOST_NOTCH)); }

double toward(MatchZoom::Way way) { return way == MatchZoom::Way::CLOSER ? 1.0 : -1.0; }

}  // namespace

void MatchZoom::step(std::int32_t notches) { aim_ = clamped(std::round(aim_) + notches); }

void MatchZoom::hold(Way way, bool down) {
    if (down) {
        step(way == Way::CLOSER ? 1 : -1);
        held_ = way;
        held_ms_ = 0;
        return;
    }

    if (held_ != way) {
        return;
    }

    aim_ = way == Way::CLOSER ? std::ceil(aim_) : std::floor(aim_);
    held_.reset();
}

void MatchZoom::advance(std::uint64_t now_ms) {
    const std::uint64_t passed_ms = last_ms_ && now_ms > *last_ms_ ? now_ms - *last_ms_ : 0;
    last_ms_ = now_ms;
    if (held_) {
        // The time past the delay, of this call's.
        const std::uint64_t before = std::max(held_ms_, HOLD_DELAY_MS);
        held_ms_ += passed_ms;
        if (held_ms_ > before) {
            const double moving_ms = static_cast<double>(held_ms_ - before);
            aim_ = clamped(aim_ + (toward(*held_) * HELD_NOTCHES_A_SECOND * moving_ms / MS_A_SECOND));
        }
    }

    shown_ = aim_ + ((shown_ - aim_) * std::exp(-static_cast<double>(passed_ms) / EASE_MS));
    if (std::abs(shown_ - aim_) < SETTLED) {
        shown_ = aim_;
    }
}

double MatchZoom::scale() const { return std::exp2(shown_ / NOTCHES_A_DOUBLING); }

}  // namespace wh::app
