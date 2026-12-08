// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/effects/screen_fade.hh>

#include <wh/math/fixed.hh>
#include <wh/renderer/match_view/hud/hud_binding.hh>
#include <wh/sim/frame_rate.hh>

#include <algorithm>

namespace wh::renderer::match_view {

namespace {

// The flash's target is its strength plus this, so a flash's step leaves it
// above 0.
constexpr std::int32_t TARGET_FLOOR = 13107;
constexpr std::int32_t SCREEN_WEIGHT = 3;
constexpr std::int32_t RAMP = 3932;

}  // namespace

void ScreenFade::after_step(const sim::MatchState& match) {
    const sim::Manager* const manager = find_manager(match);
    if (manager == nullptr || manager->frame.flash_target == 0) {
        return;
    }

    const auto& frame = manager->frame;
    state_.water_flash = frame.flash_target - TARGET_FLOOR;

    if (frame.flash_progress < 0) {
        state_.screen_flash = 0;
        return;
    }

    // The progress the step read, before it moved on.
    const std::int32_t moved =
        frame.flash_seconds != 0 ? math::Fixed::ONE_RAW / (sim::FRAMES_A_SECOND * frame.flash_seconds) : 0;
    const std::int32_t progress = frame.flash_progress - moved;
    state_.screen_flash = std::clamp(math::Fixed::ONE_RAW - (SCREEN_WEIGHT * progress), 0, math::Fixed::ONE_RAW);
}

void ScreenFade::tick(bool to_black) {
    const std::int32_t target = to_black ? math::Fixed::ONE_RAW : 0;
    if (state_.to_black > target) {
        state_.to_black -= RAMP;
    } else if (state_.to_black < target) {
        state_.to_black += RAMP;
    }

    state_.to_black = std::clamp(state_.to_black, 0, math::Fixed::ONE_RAW);
}

}  // namespace wh::renderer::match_view
