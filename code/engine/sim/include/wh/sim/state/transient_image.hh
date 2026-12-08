// SPDX-License-Identifier: GPL-3.0-or-later
// The state outside the stream, in a form two sides can compare and a
// recording can carry: the transient fields (MatchTransient), each entity's
// broad-phase flag by its place in the world's list of all entities, and the
// teams' transient fields in the tree's order. WA.exe keeps the same values
// in the match's data, its entities and its team objects.
#pragma once

#include <wh/sim/state/match_state.hh>

#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace wh::sim {

struct TransientImage {
    MatchTransient fields;  // with no collision cache entity
    // The collision cache's entity, by its index in the world's list of all
    // entities; -1 for none, and then the cache's other fields are 0.
    std::int32_t cache_entity = -1;
    // Per slot of that list: 1 when its entity's broad-phase flag is set, 2
    // for an empty slot.
    std::vector<std::uint8_t> overlaps;
    // Per slot of that list: 1 when its entity is a worm whose look message PRESENTATION
    // asked for, else 0.
    std::vector<std::uint8_t> looks;
    std::vector<TeamTransient> teams;

    friend bool operator==(const TransientImage&, const TransientImage&) = default;
};

[[nodiscard]] TransientImage transient_of(const MatchState& state);

// Puts the image into a state whose world list and teams are in the image's
// order (a state read from WA.exe's stream is).
void apply_transient(MatchState& state, const TransientImage& image);

// Every plain value of the image with its name: the transient fields, then
// each team's ("team 1 aim weapon", ...). The cache entity and the
// broad-phase flags are left to the image's own members.
using NamedValue = std::pair<std::string, std::int64_t>;
[[nodiscard]] std::vector<NamedValue> describe(const TransientImage& image);

// Sets the named values, each to the width of its field; returns the names
// the image has no field for. The teams named must be in the image already.
std::vector<std::string> assign(TransientImage& image, std::span<const NamedValue> values);

}  // namespace wh::sim
