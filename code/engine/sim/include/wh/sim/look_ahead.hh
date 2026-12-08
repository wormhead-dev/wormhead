// SPDX-License-Identifier: GPL-3.0-or-later
// Where an entity is drawn. WA.exe draws every entity a part of a step ahead
// of where it is: its message RENDER runs the object's physics for the frame part
// and afterwards puts the entity back. The advance is real physics (forces,
// buoyancy, the line's swing, the move along the speed, the swing's hit
// response), so it runs here, on a copy of the match the look-ahead keeps:
// the match itself never changes, and neither does the copy between two
// advances.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/stage/object_id.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/match_state.hh>

#include <optional>

namespace wh::sim {

struct Ahead {
    EntityBase entity{};  // where it is drawn: its block, and the line it hangs on
    // The one thing WA.exe's restore misses: a roped worm's swing that hit
    // something cleared its thrust under the scheme's rope speed limit. WA.exe
    // keeps that, so how often it draws changes its match; wh-sim does not, and
    // reports it here.
    bool thrust_lost = false;
};

class LookAhead {
public:
    explicit LookAhead(const MatchState& match) : match_(match) {}

    // The entity `part` (16.16, at most a whole step) of a step ahead; nothing
    // for an object that is not an entity. `flying` is the game's other form, a
    // walking shot's in flight: it collides with nothing and feels no forces or
    // water on the way.
    [[nodiscard]] std::optional<Ahead> advance(ObjectId id, math::Fixed part, bool flying = false);

private:
    MatchState match_;
};

}  // namespace wh::sim
