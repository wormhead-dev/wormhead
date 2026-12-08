// SPDX-License-Identifier: GPL-3.0-or-later
// Explosions. An explosion is message EXPLOSION to the manager, which passes it down
// the whole tree: every entity takes its push (the base entity's handler), a
// worm loses health by it, and the landscape entity cuts the crater and
// throws the effects.
#pragma once

#include <match/handlers.hh>

#include <wh/math/fixed.hh>
#include <wh/sim/messages/blast_message.hh>

#include <cstdint>

namespace wh::sim {

// An explosion of kind 1 at (x, y), from the delivering object.
void explode(MatchDelivery& delivery, math::Fixed x, math::Fixed y, std::int32_t push_percent, std::int32_t strength,
             std::int32_t reports, std::int32_t team);

// The push an explosion of `strength` at (x,
// y) gives the delivering entity, through its explosion handler. It reaches (strength
// * speed + 2) * 2 pixels and fades with the distance; returns how hard the
// entity was hit, 0 for out of reach.
std::int32_t blast_push(MatchDelivery& delivery, EntityBase& entity, std::int32_t push_percent, std::int32_t strength,
                        math::Fixed x, math::Fixed y);

// The base entity's handler, which every kind's
// handler falls back on. Message EXPLOSION pushes it, and counts the hit in its
// impulse total; message PUSH pushes it by the payload's own amounts; any other
// message goes to what it owns, except the frame, which stops here.
void receive_as_entity(EntityBase& entity, const Message& received, MatchDelivery& delivery);

// By the rules a crate, a mine or an oil drum clears the explosion's word
// 5 in the sender's own buffer, so the objects after it report no hit
// either.
void clear_reports_for_the_rest(const Message& received, const MatchState& match);

}  // namespace wh::sim
