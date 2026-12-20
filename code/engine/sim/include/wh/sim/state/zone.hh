// SPDX-License-Identifier: GPL-3.0-or-later
// The zone (docs/plans/realtime.md, section '1c. Zone and sized land'): as
// the turns go by the land closes in on a final zone, and the water
// rises. It is a WORMHEAD rule: only a match under the WORMHEAD logic version
// with a zone rule has it, and only wormhead's own match setup turns it on
// (enable_zone), so no WA match and no recording ever does. Its state is
// kept outside WA's stream image; the match's checksum adds it
// (zone_checksum) under the WORMHEAD logic version only.
//
// The zone is a span of the landscape clip's columns, from its left edge up
// to but not including its right. It starts as the whole clip and closes on
// the final zone, in the rule's steps, each moving both edges the same share
// of their way. The final zone is the rule's share of the clip's width, drawn
// from the match's seed among the spans holding at least half the most land
// any span holds above the water, so that the last fights are on land.
// Between turns, as the manager plays a turn's end out, once
// `first_turn` turns have been played and every `every` turns after, the zone
// closes a step: the collision mask outside it is cleared, the whole height
// of the clip, an indestructible landscape's too, and what stood there falls.
// From turn `water_turn` on the water rises `water_pixels` after every turn.
// A rule that raises water controls the match's water alone: sudden death's
// own rise does not happen, before the zone's first rise or after it; a rule
// that never raises water leaves sudden death's rise as it is. The turns
// counted are those played: not the match's start, nor its placement turns.
#pragma once

#include <cstdint>
#include <optional>

namespace wh::sim {

struct MatchState;

// The zone rule's options.
struct ZoneRule {
    // The turns played before the zone first closes (1..MOST_ZONE_TURN), and
    // between its steps after (1..MOST_ZONE_EVERY).
    std::int32_t first_turn = 10;
    std::int32_t every = 3;
    // How many steps it closes in (1..MOST_ZONE_STEPS), and the final zone's
    // width, a percentage of the clip's (1..100).
    std::int32_t steps = 5;
    std::int32_t final_percent = 25;
    // The turn from which the water rises after every turn (0 for never, or
    // 1..MOST_ZONE_TURN), and by how many pixels (0..MOST_ZONE_WATER).
    std::int32_t water_turn = 16;
    std::int32_t water_pixels = 20;

    friend bool operator==(const ZoneRule&, const ZoneRule&) = default;
};

inline constexpr std::int32_t MOST_ZONE_TURN = 999;
inline constexpr std::int32_t MOST_ZONE_EVERY = 99;
inline constexpr std::int32_t MOST_ZONE_STEPS = 20;
inline constexpr std::int32_t MOST_ZONE_WATER = 200;

// A span of columns, from `left` up to but not including `right`.
struct ZoneEdges {
    std::int32_t left = 0;
    std::int32_t right = 0;

    friend bool operator==(const ZoneEdges&, const ZoneEdges&) = default;
};

// The match's zone: its rule, the clip's columns as it was turned on and the
// final zone, the turns counted and the steps closed, and whether a step and
// the water's rise are due before the next turn.
struct ZoneState {
    ZoneRule rule;
    ZoneEdges whole;
    ZoneEdges target;
    std::uint32_t turns = 0;
    std::uint32_t closed = 0;
    bool close_due = false;
    bool water_due = false;

    friend bool operator==(const ZoneState&, const ZoneState&) = default;
};

// Turns the zone rule on for a match wormhead's own setup has set up at a WA
// logic version: the match moves to the WORMHEAD logic version, the zone is
// the landscape's clip, and the final zone is drawn from the match's seed
// and its land. The rule's options are held to their ranges. Call it after
// the clip, border mask, water level and match seed are set, since it reads
// them once.
void enable_zone(MatchState& match, const ZoneRule& rule);

// The zone once `steps` of its steps have closed (the final zone from the
// rule's steps on).
[[nodiscard]] ZoneEdges zone_edges(const ZoneState& zone, std::uint32_t steps);

// What a front end shows of the zone: where it is, where it will be after
// its next step (its warning line), none once it is final, and the turns to
// play until then (0 while the step is due); the turns to play until the
// water first rises for it, 0 once it rises after every turn, none when the
// rule never raises it.
struct ZoneView {
    ZoneEdges now;
    std::optional<ZoneEdges> next;
    std::uint32_t turns_to_next = 0;
    std::optional<std::uint32_t> turns_to_water;

    friend bool operator==(const ZoneView&, const ZoneView&) = default;
};

// The zone as the match stands; none without the zone rule.
[[nodiscard]] std::optional<ZoneView> zone_of(const MatchState& match);

// The zone's part of the match's checksum (match_checksum.hh): the hash of
// its rule, its edges, its counts and what is due; 0 without the zone rule.
[[nodiscard]] std::uint32_t zone_checksum(const MatchState& match);

}  // namespace wh::sim
