// SPDX-License-Identifier: GPL-3.0-or-later
// Small things a worm does that several of its parts share: losing health,
// putting its weapon away, telling the manager.
#pragma once

#include <match/countdowns.hh>
#include <match/handlers.hh>

#include <cstdint>
#include <initializer_list>
#include <span>

namespace wh::sim {

// The worm loses `amount` times `multiplier`
// health, down to 0, unless the match holds damage back and the loss is not
// forced; the damage figure counts it and the manager hears message HEALTH_LOST.
void spend_health(Worm& worm, std::int32_t amount, bool force, std::int32_t multiplier, MatchDelivery& delivery);

// The worm's weapon is put away; the manager hears message WEAPON_PUT_AWAY.
void weapon_put_away(Worm& worm, MatchDelivery& delivery);

// `value` in decimal with a terminating zero, the way the worm's texts hold
// their figures.
void write_decimal(std::int32_t value, std::span<std::uint8_t> text);

}  // namespace wh::sim
