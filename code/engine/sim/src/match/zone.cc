// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/zone.hh>

#include <world/terrain_undo.hh>

#include <wh/math/random.hh>
#include <wh/sim/checksum/sync_hash.hh>
#include <wh/sim/events/land_edit.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/zone.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::sim {

namespace {

// Spreads the match's seed for the final zone's draw, apart from the teams'
// own generators (realtime.cc).
constexpr std::uint32_t ZONE_SEED_SPREAD = 0x7F4A7C15;
constexpr std::int64_t WHOLE_PERCENT = 100;
constexpr std::size_t CHECKSUM_BYTES = 50;

[[nodiscard]] bool active(const MatchState& match) {
    return match.zone.has_value() && match.settings.rules().wormhead();
}

// The rule's options held to their ranges.
[[nodiscard]] ZoneRule held(const ZoneRule& rule) {
    return {.first_turn = std::clamp(rule.first_turn, 1, MOST_ZONE_TURN),
            .every = std::clamp(rule.every, 1, MOST_ZONE_EVERY),
            .steps = std::clamp(rule.steps, 1, MOST_ZONE_STEPS),
            .final_percent = std::clamp(rule.final_percent, 1, static_cast<std::int32_t>(WHOLE_PERCENT)),
            .water_turn = std::clamp(rule.water_turn, 0, MOST_ZONE_TURN),
            .water_pixels = std::clamp(rule.water_pixels, 0, MOST_ZONE_WATER)};
}

// The turn after which the zone closes its next step.
[[nodiscard]] std::uint32_t next_close_turn(const ZoneState& zone) {
    return static_cast<std::uint32_t>(zone.rule.first_turn) +
           (static_cast<std::uint32_t>(zone.rule.every) * zone.closed);
}

[[nodiscard]] bool closes_again(const ZoneState& zone) {
    return zone.closed < static_cast<std::uint32_t>(zone.rule.steps);
}

[[nodiscard]] bool water_rises(const ZoneRule& rule) { return rule.water_turn != 0 && rule.water_pixels != 0; }

// The collision mask's columns from `from` up to but not including `to`, the
// whole height of the landscape's clip, cleared.
void cut_columns(MatchState& match, std::int32_t from, std::int32_t to) {
    Landscape& landscape = match.landscape;
    CollisionMask& mask = landscape.mask;
    const std::int32_t left = std::max(from, 0);
    const std::int32_t right = std::min(to, mask.width);
    const std::int32_t top = std::max(landscape.clip_top, 0);
    const std::int32_t bottom = std::min(landscape.clip_bottom, mask.height);
    if (left >= right || top >= bottom) {
        return;
    }

    save_terrain_undo(match, left, top, right, bottom);

    for (std::int32_t row = top; row < bottom; ++row) {
        const std::size_t start = static_cast<std::size_t>(row) * mask.stride;
        for (std::int32_t column = left; column < right; ++column) {
            std::uint8_t& byte = mask.rows[start + static_cast<std::size_t>(column / 8)];
            byte = static_cast<std::uint8_t>(byte & ~(1U << static_cast<std::uint32_t>(column % 8)));
        }
    }
}

// The land in the zone's columns, from the clip's top down to the water: entry
// k counts the collision mask's set pixels in the first k columns.
[[nodiscard]] std::vector<std::int64_t> land_before(const MatchState& match, const ZoneEdges& whole) {
    const Landscape& landscape = match.landscape;
    const CollisionMask& mask = landscape.mask;
    const auto columns = static_cast<std::size_t>(std::int64_t{whole.right} - whole.left);
    std::vector<std::int64_t> land(columns + 1, 0);
    const std::int32_t left = std::max(whole.left, 0);
    const std::int32_t right = std::min(whole.right, mask.width);
    const std::int32_t top = std::max(landscape.clip_top, 0);
    const std::int32_t bottom = std::min({landscape.clip_bottom, mask.height, match.data.frame.water_level});

    for (std::int32_t row = top; row < bottom; ++row) {
        const std::size_t start = static_cast<std::size_t>(row) * mask.stride;
        for (std::int32_t column = left; column < right; ++column) {
            const std::uint8_t byte = mask.rows[start + static_cast<std::size_t>(column / 8)];
            if (((byte >> static_cast<std::uint32_t>(column % 8)) & 1U) != 0) {
                ++land[static_cast<std::size_t>(column - whole.left) + 1];
            }
        }
    }

    for (std::size_t column = 1; column <= columns; ++column) {
        land[column] += land[column - 1];
    }

    return land;
}

void put_word(std::array<std::uint8_t, CHECKSUM_BYTES>& bytes, std::size_t at, std::uint32_t word) {
    for (std::size_t byte = 0; byte < 4; ++byte) {
        bytes[at + byte] = static_cast<std::uint8_t>(word >> (8 * byte));
    }
}

}  // namespace

