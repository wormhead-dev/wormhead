// SPDX-License-Identifier: GPL-3.0-or-later
// Picks among things of which some come up more often than others.
#pragma once

#include <wh/math/random_source.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::shopper_map_generator {

template <typename Name>
struct Weighted {
    Name name{};
    std::uint32_t weight = 1;
};

template <typename Name>
using WeightedTable = std::vector<Weighted<Name>>;

// A table's thing, each as often as its weight says. The weights are not all 0.
template <typename Name>
[[nodiscard]] Name pick_weighted(math::RandomSource& random, const WeightedTable<Name>& table) {
    std::uint64_t total = 0;

    for (const Weighted<Name>& entry : table) {
        total += entry.weight;
    }

    std::uint64_t left = random.next() % std::max(total, std::uint64_t{1});
    std::size_t at = 0;

    while (left >= table[at].weight) {
        left -= table[at].weight;
        ++at;
    }

    return table[at].name;
}

// The same table with other weights, so that every map favours other things.
// It stays as it is when only `nothing` would be left in it.
template <typename Name>
[[nodiscard]] WeightedTable<Name> varied(math::RandomSource& random, const WeightedTable<Name>& table,
                                         std::optional<Name> nothing = std::nullopt) {
    WeightedTable<Name> changed = table;
    bool anything = false;

    for (Weighted<Name>& entry : changed) {
        entry.weight *= random.pick({0U, 1U, 1U, 2U, 3U});
        anything = anything || (entry.weight != 0 && entry.name != nothing);
    }

    return anything ? changed : table;
}

}  // namespace wh::shopper_map_generator
