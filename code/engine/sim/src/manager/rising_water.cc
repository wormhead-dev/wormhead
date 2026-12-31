// SPDX-License-Identifier: GPL-3.0-or-later
#include <manager/rising_water.hh>

#include <manager/turn.hh>
#include <match/registry.hh>
#include <match/send.hh>

#include <wh/math/fixed.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <algorithm>
#include <cstdint>
#include <optional>

namespace wh::sim {

namespace {

using math::Fixed;

constexpr std::int32_t RISE_SECONDS = 1;  // as sudden death's

std::optional<WormheadRisingWaterRule> rule_of(const MatchState& match) {
    return match.settings.rules().wormhead() && match.wormhead_rules ? match.wormhead_rules->rising_water
                                                                     : std::nullopt;
}

}  // namespace

bool raise_scheduled_water(const Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const auto rule = rule_of(match);
    if (!rule || worm_awaits_placement(match)) {
        return false;
    }

    // A scheme's file may ask for any first turn and interval.
    const std::int64_t due_after = rule->first_turn + std::int64_t{match.scheduled_rises} * rule->interval;
    if (manager.turn.turn_number < due_after) {
        return false;
    }

    ++match.scheduled_rises;
    send_registered(delivery, 0, RegistryKind::MANAGER,
                    WaterRise{.pixels = rule->rise_pixels, .seconds = RISE_SECONDS});
    return true;
}

WaterRise rise_taken(const MatchState& match, const ManagerFrameBlock& frame, const WaterRise& rise) {
    if (!rule_of(match)) {
        return rise;
    }

    const std::int32_t level = match.data.frame.water_level;
    if (frame.water_rise_progress < 0) {
        return {.pixels = std::min(rise.pixels, level), .seconds = rise.seconds};
    }

    const std::int32_t target = Fixed::from_raw(frame.water_rise_to).whole();
    const std::int32_t seconds_left =
        (Fixed::ONE_RAW - frame.water_rise_progress) * frame.water_rise_seconds / Fixed::ONE_RAW;
    return {.pixels = level - target + std::min(rise.pixels, target), .seconds = std::max(rise.seconds, seconds_left)};
}

}  // namespace wh::sim
