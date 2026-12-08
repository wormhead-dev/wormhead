// SPDX-License-Identifier: GPL-3.0-or-later
// Message SET_WIND_TARGET: the new wind, which the wind eases toward (it at a turn's start).
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct SetWindTarget {
    static constexpr MessageId ID = MessageId::SET_WIND_TARGET;
    math::Fixed wind{};  // [0]
    friend bool operator==(const SetWindTarget&, const SetWindTarget&) = default;
};

static_assert(sizeof(SetWindTarget) == 4 && offsetof(SetWindTarget, wind) == 0);
static_assert(WordLayout<SetWindTarget> && MessageType<SetWindTarget>);

}  // namespace wh::sim
