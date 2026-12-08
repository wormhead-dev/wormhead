// SPDX-License-Identifier: GPL-3.0-or-later
// The spawn key list's operations (the weighted pick, the key's removal
// and the setup's inline add).
#include <wh/sim/match/spawn_keys.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <vector>

using namespace wh::sim;

TEST_CASE("a spawn key is added once, with weight 1, until the list is full", "[spawn keys]") {
    SpawnKeys keys;
    add_spawn_key(keys, 7);
    add_spawn_key(keys, -3);
    add_spawn_key(keys, 7);
    CHECK(keys.entries == std::vector<SpawnKey>{{.key = 7, .weight = 1}, {.key = -3, .weight = 1}});

    for (std::int32_t key = 100; keys.entries.size() < SPAWN_KEY_CAPACITY; ++key) {
        add_spawn_key(keys, key);
    }

    add_spawn_key(keys, 99);
    CHECK(keys.entries.size() == SPAWN_KEY_CAPACITY);
    CHECK(keys.entries.back().key != 99);
}

TEST_CASE("a weighted pick takes the key whose share holds the roll's low 16 bits", "[spawn keys]") {
    SpawnKeys keys;
    CHECK_FALSE(pick_weighted_key(keys, 0).has_value());
    // Keys that weigh nothing: none is picked.
    keys.entries = {{.key = 10, .weight = 0}};
    CHECK_FALSE(pick_weighted_key(keys, 0).has_value());

    keys.entries = {{.key = 10, .weight = 1}, {.key = 20, .weight = 1}, {.key = 30, .weight = 2}};
    // Shares end at 0x4000, 0x8000 and 0x10000.
    CHECK(pick_weighted_key(keys, 0) == 10);
    CHECK(pick_weighted_key(keys, 0x3FFF) == 10);
    CHECK(pick_weighted_key(keys, 0x4000) == 20);
    CHECK(pick_weighted_key(keys, 0x8000) == 30);
    CHECK(pick_weighted_key(keys, 0xFFFF) == 30);
    // Only the low 16 bits count.
    CHECK(pick_weighted_key(keys, 0xABCD0000u) == 10);
    CHECK(pick_weighted_key(keys, 0x12348000u) == 30);
}

TEST_CASE("a weighted pick's bound is the running sum shifted to 32 bits, then divided", "[spawn keys]") {
    // 0x10000 << 16 truncates to 0: no share holds any roll.
    SpawnKeys keys;
    keys.entries = {{.key = 1, .weight = 0x10000}};
    CHECK_FALSE(pick_weighted_key(keys, 0).has_value());

    // Thirds: (1 << 16) / 3 = 21845, signed.
    keys.entries = {{.key = 1, .weight = 1}, {.key = 2, .weight = 1}, {.key = 3, .weight = 1}};
    CHECK(pick_weighted_key(keys, 21844) == 1);
    CHECK(pick_weighted_key(keys, 21845) == 2);
}

TEST_CASE("the last spawn key is peeked at, not taken", "[spawn keys]") {
    SpawnKeys keys;
    CHECK_FALSE(last_spawn_key(keys).has_value());
    keys.entries = {{.key = 4, .weight = 1}, {.key = 5, .weight = 1}};
    CHECK(last_spawn_key(keys) == 5);
    CHECK(keys.entries.size() == 2);
}

TEST_CASE("removing a spawn key keeps the others in order", "[spawn keys]") {
    SpawnKeys keys;
    keys.entries = {{.key = 4, .weight = 1}, {.key = 5, .weight = 2}, {.key = 6, .weight = 3}, {.key = 5, .weight = 4}};
    CHECK_FALSE(remove_spawn_key(keys, 9));
    CHECK(keys.entries.size() == 4);
    CHECK(remove_spawn_key(keys, 5));
    CHECK(keys.entries ==
          std::vector<SpawnKey>{{.key = 4, .weight = 1}, {.key = 6, .weight = 3}, {.key = 5, .weight = 4}});
}
