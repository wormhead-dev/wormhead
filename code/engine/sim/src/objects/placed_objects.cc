// SPDX-License-Identifier: GPL-3.0-or-later
#include <objects/placed_objects.hh>

#include <match/registry.hh>
#include <objects/mine.hh>
#include <objects/oil_drum.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/match/spawn_keys.hh>

#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::sim {

namespace {

using math::Fixed;

// A placed mine: it sets off within 48 pixels any worm standing, moving,
// jumping or swinging, explodes with strength 50 and waits for no arming.
constexpr MineSettings PLACED_MINE{.trigger_radius = 48,
                                   .arm_ms = 0,
                                   .target_layers = 0x3C,
                                   .fuse_ms = 0,
                                   .unknown_1 = 0,
                                   .unknown_2 = 100,
                                   .strength = 50,
                                   .unknown_3 = 0};

// Every team's worms, as the roster counts them.
std::int32_t worm_total(const SettingsBlock& settings) {
    std::int32_t total = 0;

    for (std::size_t team = 0; team < settings.team_count; ++team) {
        total = math::wrapping_add(total, settings.roster[team].worm_count);
    }

    return total;
}

std::int32_t key_count(const MatchState& match) { return static_cast<std::int32_t>(match.spawn_keys.entries.size()); }

// Both loops run only while more keys than worms are left: the list is
// never empty here.
std::optional<std::int32_t> first_key(const MatchState& match) { return match.spawn_keys.entries.front().key; }

std::optional<std::int32_t> drawn_key(MatchState& match) {
    return pick_weighted_key(match.spawn_keys, match.transient.placement_random.next() >> 8);
}

// The key an object takes at its `turn`.
std::optional<std::int32_t> key_to_place(MatchState& match, const SettingsBlock& settings, std::int32_t turn) {
    if (settings.spawn_keys_in_order == 0) {
        return drawn_key(match);
    }

    switch (turn % 3) {
    case 0:
        return last_spawn_key(match.spawn_keys);
    case 1:
        return first_key(match);
    default:
        return drawn_key(match);
    }
}

// The key the thinning takes at its `turn` (the turn modulo 5).
std::optional<std::int32_t> key_to_drop(MatchState& match, std::int32_t turn) {
    switch (turn % 5) {
    case 0:
        return last_spawn_key(match.spawn_keys);
    case 1:
        return first_key(match);
    default:
        return drawn_key(match);
    }
}

// A placed mine's fuse: the scheme's whole seconds, or one drawn when it is
// set off, or one drawn now up to three seconds.
std::int32_t placed_fuse(MatchState& match, const SettingsBlock& settings) {
    if (settings.placed_mine_fuse >= 0) {
        return 1000 * settings.placed_mine_fuse;
    }

    if (settings.late_mine_fuse != 0 && settings.win_condition == WinCondition::LAST_ALLIANCE) {
        return -1;
    }

    return static_cast<std::int32_t>(match.transient.placement_random.next() % 3000);
}

// One object at the key: a key holds x in its high half, y in its low.
void place_object(MatchState& match, const SettingsBlock& settings, ObjectId owner, std::int32_t key, std::int32_t fuse,
                  std::int32_t turn) {
    const Fixed x = Fixed::from_int(key >> 16);
    const Fixed y = Fixed::from_int(key & 0xFFFF);
    const PlacedObjects kind = settings.placed_object_kind;
    const bool drum = kind == PlacedObjects::DRUMS || (kind != PlacedObjects::MINES && turn % 2 == 0);
    if (drum) {
        construct_oil_drum(match, owner, x, y, true);
        return;
    }

    MineSettings mine = PLACED_MINE;
    mine.fuse_ms = fuse;
    construct_mine(match, owner, mine,
                   MineLaunch{.team = 0, .worm = 0, .x = x, .y = y, .speed_x = {}, .speed_y = {}, .shot = {}}, true,
                   false);
}

}  // namespace

void seed_spawns(MatchState& match, const SettingsBlock& settings) {
    const std::int32_t worms = worm_total(settings);
    if (key_count(match) < worms) {
        if (match.setup.worm_placement >= PlacementRule::SPAWN_KEYS) {
            match.setup.worm_placement = PlacementRule::BY_HAND;
        }

        return;
    }

    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);
    std::int32_t turn = 0;
    while (turn < settings.placed_objects && key_count(match) > worms) {
        const std::optional<std::int32_t> key = key_to_place(match, settings, turn);
        if (!key) {
            break;
        }

        remove_spawn_key(match.spawn_keys, *key);
        const std::int32_t fuse = placed_fuse(match, settings);
        place_object(match, settings, owner, *key, fuse, turn);
        ++turn;
    }

    // The thinning carries on with the objects' turn.
    for (; key_count(match) > worms; ++turn) {
        const std::optional<std::int32_t> key = key_to_drop(match, turn);
        if (!key) {
            return;
        }

        remove_spawn_key(match.spawn_keys, *key);
    }
}

}  // namespace wh::sim
