// SPDX-License-Identifier: GPL-3.0-or-later
// The render queue's records in the order the drain draws them from:
// wh::math::game_sort (wh/math/game_sort.hh) with the queue's comparator. It
// is not stable, so the order it leaves equal elements in is part of the
// game's behaviour (the render queue draws records with equal keys in that
// order).
#pragma once

#include <wh/renderer/list/sort_key.hh>

#include <cstddef>
#include <span>

namespace wh::renderer {

// Sorts `items`, positions into `keys`, by their keys, in the game's order.
// Public so its orders can be checked in a test.
void sort_records(std::span<std::size_t> items, std::span<const SortKey> keys);

}  // namespace wh::renderer
