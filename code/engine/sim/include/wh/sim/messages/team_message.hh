// SPDX-License-Identifier: GPL-3.0-or-later
// Messages whose one word is the team they are for: the turn player's keys
// (commands 26, 27, 30-39, 43-46, four bytes each) and the turn's notices the
// manager, worms and projectiles send (1032 bytes; END_TURN 4).
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

template <MessageId Id>
struct TeamMessage {
    static constexpr MessageId ID = Id;
    std::int32_t team = 0;  // [0] 1..6
    friend bool operator==(const TeamMessage&, const TeamMessage&) = default;
};

using EndTurn = TeamMessage<MessageId::END_TURN>;
using Surrender = TeamMessage<MessageId::SURRENDER>;
using FireKey = TeamMessage<MessageId::FIRE>;
using FireReleased = TeamMessage<MessageId::FIRE_RELEASED>;
using Swim = TeamMessage<MessageId::SWIM>;  // the Freeze: the team's worm in its ice
using Detonate = TeamMessage<MessageId::DETONATE>;
using NextWorm = TeamMessage<MessageId::NEXT_WORM>;
using WormDone = TeamMessage<MessageId::WORM_DONE>;
using WormFree = TeamMessage<MessageId::WORM_FREE>;
using RetreatStarts = TeamMessage<MessageId::RETREAT_STARTS>;
using RetreatEnds = TeamMessage<MessageId::RETREAT_ENDS>;
using TurnStarts = TeamMessage<MessageId::TURN_STARTS>;
using TurnStarted = TeamMessage<MessageId::TURN_STARTED>;
using TurnEnds = TeamMessage<MessageId::TURN_ENDS>;
using WormTurnOver = TeamMessage<MessageId::WORM_TURN_OVER>;
using CratePinged = TeamMessage<MessageId::CRATE_PINGED>;
using ProjectileLaunched = TeamMessage<MessageId::PROJECTILE_LAUNCHED>;
using ProjectileGone = TeamMessage<MessageId::PROJECTILE_GONE>;
using DetonatorArmed = TeamMessage<MessageId::DETONATOR_ARMED>;
using DetonatorGone = TeamMessage<MessageId::DETONATOR_GONE>;
using StoppedShotGone = TeamMessage<MessageId::STOPPED_SHOT_GONE>;
using FlightStarted = TeamMessage<MessageId::FLIGHT_STARTED>;
using FlightEnded = TeamMessage<MessageId::FLIGHT_ENDED>;
using ShotStopped = TeamMessage<MessageId::SHOT_STOPPED>;
// The object's fragments: a cluster shot set off below logic version
// 496 has the team's input send Detonate.
using DetonateOwed = TeamMessage<MessageId::DETONATE_OWED>;

static_assert(sizeof(WormDone) == 4 && offsetof(WormDone, team) == 0);
static_assert(WordLayout<WormDone> && MessageType<WormDone>);

}  // namespace wh::sim
