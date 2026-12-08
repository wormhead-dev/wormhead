// SPDX-License-Identifier: GPL-3.0-or-later
// The Scales of Justice (message SCALES_OF_JUSTICE): the health of every living worm is
// shared out again, evenly between the alliances still in the match.
#pragma once

#include <match/handlers.hh>

namespace wh::sim {

// The living teams' health is summed and split
// evenly between the alliances with health left, each alliance's share
// evenly between its living teams, and each team's evenly between its living
// worms; the remainders go one each to the first ones. A worm left with less
// tells the manager it lost health (message HEALTH_LOST).
void balance_health(MatchDelivery& delivery);

}  // namespace wh::sim