void enable_zone(MatchState& match, const ZoneRule& rule) {
    match.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    ZoneState& zone = match.zone.emplace();
    zone.rule = held(rule);

    const Landscape& landscape = match.landscape;
    zone.whole = {.left = landscape.clip_left, .right = std::max(landscape.clip_left, landscape.clip_right)};

    const std::int64_t width = std::int64_t{zone.whole.right} - zone.whole.left;
    const std::int64_t target =
        std::max(width * zone.rule.final_percent / WHOLE_PERCENT, std::min<std::int64_t>(width, 1));

    // The land in each span the final zone could take, and the most of it.
    const std::vector<std::int64_t> land = land_before(match, zone.whole);
    const auto spans = static_cast<std::size_t>(width - target + 1);
    const auto span_land = [&](std::size_t offset) {
        return land[offset + static_cast<std::size_t>(target)] - land[offset];
    };
    std::int64_t most = 0;
    for (std::size_t offset = 0; offset < spans; ++offset) {
        most = std::max(most, span_land(offset));
    }

    // The spans with at least half the most land, so that the last fights
    // are on land; the high bits of the generator's second draw pick one, by
    // which seeds a little apart draw far apart.
    const auto enough = [&](std::size_t offset) { return span_land(offset) * 2 >= most; };
    std::uint64_t choices = 0;
    for (std::size_t offset = 0; offset < spans; ++offset) {
        choices += enough(offset) ? 1U : 0U;
    }

    math::Lcg seed(match.data.random.match_random ^ ZONE_SEED_SPREAD);
    static_cast<void>(seed.next());
    std::uint64_t pick = (std::uint64_t{seed.next()} * choices) >> 32;
    std::size_t offset = 0;
    while (!enough(offset) || pick-- != 0) {
        ++offset;
    }

    const std::int64_t left = zone.whole.left + static_cast<std::int64_t>(offset);
    zone.target = {.left = static_cast<std::int32_t>(left), .right = static_cast<std::int32_t>(left + target)};
}

ZoneEdges zone_edges(const ZoneState& zone, std::uint32_t steps) {
    const std::int64_t all = std::max(zone.rule.steps, 1);
    const std::int64_t done = std::min<std::int64_t>(steps, all);
    const auto toward = [&](std::int32_t from, std::int32_t to) {
        return static_cast<std::int32_t>(from + ((std::int64_t{to} - from) * done / all));
    };
    return {.left = toward(zone.whole.left, zone.target.left), .right = toward(zone.whole.right, zone.target.right)};
}

std::optional<ZoneView> zone_of(const MatchState& match) {
    if (!active(match)) {
        return std::nullopt;
    }

    const ZoneState& zone = match.zone.value();
    ZoneView view;
    view.now = zone_edges(zone, zone.closed);

    if (closes_again(zone)) {
        view.next = zone_edges(zone, zone.closed + 1);
        view.turns_to_next = next_close_turn(zone) - std::min(zone.turns, next_close_turn(zone));
    }

    if (water_rises(zone.rule)) {
        const auto first = static_cast<std::uint32_t>(zone.rule.water_turn);
        view.turns_to_water = first - std::min(zone.turns, first);
    }

    return view;
}

std::uint32_t zone_checksum(const MatchState& match) {
    if (!active(match)) {
        return 0;
    }

    const ZoneState& zone = match.zone.value();
    std::array<std::uint8_t, CHECKSUM_BYTES> bytes{};
    std::size_t at = 0;
    for (const std::int32_t word :
         {zone.rule.first_turn, zone.rule.every, zone.rule.steps, zone.rule.final_percent, zone.rule.water_turn,
          zone.rule.water_pixels, zone.whole.left, zone.whole.right, zone.target.left, zone.target.right}) {
        put_word(bytes, at, static_cast<std::uint32_t>(word));
        at += 4;
    }

    put_word(bytes, at, zone.turns);
    put_word(bytes, at + 4, zone.closed);
    bytes[at + 8] = static_cast<std::uint8_t>(zone.close_due ? 1U : 0U);
    bytes[at + 9] = static_cast<std::uint8_t>(zone.water_due ? 1U : 0U);
    return hash_bytes(bytes);
}

void end_zone_turn(MatchState& match, const ManagerTurnBlock& turn) {
    if (!active(match) || turn.match_start_pending != 0) {
        return;
    }

    ZoneState& zone = match.zone.value();
    ++zone.turns;

    if (closes_again(zone) && zone.turns >= next_close_turn(zone)) {
        zone.close_due = true;
    }

    if (water_rises(zone.rule) && zone.turns >= static_cast<std::uint32_t>(zone.rule.water_turn)) {
        zone.water_due = true;
    }
}

bool zone_close_due(const MatchState& match) { return active(match) && match.zone.value().close_due; }

void close_zone(MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ZoneState& zone = match.zone.value();
    zone.close_due = false;
    ++zone.closed;

    const ZoneEdges edges = zone_edges(zone, zone.closed);
    cut_columns(match, zone.whole.left, edges.left);
    cut_columns(match, edges.right, zone.whole.right);
    delivery.emit(ZoneCut{.left = edges.left, .right = edges.right});
}

bool zone_water_rises(const MatchState& match) { return active(match) && water_rises(match.zone.value().rule); }

std::optional<std::int32_t> zone_water_due(const MatchState& match) {
    if (!active(match) || !match.zone.value().water_due) {
        return std::nullopt;
    }

    return match.zone.value().rule.water_pixels;
}

void zone_water_started(MatchState& match) { match.zone.value().water_due = false; }

}  // namespace wh::sim
