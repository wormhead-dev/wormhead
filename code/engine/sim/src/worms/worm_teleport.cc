// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_teleport.hh>

#include <match/camera.hh>
#include <world/collision.hh>
#include <world/entity_sound.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_sound.hh>

#include <wh/math/game_sort.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/match/placement.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <span>
#include <variant>

namespace wh::sim {

namespace {

using math::Fixed;

// The integer part of a 16.16 value as WA.exe reads it here: the high half,
// sign-extended.
std::int32_t pixel_of(Fixed value) { return static_cast<std::int16_t>(value.whole()); }

Fixed from_pixel(std::int32_t pixel) { return Fixed::from_raw(math::wrapping_mul(pixel, Fixed::ONE_RAW)); }

// The worm's collision layers, swapped for its probe layers while `test`
// runs, as the queries and the moves to the target do.
template <typename Test>
auto with_probe_layers(Worm& worm, Test test) {
    EntityBlock& entity = worm.entity.block;
    const std::uint32_t saved = entity.collides_with;
    entity.collides_with = worm.block.probe_layers;
    const auto result = test();
    entity.collides_with = saved;
    return result;
}

// The worm's move query: it moves to the pixel, then back with layer 1
// only; whether the first move went.
bool fits_by_moving(MatchState& match, ObjectId self, Worm& worm, std::int32_t x, std::int32_t y) {
    return with_probe_layers(worm, [&] {
        EntityBlock& entity = worm.entity.block;
        const Fixed from_x = entity.x;
        const Fixed from_y = entity.y;
        const bool moved = move_to(match, self, from_pixel(x), from_pixel(y));
        entity.collides_with = 2;
        move_to(match, self, from_x, from_y);
        return moved;
    });
}

// The fit query: nothing in the probe layers overlaps the worm at the pixel.
bool fits_in_place(MatchState& match, ObjectId self, Worm& worm, std::int32_t x, std::int32_t y) {
    return with_probe_layers(worm,
                             [&] { return find_collision_at(match, self, from_pixel(x), from_pixel(y)) == NO_OBJECT; });
}

// Moves the worm to its target with its probe layers.
void move_to_target(MatchState& match, ObjectId self, Worm& worm) {
    with_probe_layers(worm, [&] {
        return move_to(match, self, Fixed::from_raw(worm.block.target_x), Fixed::from_raw(worm.block.target_y));
    });
}

// Below logic version 2: from version -1 nothing at pixel 896 or lower; the
// pixel itself, else the nearest of the 31 above it (none in a bordered
// map's top 8 rows), else of the 31 below, each by its move query.
std::optional<Clearance> clearance_before_2(MatchState& match, ObjectId self, Fixed x, Fixed y) {
    constexpr std::int32_t LOWEST = 896;
    constexpr std::int32_t REACH = 32;
    constexpr std::int32_t BORDER_ROWS = 8;

    if (match.settings.rules().clearance_stops_at_896() &&
        static_cast<std::int32_t>(static_cast<std::uint32_t>(y.raw()) & 0xFFFF0000u) >=
            math::wrapping_mul(LOWEST, Fixed::ONE_RAW)) {
        return std::nullopt;
    }

    Worm& worm = match.objects.get<Worm>(self);
    const std::int32_t pixel_x = pixel_of(x);
    const std::int32_t pixel_y = pixel_of(y);
    const bool bordered = match.setup.has_border;
    const auto at = [&](std::int32_t row) { return Clearance{.x = from_pixel(pixel_x), .y = from_pixel(row)}; };
    if (fits_by_moving(match, self, worm, pixel_x, pixel_y)) {
        if (bordered && pixel_y < BORDER_ROWS) {
            return std::nullopt;
        }

        return at(pixel_y);
    }

    for (std::int32_t step = 1; step < REACH; ++step) {
        const std::int32_t row = pixel_y - step;
        if (bordered && row < BORDER_ROWS) {
            break;
        }

        if (fits_by_moving(match, self, worm, pixel_x, row)) {
            return at(row);
        }
    }

    for (std::int32_t step = 1; step < REACH; ++step) {
        if (fits_by_moving(match, self, worm, pixel_x, pixel_y + step)) {
            return at(pixel_y + step);
        }
    }

    return std::nullopt;
}

// It with flag 2 or more: the cursor's search (placement.hh).
std::optional<PlacementSpot> nearest_clearance(MatchState& match, ObjectId self, Worm& worm, Fixed x, Fixed y) {
    constexpr std::int32_t EDGE = 8;
    constexpr std::uint32_t RESTING_COST = 4;
    const std::int32_t pixel_x = pixel_of(x);
    const std::int32_t pixel_y = pixel_of(y);
    if (pixel_y >= match.data.frame.lowest_spawn_y) {
        return std::nullopt;
    }

    const std::span<const SearchPoint> points = search_points();
    std::uint32_t best = std::numeric_limits<std::uint32_t>::max();
    std::optional<PlacementSpot> found;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const SearchPoint point = points[index];
        const std::int32_t point_x = pixel_x + point.dx;
        const std::int32_t point_y = pixel_y + point.dy;
        if (match.setup.has_border && point_y < EDGE) {
            continue;
        }

        if (match.settings.roof_without_border && (point_x < EDGE || point_x >= match.setup.map_width - EDGE ||
                                                   point_y >= match.data.frame.water_level - EDGE)) {
            continue;
        }

        const auto cost = static_cast<std::uint32_t>(std::abs(point.dx) + std::abs(point.dy));
        if (cost >= best) {
            break;
        }

        if (!fits_in_place(match, self, worm, point_x, point_y)) {
            continue;
        }

        std::uint32_t ranked = 0;

        if (index > 0) {
            ranked = cost;

            if (fits_in_place(match, self, worm, point_x, point_y + 1)) {
                ranked += RESTING_COST;
            }
        }

        if (ranked < best) {
            best = ranked;
            found = PlacementSpot{.x = from_pixel(point_x), .y = from_pixel(point_y)};
        }
    }

