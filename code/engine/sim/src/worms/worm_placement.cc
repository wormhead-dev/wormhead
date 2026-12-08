// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_placement.hh>

#include <objects/drop_point.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/match/spawn_keys.hh>

#include <cassert>
#include <cstddef>
#include <optional>

namespace wh::sim {

namespace {

using math::Fixed;

// 0xD8F00000: -10000 pixels, where a worm placed by hand waits.
constexpr Fixed WAITING_HEIGHT = Fixed::from_int(-10000);

// A key is a point x << 16 | y.
Fixed key_x(std::int32_t key) { return Fixed::from_raw(math::wrapping_mul(key >> 16, Fixed::ONE_RAW)); }

Fixed key_y(std::int32_t key) { return Fixed::from_raw(math::wrapping_mul(key & 0xFFFF, Fixed::ONE_RAW)); }

// The key the worm takes, which stays in the list.
std::optional<std::int32_t> chosen_key(MatchState& match, const SettingsBlock& settings, std::int32_t team) {
    const SpawnKeys& keys = match.spawn_keys;

    if (settings.spawn_keys_in_order != 0) {
        const RosterRecord& roster = settings.roster[static_cast<std::size_t>(team - 1)];
        if ((roster.alliance & 1) != 0) {
            return last_spawn_key(keys);
        }

        if (keys.entries.empty()) {
            return std::nullopt;
        }

        return keys.entries.front().key;
    }

    // The placement generator's step, inline; the roll is its state's
    // bits 8 and up.
    return pick_weighted_key(keys, match.transient.placement_random.next() >> 8);
}

}  // namespace

std::expected<WormPlacement, setup::SetupStop> place_worm(MatchState& match, const SettingsBlock& settings,
                                                          std::int32_t team, const RosterWorm& worm) {
    assert(team >= 1 && static_cast<std::size_t>(team) <= settings.roster.size());

    if (worm.has_start != 0) {
        return WormPlacement{.x = Fixed::from_raw(math::wrapping_mul(worm.start_x, Fixed::ONE_RAW)),
                             .y = Fixed::from_raw(math::wrapping_mul(worm.start_y, Fixed::ONE_RAW)),
                             .by_hand = false};
    }

    if (match.setup.worm_placement > PlacementRule::SPAWN_KEYS) {
        return WormPlacement{.x = Fixed::from_raw(math::wrapping_mul(match.setup.map_width, Fixed::ONE_RAW) / 2),
                             .y = WAITING_HEIGHT,
                             .by_hand = true};
    }

    const std::optional<std::int32_t> key = chosen_key(match, settings, team);
    if (!key) {
        const std::optional<DropPoint> point = pick_worm_respawn_position(match, DropRandom::PLACEMENT);
        if (!point) {
            return std::unexpected(setup::SetupStop{.blocker = setup::SetupBlocker::UNPORTED,
                                                    .detail = "a division WA.exe faults on (a map of no width)"});
        }

        return WormPlacement{.x = point->x, .y = point->y, .by_hand = false};
    }

    remove_spawn_key(match.spawn_keys, *key);
    return WormPlacement{.x = key_x(*key), .y = key_y(*key), .by_hand = false};
}

}  // namespace wh::sim
