// SPDX-License-Identifier: GPL-3.0-or-later
// A command from the engine's queue (WA.exe's the engine message): what a step
// hands the manager (match.hh), what the instant replay's log keeps
// (state/match_transient.hh) and what a recording carries.
#pragma once

#include <wh/sim/messages/message.hh>

#include <cstdint>
#include <vector>

namespace wh::sim {

// Its id and payload, the payload as dwords with its byte count.
struct Command {
    MessageId id{};
    std::vector<std::int32_t> payload{};
    std::int32_t size = 0;

    friend bool operator==(const Command&, const Command&) = default;
};

}  // namespace wh::sim
