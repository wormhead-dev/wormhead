// SPDX-License-Identifier: GPL-3.0-or-later
// Messages SET_FUSE, SET_COUNT and SET_BOUNCE: a weapon's setting for the turn's worm, from the
// number keys and others: the fuse, the count, the bounce.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

// The bounce a worm's weapon is set to (message SET_BOUNCE's value as it came, so a
// value past HIGH stays as it is).
enum class Bounce : std::int32_t {
    LOW,
    HIGH,
};

// Message SET_BOUNCE's value that toggles the bounce's low bit instead.
inline constexpr std::int32_t BOUNCE_TOGGLE = -1;

template <MessageId Id>
struct WeaponSetting {
    static constexpr MessageId ID = Id;
    std::int32_t team = 0;   // [0] 1..6
    std::int32_t worm = 0;   // [1] 1..8
    std::int32_t value = 0;  // [2] the fuse (seconds less one), the count or the bounce
    friend bool operator==(const WeaponSetting&, const WeaponSetting&) = default;
};

using SetFuse = WeaponSetting<MessageId::SET_FUSE>;
using SetCount = WeaponSetting<MessageId::SET_COUNT>;
using SetBounce = WeaponSetting<MessageId::SET_BOUNCE>;

static_assert(sizeof(SetFuse) == 12 && offsetof(SetFuse, worm) == 4 && offsetof(SetFuse, value) == 8);
static_assert(WordLayout<SetFuse> && MessageType<SetFuse>);

}  // namespace wh::sim
