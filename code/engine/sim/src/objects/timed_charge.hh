// SPDX-License-Identifier: GPL-3.0-or-later
// Timed charges: set down by a placed weapon of mode 3. A
// charge spins for five seconds, then burns for five, giving off gas clouds
// above water, and explodes. No weapon of WA.exe's own tables places one.
#pragma once

#include <match/handlers.hh>
#include <world/collision.hh>

#include <cstdint>

namespace wh::sim {

// The timed charge's placing and the timed charge's construction: a charge
// under the projectiles' launcher from the first four words of its weapon's
// launch settings and the worm's launch. It takes a handle and keeps the
// physics running. Without the launcher (WA.exe would build it under no owner)
// nothing is built and no_object comes back.
ObjectId construct_timed_charge(MatchState& match, const TimedChargeSettings& settings, const LaunchParams& launch);

// When it runs into something: it clinks a fifth as loud as its speed, then collides
// as any entity.
bool timed_charge_confirm_hit(TimedCharge& charge, ObjectId other, HitSide direction, MatchDelivery& delivery);

}  // namespace wh::sim
