// SPDX-License-Identifier: GPL-3.0-or-later
// The identity of a match object for as long as it exists. Ids are handed out
// in creation order and never reused, so they also sort objects by age. Only
// the instant replay starts them over: a reload builds every object again, with
// ids from 1, and a rewind goes back to the ids of its snapshot. The game refers
// to some objects by registry keys, part of their data; the ids are wh-sim's own.
#pragma once

#include <compare>
#include <cstdint>

namespace wh::sim {

struct ObjectId {
    std::uint32_t value = 0;

    friend constexpr bool operator==(ObjectId, ObjectId) = default;

    friend constexpr std::strong_ordering operator<=>(ObjectId a, ObjectId b) { return a.value <=> b.value; }
};

// No object: the root's owner, and a slot whose object has left.
inline constexpr ObjectId NO_OBJECT{};

}  // namespace wh::sim
