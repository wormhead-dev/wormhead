// SPDX-License-Identifier: GPL-3.0-or-later
// Message CRATE_BONUS, sent once a worm collects a crate: the manager
// adds word 0 to the shown team's figure and word 1 seconds to the turn.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct CrateBonus {
    static constexpr MessageId ID = MessageId::CRATE_BONUS;
    std::int32_t figure = 0;  // [0]
    std::int32_t seconds = 0;  // [1]
    friend bool operator==(const CrateBonus&, const CrateBonus&) = default;
};

static_assert(sizeof(CrateBonus) == 8 && offsetof(CrateBonus, figure) == 0 && offsetof(CrateBonus, seconds) == 4);
static_assert(WordLayout<CrateBonus> && MessageType<CrateBonus>);

}  // namespace wh::sim
