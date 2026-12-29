// SPDX-License-Identifier: GPL-3.0-or-later
// One team's part in a round of simultaneous turns, as it is recorded, sent
// and played out, and a round's parts together.
#pragma once

#include <wh/controls/commands/recorded_input.hh>

#include <cstdint>
#include <vector>

namespace wh::game {

// One team's round input for a recording stage's play-out: the team's number
// (1-based) and its held-action frames.
struct RoundInput {
    std::int32_t team = 0;
    controls::ActionLog frames{};
};

using RoundInputs = std::vector<RoundInput>;

}  // namespace wh::game
