// SPDX-License-Identifier: GPL-3.0-or-later
// Message RAIN: a scheme event, weapons rain.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct Rain {
    static constexpr MessageId ID = MessageId::RAIN;
    std::int32_t count = 0;  // [0] how many fall
    std::int32_t interval_ms = 0;  // [1]
    ids::Weapon weapon = ids::Weapon::NONE;  // [2] the weapon that falls
    std::int32_t parameter = 0;  // [3] the team that sent it: the shots' team from logic version 101
    friend bool operator==(const Rain&, const Rain&) = default;
};

static_assert(sizeof(Rain) == 16 && offsetof(Rain, count) == 0 && offsetof(Rain, interval_ms) == 4 &&
              offsetof(Rain, weapon) == 8 && offsetof(Rain, parameter) == 12);
static_assert(WordLayout<Rain> && MessageType<Rain>);

}  // namespace wh::sim
