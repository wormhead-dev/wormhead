// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/resolve/sort_records.hh>

#include <wh/math/game_sort.hh>

#include <cstddef>
#include <span>

namespace wh::renderer {

void sort_records(std::span<std::size_t> items, std::span<const SortKey> keys) {
    math::game_sort(items, [&](std::size_t a, std::size_t b) { return compare_keys(keys[a], keys[b]); });
}

}  // namespace wh::renderer