    return found;
}

constexpr std::int32_t TELEPORT_STEP = 0x28F;
constexpr std::int32_t ARRIVAL = 0x8000;
constexpr std::int32_t TELEPORT_GLYPH = 424;

}  // namespace

std::span<const SearchPoint> search_points() {
    static const auto TABLE = [] {
        constexpr std::int32_t RADIUS = 16;
        constexpr std::size_t SIDE = (2 * RADIUS) + 1;
        struct Table {
            std::array<SearchPoint, SIDE * SIDE> points{};
            std::size_t count = SIDE * SIDE;
        } built;
        std::size_t next = 0;

        for (std::int32_t dx = -RADIUS; dx <= RADIUS; ++dx) {
            for (std::int32_t dy = -RADIUS; dy <= RADIUS; ++dy) {
                built.points.at(next++) =
                    SearchPoint{.dx = static_cast<std::int8_t>(dx), .dy = static_cast<std::int8_t>(dy)};
            }
        }

        math::game_sort(std::span<SearchPoint>(built.points), [](const SearchPoint& a, const SearchPoint& b) {
            return std::abs(a.dx) - std::abs(b.dx) - std::abs(b.dy) + std::abs(a.dy);
        });
        const auto beyond = [](const SearchPoint& point) {
            return (point.dx * point.dx) + (point.dy * point.dy) > RADIUS * RADIUS;
        };

        while (beyond(built.points.at(built.count - 1))) {
            --built.count;
        }

        return built;
    }();
    return std::span<const SearchPoint>(TABLE.points).first(TABLE.count);
}

