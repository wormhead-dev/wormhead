// SPDX-License-Identifier: GPL-3.0-or-later
// The strike of a close-combat weapon: every entity of the struck world lists
// within reach of a point takes message PUSH, the push and the damage, unless
// the scheme lets it through the striker's side.
#pragma once

#include <match/handlers.hh>

#include <wh/ids/sound.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/messages/push.hh>

#include <cstdint>
#include <optional>

namespace wh::sim {

struct Strike {
    math::Fixed x;               // where it strikes
    math::Fixed y;
    std::int32_t reach_x = 0;    // raw 16.16: struck when nearer than this sideways
    std::int32_t reach_y = 0;    // and than this up or down
    std::int32_t damage = 0;
    std::int32_t dx = 0;         // raw 16.16: the push
    std::int32_t dy = 0;
    PushKind kind = PushKind::PROD;  // message PUSH's word 0
    std::uint32_t layers = 0;    // the world lists struck, layer_bit()s; never the landscape
    // Only entities at rest, and not the striker, are struck, each with the
    // whole damage; otherwise the damage fades with the distance and the
    // striker takes the push reversed. From the scheme's control rules 2 a
    // swinging worm counts as at rest.
    bool at_rest_only = false;
    // Queued at the striker, priority 3, for each entity struck.
    std::optional<ids::EffectSample> hit_sound{};
    // The sprite of a puff where it strikes, for each entity struck
    // (told as StrikePuffed); 0 for none.
    std::uint32_t hit_puff = 0;
};

// The delivering object is the striking worm. Whether anything was struck.
bool strike(MatchDelivery& delivery, const Strike& strike);

}  // namespace wh::sim
