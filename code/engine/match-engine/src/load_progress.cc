// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/load_progress.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cassert>
#include <cstdlib>

namespace wh::match_engine {

namespace {

// The loading's total: the sprites', and with sound the effects' and each
// team's speech.
constexpr std::int32_t SPRITE_STEPS = 685;
constexpr std::int32_t EFFECT_STEPS = 126;
constexpr std::int32_t TEAM_STEPS = 56;
// The last percent before the first step, so that it publishes.
constexpr std::int32_t NONE_PUBLISHED = -100;
// How far the percent moves before a step publishes again.
constexpr std::int32_t PUBLISH_DISTANCE = 4;
constexpr std::int32_t WHOLE = 100;

}  // namespace

std::int32_t LoadProgress::total_steps(bool sound, std::int32_t teams) {
    if (!sound) {
        return SPRITE_STEPS;
    }

    return math::wrapping_add(SPRITE_STEPS, math::wrapping_add(math::wrapping_mul(TEAM_STEPS, teams), EFFECT_STEPS));
}

LoadProgress::LoadProgress(std::int32_t total) : total_(total), last_percent_(NONE_PUBLISHED) { assert(total > 0); }

std::optional<LoadPublished> LoadProgress::advance() {
    step_ = math::wrapping_add(step_, 1);
    const std::int32_t percent = math::wrapping_mul(WHOLE, step_) / total_;
    if (std::abs(last_percent_ - percent) < PUBLISH_DISTANCE) {
        return std::nullopt;
    }

    // The percent held is the one worked out, past 100 or not; only what is
    // handed on is held to 100.
    last_percent_ = percent;
    return LoadPublished{.percent = std::min(percent, WHOLE),
                         .phase = math::wrapping_mul(step_, math::Fixed::ONE_RAW) / total_};
}

}  // namespace wh::match_engine
