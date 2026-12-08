// SPDX-License-Identifier: GPL-3.0-or-later
// Message CAMERA: the manager's camera hold becomes minus the first
// word; a frontend's camera waits on it (events/camera.hh).
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct HoldCamera {
    static constexpr MessageId ID = MessageId::CAMERA;
    std::int32_t frames = 0;  // [0]
    friend bool operator==(const HoldCamera&, const HoldCamera&) = default;
};

static_assert(sizeof(HoldCamera) == 4 && offsetof(HoldCamera, frames) == 0);
static_assert(WordLayout<HoldCamera> && MessageType<HoldCamera>);

}  // namespace wh::sim
