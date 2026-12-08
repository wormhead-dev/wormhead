// SPDX-License-Identifier: GPL-3.0-or-later
// The land's spawn points as weighted keys (x << 16 | y, unique, at most
// 0x258), each with its weight. The match's start fills it from land.dat;
// the weighted pick
// picks by weight (the roll's low 16 bits, (sum << 16) / total truncated to
// 32 bits before the divide), the last key reads the last and
// the key's removal removes the one used. Not in the stream: the setup
// places worms with it, and later respawns and crate drops use it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::sim {

struct SpawnKey {
    std::int32_t key = 0;
    std::int32_t weight = 0;

    friend bool operator==(SpawnKey, SpawnKey) = default;
};

struct SpawnKeys {
    std::vector<SpawnKey> entries;

    friend bool operator==(const SpawnKeys&, const SpawnKeys&) = default;
};

inline constexpr std::size_t SPAWN_KEY_CAPACITY = 0x258;

}  // namespace wh::sim
