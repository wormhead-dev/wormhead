// SPDX-License-Identifier: GPL-3.0-or-later
// Message POISONED: poison hits the worms, once per poison bit.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct Poisoned {
    static constexpr MessageId ID = MessageId::POISONED;
    std::int32_t amount = 0;       // [0] the poison added
    std::int32_t bit = 0;          // [1] which poison, as a bit (from logic version 0x53; read as unsigned)
    std::int32_t source_team = 0;  // [2] the team whose poison it is, 0 for nobody's
    friend bool operator==(const Poisoned&, const Poisoned&) = default;
};

static_assert(sizeof(Poisoned) == 12 && offsetof(Poisoned, bit) == 4 && offsetof(Poisoned, source_team) == 8);
static_assert(WordLayout<Poisoned> && MessageType<Poisoned>);

}  // namespace wh::sim
