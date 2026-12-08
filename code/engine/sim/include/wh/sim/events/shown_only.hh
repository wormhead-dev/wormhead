// SPDX-License-Identifier: GPL-3.0-or-later
// Things only a frontend shows, told where the game keeps them in fields
// the stream does not hold: a walking shot flying at or below the
// water line keeps the panel of team bars out for 50 frames; the Crate Spy
// shows every crate's contents for the rest of the turn (message UTILITY_EFFECT 'D'),
// and the manager's update clears and works out that flag again for the
// team in play each step it gets that far; a shot's sprite turns.
#pragma once

#include <wh/sim/stage/object_id.hh>

#include <cstdint>

namespace wh::sim {

struct PanelKeptOut {
    std::int32_t frames = 50;
    friend bool operator==(const PanelKeptOut&, const PanelKeptOut&) = default;
};

struct CratesShown {
    std::int32_t team = 0;  // the team that used the Crate Spy
    friend bool operator==(const CratesShown&, const CratesShown&) = default;
};

struct CratesShownUpdated {
    std::int32_t team = 0;  // the team in play, 0 for none
    friend bool operator==(const CratesShownUpdated&, const CratesShownUpdated&) = default;
};

// The shot's sprite turns by `turn`: each frame by its spin rate
// for spin modes 4, 5 and 6 (message FRAME), and from 0 when a walking shot
// takes off.
struct ShotSpun {
    ObjectId shot{};
    bool from_zero = false;
    std::int32_t turn = 0;
    friend bool operator==(const ShotSpun&, const ShotSpun&) = default;
};

}  // namespace wh::sim