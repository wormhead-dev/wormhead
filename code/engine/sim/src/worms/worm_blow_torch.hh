// SPDX-License-Identifier: GPL-3.0-or-later
// The Blow Torch (aim style 4, type 11): its shot puts the worm in state BLOW_TORCH,
// in which it burns its way along its aim for the weapon's time, striking what
// rests ahead of it and cutting a tunnel; leaving the state lets it down onto
// the ground below.
#pragma once

#include <match/handlers.hh>

namespace wh::sim {

// State BLOW_TORCH's entry.
void enter_blow_torch(Worm& worm, MatchDelivery& delivery);

// The Blow Torch's frame, every frame of state BLOW_TORCH.
void tick_blow_torch(Worm& worm, MatchDelivery& delivery);

// Leaving state BLOW_TORCH: a worm with ground within six pixels below it drops onto
// it and shows its weapon again.
void leave_blow_torch(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