std::optional<Clearance> find_clearance(MatchState& match, ObjectId self, Fixed x, Fixed y) {
    const Rules rules = match.settings.rules();
    if (!rules.clearance_search()) {
        return clearance_before_2(match, self, x, y);
    }

    // From logic version 2. Every caller searches the worm's points
    // below logic version 31 and tries only the first, the pixel
    // itself, from it (the flag the callers pass).
    constexpr std::int32_t EDGE = 8;
    const bool searches = !rules.clearance_tries_only_point();
    const std::int32_t pixel_x = pixel_of(x);
    const std::int32_t pixel_y = pixel_of(y);
    if (pixel_y >= match.data.frame.lowest_spawn_y) {
        return std::nullopt;
    }

    Worm& worm = match.objects.get<Worm>(self);
    const std::span<const SearchPoint> points = search_points().first(searches ? search_points().size() : 1);
    for (const SearchPoint& point : points) {
        const std::int32_t point_x = pixel_x + point.dx;
        const std::int32_t point_y = pixel_y + point.dy;

        // A bordered map's top 8 rows: before logic version 26 they end the
        // search, from it the point is passed over.
        if (match.setup.has_border && point_y < EDGE) {
            if (!rules.clearance_passes_border_rows()) {
                return std::nullopt;
            }

            continue;
        }

        // A map whose top blocks worms keeps them 8 pixels from its sides
        // (from logic version 26) and above the water (from 31), up to 52
        // (from 53 only while searching, which those rules never do).
        if (match.settings.roof_without_border && !rules.roof_margins_only_when_searching()) {
            if (rules.clearance_keeps_off_sides() && (point_x < EDGE || point_x >= match.setup.map_width - EDGE)) {
                continue;
            }

            if (rules.clearance_keeps_above_water() && point_y >= match.data.frame.water_level - EDGE) {
                continue;
            }
        }

        const bool fits = rules.clearance_by_query() ? fits_in_place(match, self, worm, point_x, point_y)
                                                     : fits_by_moving(match, self, worm, point_x, point_y);
        if (fits) {
            return Clearance{.x = from_pixel(point_x), .y = from_pixel(point_y)};
        }
    }

    return std::nullopt;
}

std::optional<PlacementSpot> probe_placement(MatchState& match, const PlacementProbe& probe) {
    auto* const node = match.objects.find(probe.worm);
    auto* const worm = node == nullptr ? nullptr : std::get_if<Worm>(&node->kind);
    if (worm == nullptr) {
        return std::nullopt;
    }

    return nearest_clearance(match, probe.worm, *worm, probe.x, probe.y);
}

std::optional<PlacementSpot> placement_spot(const MatchState& match, const PlacementProbe& probe) {
    MatchState scratch = match;
    return probe_placement(scratch, probe);
}

void probe_target(Worm& worm, const TargetScan& scan, MatchDelivery& delivery) {
    const WormBlock& block = worm.block;
    if (scan.worm != static_cast<std::int32_t>(block.slot) || block.has_turn == 0 || block.turn_ending != 0) {
        return;
    }

    fits_by_moving(delivery.context(), delivery.self(), worm, scan.target_x, scan.target_y);
}

void teleport(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    if (block.placement_owed == 0) {
        set_state(worm, WormState::TELEPORTING, delivery);
        return;
    }

    // A worm placed pops in, sparkling at its target.
    restart_voice(worm, delivery, ids::EffectSample::WORM_POP, UNIT_SOUND, WORM_VOICE_PRIORITY);
    delivery.emit(PlacementSparkled{.x = Fixed::from_raw(block.target_x), .y = Fixed::from_raw(block.target_y)});
    move_to_target(match, delivery.self(), worm);
    set_state(worm, match.settings.rules().teleported_worm_blocked() ? WormState::IDLE_BLOCKED : WormState::IDLE,
              delivery);
    worm.entity.block.settle_hold = 0;
    block.placement_owed = 0;
    block.ground_slope = 0;
    block.probe_ground = 0;
    block.slope_direction = SlopeStance::LEVEL;
    record_worm_focus(match, worm);
    // The game log's line: drawing.
}

void enter_teleporting(Worm& worm, MatchState& match) {
    ++record_of(match, worm).teleports;
    reset_animation(worm.animation);
    queue_animation(worm.animation, TELEPORT_GLYPH, match);
    worm.block.teleport_progress = 0;
    record_worm_focus(match, worm);
}

void tick_teleporting(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const std::int32_t progress = math::wrapping_add(block.teleport_progress, TELEPORT_STEP);
    if (block.teleport_progress <= ARRIVAL && progress > ARRIVAL) {
        move_to_target(match, delivery.self(), worm);
        block.ground_slope = 0;
        block.slope_direction = SlopeStance::LEVEL;
        block.probe_ground = match.settings.rules().teleport_probes_ground() ? 1 : 0;
        record_worm_focus(match, worm);
    }

    block.teleport_progress = progress;

    if (progress >= Fixed::ONE_RAW) {
        set_state(worm, WormState::IDLE, delivery);
    }
}

}  // namespace wh::sim
