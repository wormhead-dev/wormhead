// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/checksum/match_checksum.hh>

#include <wh/sim/checksum/sync_hash.hh>
#include <wh/sim/state/realtime.hh>
#include <wh/sim/state/state_stream.hh>
#include <wh/sim/state/zone.hh>

#include <algorithm>
#include <cstddef>

namespace wh::sim {

namespace {

// The collision mask keeps one bit a pixel.
constexpr std::size_t MASK_BITS_PER_PIXEL = 1;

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
// folded from 0, plus the landscape's part, plus under WORMHEAD's rules the
// realtime rule's and the zone's.
std::uint32_t match_checksum(const MatchState& state) {
    return hash_bytes(write_state(state).hashed) + landscape_checksum(state.landscape) + realtime_checksum(state) +
           zone_checksum(state);
}

// The game's snapshot branch sets a flag and stores the frame counter,
// already moved on by the step. The counter only grows
// between snapshots, so the two match only after the step that took it.
bool took_sync_point(const MatchState& state) {
    const TurnSync& sync = state.transient.sync;
    return sync.snapshot_taken != 0 && sync.snapshot_frame == state.data.frame.frame;
}

}  // namespace wh::sim
