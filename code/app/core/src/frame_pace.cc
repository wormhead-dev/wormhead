// SPDX-License-Identifier: GPL-3.0-or-later
#include <frame_pace.hh>

#include <algorithm>
#include <cmath>

namespace wh::app {

namespace {

constexpr double NS_A_SECOND = 1e9;

}  // namespace

std::uint64_t FramePace::next_start_ns(std::uint64_t now_ns, std::optional<float> rate) {
    const auto frames = static_cast<double>(rate && *rate > 0.0F ? *rate : FramePace::FALLBACK_RATE);
    const auto frame_ns = static_cast<std::uint64_t>(std::llround(NS_A_SECOND / frames));
    const std::uint64_t due = start_ns_ ? *start_ns_ + frame_ns : now_ns;
    start_ns_ = std::max(due, now_ns);
    return *start_ns_;
}

}  // namespace wh::app
