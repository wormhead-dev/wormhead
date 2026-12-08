// SPDX-License-Identifier: GPL-3.0-or-later
// This machine's key requests inside the step (LocalInput): the presses
// WA.exe asks for while the step runs, and takes when it asks. The step
// tells which it took, so the input that answered can take the press as
// WA.exe's query does.
#pragma once

#include <cstdint>

namespace wh::sim {

enum class LocalRequest : std::uint8_t {
    TEAM_REPLAY_KEY,  // R for the instant replay, by the turn's team
    MANAGER_REPLAY_KEY,  // R for the instant replay, by the manager
    SKIP_KEY,  // Space, ending the instant replay's slow motion
};

// Message DETONATE_OWED to the team whose turn it is: this machine's input for the
// team sends Detonate (command 44) at its next production, as if its fire
// key were held.
struct DetonateQueued {
    std::int32_t team = 0;
    friend bool operator==(const DetonateQueued&, const DetonateQueued&) = default;
};

struct LocalRequestTaken {
    LocalRequest request = LocalRequest::TEAM_REPLAY_KEY;
    friend bool operator==(const LocalRequestTaken&, const LocalRequestTaken&) = default;
};

}  // namespace wh::sim
