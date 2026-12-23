// SPDX-License-Identifier: GPL-3.0-or-later
// The manager's own work at the end of each frame.
#pragma once

#include <match/handlers.hh>

#include <cstdint>

namespace wh::sim {

void update_turn(Manager& manager, MatchDelivery& delivery);

// The turn-mode policies' shared frame pieces: the utilities an active team
// uses, the replay keys, and the turn-end processing before the next turn.
void use_team_utilities(Manager& manager, MatchDelivery& delivery, std::uint32_t team);
void poll_replay_keys(MatchDelivery& delivery);
void finish_turn_frame(Manager& manager, MatchDelivery& delivery);

}  // namespace wh::sim
