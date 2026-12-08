// SPDX-License-Identifier: GPL-3.0-or-later
// The event listeners: the manager's filtering children.
#pragma once

#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>

#include <array>
#include <cstdint>

namespace wh::sim {

// An event listener (tag 7): one byte per message id; it passes a message on
// to its children when the id is 98 or more or its byte is set. Its second
// key is its kind: 0x19 owns the projectiles, mines, crates and barrels,
// 0x18 the visual effects, 0x17 the fires, 0x1B the decor.
struct EventListener {
    static constexpr KindTag KIND_TAG = KindTag::EVENT_LISTENER;
    StreamKeys keys;
    std::array<std::uint8_t, 0x64> passes;
};

}  // namespace wh::sim
