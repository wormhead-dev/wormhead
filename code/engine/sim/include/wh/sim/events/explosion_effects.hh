// SPDX-License-Identifier: GPL-3.0-or-later
// What an explosion throws, which only a frontend draws and plays: its sound,
// debris and rings of smoke, decided where WA.exe decides them, the landscape
// entity's handler of messages EXPLOSION and EXPLOSION_WARNING. The effects generator's state
// before its first draw lets a frontend make the same picks.
#pragma once

#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/messages/message.hh>

#include <cstdint>

namespace wh::sim {

struct ExplosionEffects {
    Explosion blast{};                       // the message's words (118's are an explosion's too)
    MessageId cause = MessageId::EXPLOSION;  // 28 or 118
    std::uint32_t secondary_random = 0;      // the effects generator before the explosion's draws
    std::int32_t crater_radius = 0;          // the strength times the movement speed, as cut
    friend bool operator==(const ExplosionEffects&, const ExplosionEffects&) = default;
};

}  // namespace wh::sim
