// SPDX-License-Identifier: GPL-3.0-or-later
// The manager's event listeners as the match setup builds them: each
// passes on the messages its set names (event_listener.hh).
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>
#include <initializer_list>

namespace wh::sim {

// What a listener owns, its second registry key.
enum class ListenerKind : std::uint8_t {
    FIRES = 0x17,
    EFFECTS = 0x18,
    PROJECTILES = 0x19,  // projectiles, mines, crates and oil drums
    DECOR = 0x1B,
};

// A listener and the calls that tell it what to pass on: a listener of
// `kind`, last among `owner`'s children, passing on `passes`.
ObjectId construct_listener(MatchState& match, ObjectId owner, ListenerKind kind,
                            std::initializer_list<MessageId> passes);

// The listener of projectiles, mines, crates and drums.
ObjectId construct_projectile_listener(MatchState& match, ObjectId manager);

// The listener of visual effects.
ObjectId construct_effect_listener(MatchState& match, ObjectId manager);

// The listener of fires.
ObjectId construct_fire_listener(MatchState& match, ObjectId manager);

}  // namespace wh::sim
