// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/effects/screen_shake.hh>

#include <wh/math/angle.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/hud/hud_binding.hh>

#include <algorithm>
#include <cstdint>
#include <utility>
#include <variant>

namespace wh::renderer::match_view {

namespace {

using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t EXPLOSION_PUSH = 0x80000;
constexpr std::int32_t MOST = 0x200000;
// A tenth of the way (6553 / 65536), at least 1966.
constexpr std::int64_t APPROACH_PART = 6553;
constexpr std::int32_t APPROACH_FLOOR = 1966;
// The earthquake's and the flash's strength move 0xCCC a step; the shake is
// eight times it.
constexpr std::int32_t STRENGTH_STEP = 0xCCC;
constexpr std::int32_t STRENGTH_SCALE = 8;
// The frame's angle: 7 / 50 of a turn a frame.
constexpr std::int32_t ANGLE_NUMERATOR = 7;
constexpr std::int32_t ANGLE_DENOMINATOR = 50;

// The absolute value as WA.exe computes it: INT_MIN stays negative.

// The easing toward 0, for an amount that is never below 0: the explosions'
// pushes stop at 0 and the strengths are 0..1. The tenth is of the difference,
// 0 less the amount, so it rounds away from 0.
std::int32_t settle(std::int32_t value) {
    const std::int32_t proportional = wrapping_abs(
        static_cast<std::int32_t>((APPROACH_PART * -static_cast<std::int64_t>(value)) >> math::Fixed::WHOLE_SHIFT));
    const std::int32_t step = std::max(proportional, APPROACH_FLOOR);
    return value <= step ? 0 : wrapping_sub(value, step);
}

// The earthquake's and the flash's step: the strength's step from `before`
// toward `target` writes 0 when it comes down to 0 exactly, then 8 times the
// strength while there is one.
void follow_strength(std::int32_t& amount, std::int32_t before, std::int32_t target, std::int32_t after) {
    std::int32_t moved = before < target ? wrapping_add(before, STRENGTH_STEP) : before;
    if (moved > target) {
        moved = wrapping_sub(moved, STRENGTH_STEP);

        if (moved == 0) {
            amount = 0;
        }
    }

    if (after != 0) {
        amount = wrapping_mul(after, STRENGTH_SCALE);
    }
}

}  // namespace

void ScreenShake::on_event(const sim::MatchEvent& event) {
    if (const auto* blast = std::get_if<sim::ExplosionEffects>(&event);
        blast != nullptr && blast->cause == sim::MessageId::EXPLOSION) {
        ++explosions_;
    }
}

void ScreenShake::after_step(const sim::MatchState& match) {
    const sim::Manager* const manager = find_manager(match);
    const std::int32_t explosions = std::exchange(explosions_, 0);
    if (manager == nullptr) {
        return;
    }

    const sim::ManagerFrameBlock& frame = manager->frame;
    // The rain the step's explosions saw: the last step's, or one begun in
    // this step before them.
    const bool raining = rain_left_ != 0 || frame.rain_left != 0;

    // A sum past the top wraps negative and becomes 0; then at most 32.0.
    for (std::int32_t blast = 0; blast < explosions && raining; ++blast) {
        amount_ = std::clamp(wrapping_add(amount_, EXPLOSION_PUSH), 0, MOST);
    }

    amount_ = settle(amount_);
    follow_strength(amount_, quake_, frame.quake_target.raw(), frame.quake.raw());
    follow_strength(amount_, flash_, frame.flash_target, frame.flash);
    quake_ = frame.quake.raw();
    flash_ = frame.flash;
    rain_left_ = frame.rain_left;
}

math::Fixed ScreenShake::offset(std::int32_t drawn_part, std::int32_t frames_shown) const {
    const std::int32_t turn = wrapping_mul(
        ANGLE_NUMERATOR, wrapping_add(drawn_part, static_cast<std::int32_t>(static_cast<std::uint32_t>(frames_shown)
                                                                            << math::Fixed::WHOLE_SHIFT)));
    const math::Angle angle{static_cast<std::uint16_t>(turn / ANGLE_DENOMINATOR)};
    const std::int64_t product = static_cast<std::int64_t>(amount_) * math::cosine(angle).raw();
    return math::Fixed::from_raw(
        static_cast<std::int32_t>(static_cast<std::uint64_t>(product) >> math::Fixed::WHOLE_SHIFT));
}

}  // namespace wh::renderer::match_view
