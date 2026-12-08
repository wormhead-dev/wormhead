// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/classic/ambience.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

#include <algorithm>

namespace wh::audio::classic {

namespace {

constexpr std::int32_t UNIT = math::Fixed::ONE_RAW;
constexpr std::int32_t SMOOTH_FRACTION = 6553;     // a tenth, 16.16
constexpr std::int32_t UNDERWATER_LEAST_STEP = 131;
constexpr std::int32_t MORSE_LEAST_STEP = 458;
constexpr std::int32_t CROWD_LEVEL = 29491;        // 0.45
constexpr std::int32_t CROWD_TARGET_RISE = 1638;
constexpr std::int32_t CROWD_RISE = 655;
constexpr std::int32_t CROWD_FALL = 196;

std::int32_t clamp_unit(std::int32_t value) { return std::clamp(value, 0, UNIT); }

// One step of a value toward its target, by `rise` up or `fall` down.
std::int32_t step_toward(std::int32_t value, std::int32_t target, std::int32_t rise, std::int32_t fall) {
    if (value < target) {
        return value + rise;
    }

    if (value > target) {
        return value - fall;
    }

    return value;
}

}  // namespace

// The ambient loops' easing toward their targets.
std::int32_t smooth_approach(std::int32_t value, std::int32_t target, std::int32_t least_step) {
    const std::int32_t gap = math::wrapping_sub(target, value);
    const auto tenth = static_cast<std::int32_t>(static_cast<std::uint32_t>(
        (static_cast<std::int64_t>(SMOOTH_FRACTION) * gap) >> 16));  // the low half of the 64-bit shift
    const std::int32_t step = std::max(least_step, math::wrapping_abs(tenth));
    if (math::wrapping_abs(gap) <= step) {
        return target;
    }

    return math::wrapping_add(value, target < value ? -step : step);
}

// The water's gurgle, the crowd and the morse, each eased toward its target.
AmbientVolumes Ambience::update(const AmbientState& state) {
    // A quarter of full for each drowning worm.
    volumes_.underwater =
        smooth_approach(volumes_.underwater, math::wrapping_mul(state.drowning_worms, UNIT) / 4, UNDERWATER_LEAST_STEP);

    // The crowd's target rises toward 0.45 while it is wanted, and is 0
    // otherwise; the crowd follows it.
    if ((!state.replaying || state.replay_hurried) && !state.crowd_called) {
        crowd_target_ = 0;
    } else {
        crowd_target_ = clamp_unit(step_toward(crowd_target_, CROWD_LEVEL, CROWD_TARGET_RISE, CROWD_FALL));
    }

    volumes_.crowd = clamp_unit(step_toward(volumes_.crowd, crowd_target_, CROWD_RISE, CROWD_FALL));
    // The morse starts at full at once and fades out.
    const std::int32_t morse_target = state.board_long_hold ? UNIT : 0;
    volumes_.morse =
        volumes_.morse < morse_target ? morse_target : smooth_approach(volumes_.morse, morse_target, MORSE_LEAST_STEP);
    return volumes_;
}

// The rebuilt world starts its own crowd from nothing; the water's and the
// morse's levels carry on.
void Ambience::manager_rebuilt() {
    volumes_.crowd = 0;
    crowd_target_ = 0;
}

}  // namespace wh::audio::classic
