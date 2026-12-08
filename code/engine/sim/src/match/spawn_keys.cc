// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/match/spawn_keys.hh>

#include <algorithm>
#include <cstddef>

namespace wh::sim {

void add_spawn_key(SpawnKeys& keys, std::int32_t key) {
    if (keys.entries.size() >= SPAWN_KEY_CAPACITY) {
        return;
    }

    if (std::ranges::any_of(keys.entries, [key](const SpawnKey& entry) { return entry.key == key; })) {
        return;
    }

    keys.entries.push_back({.key = key, .weight = 1});
}

std::optional<std::int32_t> pick_weighted_key(const SpawnKeys& keys, std::uint32_t roll) {
    // WA.exe keeps only the roll's low 16 bits and compares them signed
    // with each bound.
    const auto low_roll = static_cast<std::int32_t>(roll & 0xFFFFu);
    std::uint32_t total = 0;

    for (const SpawnKey& entry : keys.entries) {
        total += static_cast<std::uint32_t>(entry.weight);
    }

    // Keys that all weigh nothing would divide by zero in WA.exe; none is
    // picked.
    if (total == 0) {
        return std::nullopt;
    }

    std::uint32_t running = 0;

    for (const SpawnKey& entry : keys.entries) {
        running += static_cast<std::uint32_t>(entry.weight);
        const auto divisor = static_cast<std::int32_t>(total);
        const auto dividend = static_cast<std::int32_t>(running << 16);
        if (low_roll < dividend / divisor) {
            return entry.key;
        }
    }

    return std::nullopt;
}

std::optional<std::int32_t> last_spawn_key(const SpawnKeys& keys) {
    if (keys.entries.empty()) {
        return std::nullopt;
    }

    return keys.entries.back().key;
}

bool remove_spawn_key(SpawnKeys& keys, std::int32_t key) {
    const auto found = std::ranges::find(keys.entries, key, &SpawnKey::key);
    if (found == keys.entries.end()) {
        return false;
    }

    keys.entries.erase(found);
    return true;
}

}  // namespace wh::sim
