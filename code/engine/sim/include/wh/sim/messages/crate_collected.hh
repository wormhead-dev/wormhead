// SPDX-License-Identifier: GPL-3.0-or-later
// Message CRATE_COLLECTED: a crate was collected; a health crate cures poison.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/state/crate_kind.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct CrateCollected {
    static constexpr MessageId ID = MessageId::CRATE_COLLECTED;
    std::int32_t team = 0;  // [0] the taker's team
    std::int32_t worm = 0;  // [1] the taker
    CrateKind kind = CrateKind::NONE;  // [2] what the crate held
    friend bool operator==(const CrateCollected&, const CrateCollected&) = default;
};

static_assert(sizeof(CrateCollected) == 12 && offsetof(CrateCollected, team) == 0 &&
              offsetof(CrateCollected, worm) == 4 && offsetof(CrateCollected, kind) == 8);
static_assert(WordLayout<CrateCollected> && MessageType<CrateCollected>);

}  // namespace wh::sim
