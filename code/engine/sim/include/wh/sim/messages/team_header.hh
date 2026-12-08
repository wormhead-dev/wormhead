// SPDX-License-Identifier: GPL-3.0-or-later
// The word every team-addressed message starts with: the team's handler
// compares word 0 with its team whatever the id. A handler that serves
// several such ids reads this header.
#pragma once

#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct TeamHeader {
    std::int32_t team = 0;  // [0] 1..6
    friend bool operator==(const TeamHeader&, const TeamHeader&) = default;
};

static_assert(sizeof(TeamHeader) == 4 && offsetof(TeamHeader, team) == 0 && WordLayout<TeamHeader>);

}  // namespace wh::sim
