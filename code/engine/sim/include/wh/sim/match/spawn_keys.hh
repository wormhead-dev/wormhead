// SPDX-License-Identifier: GPL-3.0-or-later
// What the match does with its spawn keys (state/ spawn_keys.hh): the setup
// adds the land's spawn points to the list, a worm placed by weighted key
// takes one and removes it, and a worm placed by its ally peeks at the last.
// The list holds up to 600 entries of {key, weight}; the keys are
// x << 16 | y.
#pragma once

#include <wh/sim/state/spawn_keys.hh>

#include <cstdint>
#include <optional>

namespace wh::sim {

// Adds a key with weight 1 unless the list is full or already holds it
// (inline in the match's start).
void add_spawn_key(SpawnKeys& keys, std::int32_t key);

// The key whose share of the summed weights holds the
// roll's low 16 bits, scaled to 0x10000; nothing for an empty list or a roll
// past every share. Each share's bound is (running sum << 16) truncated to
// 32 bits, then divided by the total, signed, as WA.exe does. The weights
// must not sum to 0 (WA.exe divides by the sum).
[[nodiscard]] std::optional<std::int32_t> pick_weighted_key(const SpawnKeys& keys, std::uint32_t roll);

// The last key, which stays in the list.
[[nodiscard]] std::optional<std::int32_t> last_spawn_key(const SpawnKeys& keys);

// Removes the first entry with the key, keeping
// the others' order; false when no entry has it.
bool remove_spawn_key(SpawnKeys& keys, std::int32_t key);

}  // namespace wh::sim
