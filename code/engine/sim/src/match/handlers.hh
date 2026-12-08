// SPDX-License-Identifier: GPL-3.0-or-later
// Every kind's message handler, found by the stage through argument-dependent
// lookup. Each is defined in its kind's own file.
#pragma once

#include <stage/stage.hh>

#include <wh/sim/match_observer.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/state/match_state.hh>

namespace wh::sim {

using MatchDelivery = Delivery<Kind, Message, MatchState, MatchObserver>;
using MatchStage = Stage<Kind, Message, MatchState, MatchObserver>;

void receive(Manager& manager, const Message& message, MatchDelivery& delivery);
void receive(EventListener& listener, const Message& message, MatchDelivery& delivery);
void receive(Team& team, const Message& message, MatchDelivery& delivery);
void receive(Worm& worm, const Message& message, MatchDelivery& delivery);
void receive(LandscapeEntity& landscape, const Message& message, MatchDelivery& delivery);
void receive(Decor& decor, const Message& message, MatchDelivery& delivery);
void receive(Gravestone& gravestone, const Message& message, MatchDelivery& delivery);
void receive(Projectile& projectile, const Message& message, MatchDelivery& delivery);
void receive(Crate& crate, const Message& message, MatchDelivery& delivery);
void receive(Mine& mine, const Message& message, MatchDelivery& delivery);
void receive(OilDrum& drum, const Message& message, MatchDelivery& delivery);
void receive(Fire& fire, const Message& message, MatchDelivery& delivery);
void receive(Arrow& arrow, const Message& message, MatchDelivery& delivery);
void receive(GasCloud& cloud, const Message& message, MatchDelivery& delivery);
void receive(AirStrike& strike, const Message& message, MatchDelivery& delivery);
void receive(DragonBall& ball, const Message& message, MatchDelivery& delivery);
void receive(TimedCharge& charge, const Message& message, MatchDelivery& delivery);
void receive(StrikeWorm& worm, const Message& message, MatchDelivery& delivery);

}  // namespace wh::sim
