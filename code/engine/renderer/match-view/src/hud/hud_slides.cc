// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/hud_slides.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

namespace wh::renderer::match_view {

namespace {

using math::wrapping_add;
using math::wrapping_sub;

constexpr std::int32_t IN_PLACE = 0x10000;
constexpr std::int32_t OUT_STEP = 0xCCC;
constexpr std::int32_t REPLAY_SNAP = 0x1999;
// Message DISPLAY_FRAME's step: the speed times 43690 / 65536, two-thirds.
constexpr std::int64_t STEP_SCALE = 43690;

// The absolute value as WA.exe computes it: the distance, wrapping at INT_MIN
// as the code does.
std::int32_t distance(std::int32_t target, std::int32_t current) {
    const std::int32_t difference = wrapping_sub(target, current);
    return difference < 0 ? wrapping_sub(0, difference) : difference;
}

// The two smoothings' shared move: snap within `step`, else one step
// toward the target, the overshoot taken back.
void move_toward(std::int32_t& value, std::int32_t target, std::int32_t step) {
    if (distance(target, value) <= step) {
        value = target;
        return;
    }

    if (value < target) {
        value = wrapping_add(value, step);
    }

    if (value > target) {
        value = wrapping_sub(value, step);
    }
}

}  // namespace

// What the match's reset sets.
HudSlides start_hud_slides(bool panel_wanted) { return {.panel_wanted = panel_wanted}; }

// The panel's slide after a step.
void step_hud_slides(HudSlides& slides, bool kept_out) {
    move_toward(slides.panel_out, kept_out ? 0 : IN_PLACE, OUT_STEP);
}

// The slides of message DISPLAY_FRAME.
void slide_hud(HudSlides& slides, std::int32_t speed, bool panel_key, bool replaying) {
    const auto step =
        static_cast<std::int32_t>((static_cast<std::int64_t>(speed) * STEP_SCALE) >> math::Fixed::WHOLE_SHIFT);
    move_toward(slides.panel, slides.panel_wanted ? IN_PLACE : 0, step);

    if (panel_key) {
        slides.panel_wanted = !slides.panel_wanted;
    }

    const std::int32_t target = replaying ? IN_PLACE : 0;
    if (distance(target, slides.replay) <= REPLAY_SNAP || slides.replay < target) {
        slides.replay = target;
    } else {
        slides.replay = wrapping_sub(slides.replay, step);
    }
}

}  // namespace wh::renderer::match_view
