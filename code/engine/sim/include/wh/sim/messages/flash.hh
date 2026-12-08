// SPDX-License-Identifier: GPL-3.0-or-later
// Message FLASH: a scheme event, the screen flashes for the first word's seconds.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct Flash {
    static constexpr MessageId ID = MessageId::FLASH;
    std::int32_t seconds = 0;  // [0]
    friend bool operator==(const Flash&, const Flash&) = default;
};

static_assert(sizeof(Flash) == 4 && offsetof(Flash, seconds) == 0);
static_assert(WordLayout<Flash> && MessageType<Flash>);

}  // namespace wh::sim
