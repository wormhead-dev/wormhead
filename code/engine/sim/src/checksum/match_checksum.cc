// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/checksum/match_checksum.hh>

#include <match/object_random.hh>
#include <match/round_gate.hh>
#include <turn/immediate_shots.hh>
#include <turn/turn_policy.hh>

#include <wh/sim/checksum/sync_hash.hh>
#include <wh/sim/state/state_stream.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::sim {

namespace {

// The collision mask keeps one bit a pixel.
constexpr std::size_t MASK_BITS_PER_PIXEL = 1;

void put_word(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (std::size_t at = 0; at < 4; ++at) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * at)));
    }
}

void put_zone(std::vector<std::uint8_t>& bytes, const std::optional<WormheadMapRegion>& zone) {
    bytes.push_back(zone ? 1 : 0);
    const WormheadMapRegion region = zone.value_or(WormheadMapRegion{});
    put_word(bytes, static_cast<std::uint32_t>(region.left));
    put_word(bytes, static_cast<std::uint32_t>(region.top));
    put_word(bytes, static_cast<std::uint32_t>(region.right));
    put_word(bytes, static_cast<std::uint32_t>(region.bottom));
}

// The WORMHEAD rule state's part of the checksum: its bytes, only under the
// WORMHEAD logic version and only when the match has rules. A WA match keeps
// the checksum it always had.
std::uint32_t wormhead_rules_checksum(const MatchState& state) {
    if (!state.settings.rules().wormhead() || !state.wormhead_rules || !any_rule(*state.wormhead_rules)) {
        return 0;
    }

    const WormheadRules& rules = *state.wormhead_rules;
    std::vector<std::uint8_t> bytes;
    bytes.push_back(static_cast<std::uint8_t>(rules.game_mode));
    bytes.push_back(static_cast<std::uint8_t>(rules.turn_mode));
    bytes.push_back(static_cast<std::uint8_t>(rules.turn_end));
    bytes.push_back(static_cast<std::uint8_t>(rules.ghost_worms));
    bytes.push_back(static_cast<std::uint8_t>(rules.community.crate_before_attack));
    bytes.push_back(static_cast<std::uint8_t>(rules.community.require_attack_from_rope));
    bytes.push_back(static_cast<std::uint8_t>(rules.community.attack_target));
    put_zone(bytes, rules.map.spawn_zone);
    put_zone(bytes, rules.map.finish_zone);
    bytes.push_back(static_cast<std::uint8_t>(rules.fog_of_war.has_value()));
    const WormheadFogOfWarRule fog = rules.fog_of_war.value_or(WormheadFogOfWarRule{});
    put_word(bytes, static_cast<std::uint32_t>(fog.radius));
    put_word(bytes, static_cast<std::uint32_t>(fog.cell_size));
    bytes.push_back(static_cast<std::uint8_t>(fog.line_of_sight));
    bytes.push_back(static_cast<std::uint8_t>(rules.rising_water.has_value()));
    const WormheadRisingWaterRule water = rules.rising_water.value_or(WormheadRisingWaterRule{});
    put_word(bytes, static_cast<std::uint32_t>(water.first_turn));
    put_word(bytes, static_cast<std::uint32_t>(water.interval));
    put_word(bytes, static_cast<std::uint32_t>(water.rise_pixels));
    if (rules.rising_water) {
        put_word(bytes, state.scheduled_rises);
    }

    return hash_bytes(bytes);
}

}  // namespace

// The landscape's checksum. The picture's checksum compares
// its row count and row length signed, so a negative size hashes as nothing.
std::uint32_t landscape_checksum(const Landscape& landscape) {
    const CollisionMask& mask = landscape.mask;
    return hash_bitmap({.pixels = mask.rows,
                        .width = static_cast<std::size_t>(std::max(mask.width, 0)),
                        .rows = static_cast<std::size_t>(std::max(mask.height, 0)),
                        .stride = mask.stride,
                        .bits_per_pixel = MASK_BITS_PER_PIXEL});
}

// The local checksum's broadcast and the sync point's single pass: record 0
// folded from 0, plus the landscape's part.
std::uint32_t match_checksum(const MatchState& state) {
    const auto image = write_state(state);
    return hash_bytes(image.hashed) + landscape_checksum(state.landscape) + wormhead_rules_checksum(state) +
           turn_policy(state).state_checksum(state) + immediate_shots_checksum(image.immediate_shots) +
           round_gate_checksum(state) + object_random_checksum(image.object_random);
}

// The game's snapshot branch sets a flag and stores the frame counter,
// already moved on by the step. The counter only grows
// between snapshots, so the two match only after the step that took it.
bool took_sync_point(const MatchState& state) {
    const TurnSync& sync = state.transient.sync;
    return sync.snapshot_taken != 0 && sync.snapshot_frame == state.data.frame.frame;
}

}  // namespace wh::sim
