// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/collision.hh>

#include <match/realtime.hh>
#include <teams/team_records.hh>
#include <world/entities.hh>

#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstddef>
#include <limits>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_sub;

constexpr std::int32_t PIXEL = Fixed::ONE_RAW;

// The 32 bits of a mask row starting at word `word` (the base side of the
// overlap walk reads whole dwords, padding included).
std::uint32_t row_word(const CollisionMask& mask, std::int32_t row, std::int32_t word) {
    const std::size_t at = static_cast<std::size_t>(row) * mask.stride + static_cast<std::size_t>(word) * 4;
    std::uint32_t value = 0;

    for (std::size_t byte = 0; byte < 4; ++byte) {
        if (at + byte < mask.rows.size()) {
            value |= static_cast<std::uint32_t>(mask.rows[at + byte]) << (8 * byte);
        }
    }

    return value;
}

// The 32 bits starting at bit `start` of an entity mask's row, bits outside
// the mask's width zero: a word of the mask drawn `start` pixels left, which
// is what a collision shape keeps as its 32 pre-shifted copies.
std::uint32_t shifted_word(const CollisionMask& mask, std::int32_t row, std::int32_t start) {
    std::uint32_t value = 0;

    for (std::int32_t bit = 0; bit < 32; ++bit) {
        const std::int32_t column = start + bit;
        if (column < 0 || column >= mask.width) {
            continue;
        }

        const std::size_t at = static_cast<std::size_t>(row) * mask.stride + static_cast<std::size_t>(column / 8);
        if (at < mask.rows.size() && ((mask.rows[at] >> (column % 8)) & 1) != 0) {
            value |= 1u << bit;
        }
    }

    return value;
}

// The overlap test: `overlay` (an entity mask drawn `shift` pixels
// right) with its top-left at (x, y) in `base`, x 32-aligned; the walk ANDs
// whole aligned dwords of the two, clipped to the base's size.
bool overlap_walk(const CollisionMask& base, const CollisionMask& overlay, std::int32_t shift, std::int32_t x,
                  std::int32_t y) {
    const std::int32_t overlay_right = x + overlay.width + shift;
    const std::int32_t overlay_bottom = y + overlay.height;
    if (x >= base.width || overlay_right <= 0 || y >= base.height || overlay_bottom <= 0) {
        return false;
    }

    const std::int32_t clip_left = x > 0 ? x : 0;
    const std::int32_t clip_right = overlay_right < base.width ? overlay_right : base.width;
    const std::int32_t clip_top = y > 0 ? y : 0;
    const std::int32_t clip_bottom = overlay_bottom < base.height ? overlay_bottom : base.height;
    const std::int32_t aligned_left = clip_left & ~31;
    const std::int32_t aligned_right = (clip_right + 31) & ~31;
    for (std::int32_t row = clip_top; row < clip_bottom; ++row) {
        for (std::int32_t column = aligned_left; column < aligned_right; column += 32) {
            const std::uint32_t mine = shifted_word(overlay, row - y, column - x - shift);
            if ((mine & row_word(base, row, column >> 5)) != 0) {
                return true;
            }
        }
    }

    return false;
}

const CollisionMask* shape_mask(const MatchState& match, const CollisionShape& shape) {
    return shape.landscape ? &match.landscape.mask : &shape.mask;
}

void fault(MatchState& match, std::string_view what) { match.unported.note(what); }

// The crates' layers: in the air and landed.
bool crate_layer(Layer layer) { return layer == Layer::CRATES || layer == Layer::UNKNOWN_12; }

// WORMHEAD's hidden move: an entity of team `team` on `layer` passes through
// another team's entities, and a worm and a crate through each other. Under
// the move and shoot mode a team's shots reach the others: only two teams'
// worms pass through each other.
bool kept_apart(const MatchState& match, std::int32_t team, Layer layer, ObjectId other_id, const EntityBlock& other) {
    const Layer other_layer = other.layer;
    if ((worm_layer(layer) && crate_layer(other_layer)) || (crate_layer(layer) && worm_layer(other_layer))) {
        return true;
    }

    const std::int32_t other_team = owner_team(match, other_id);
    if (team == 0 || other_team == 0 || other_team == team) {
        return false;
    }

    return !hidden_shots(match) || (worm_layer(layer) && worm_layer(other_layer));
}

// Marks every entity on the layers that the entity's shape at (x, y)
// already overlaps; the collision test passes through them. The
// landscape is marked only under the scheme's terrain-overlap rule.
void mark_overlaps(MatchState& match, ObjectId self, Fixed x, Fixed y, std::uint32_t shape, std::uint32_t layers) {
    if (layers == 0) {
        return;
    }

    for (std::uint32_t layer = 0; layer < WORLD_LAYER_COUNT; ++layer) {
        if ((layers & (1u << layer)) == 0) {
            continue;
        }

        const SlotList& list = match.world.layers[layer];
        for (std::size_t index = 0; index < list.size(); ++index) {
            const ObjectId id = list[index];
            EntityBase* const other = entity_of(match, id);
            if (other == nullptr) {
                continue;
            }

            other->broadphase_overlap = false;

            if (id == self || other->block.targetable == 0) {
                continue;
            }

            if (!shapes_overlap(match, shape, x.whole(), y.whole(), other->block.shape, other->block.x.whole(),
                                other->block.y.whole())) {
                continue;
            }

            if (other->block.layer == Layer::LANDSCAPE && !match.settings.terrain_overlap_phasing) {
                continue;
            }

            other->broadphase_overlap = true;
        }
    }
}

// The overlaps are worked out again unless the entity tested last time is
// tested again from where it was.
void refresh_overlaps_of(MatchState& match, ObjectId self, const EntityBlock& block) {
    CollisionCache& cache = match.transient.collision_cache;
    if (cache.entity == self && block.x == cache.x && block.y == cache.y && block.shape == cache.shape &&
        block.collides_with == cache.collides_with) {
        return;
    }

    mark_overlaps(match, self, block.x, block.y, block.shape, block.collides_with);
    cache = {.entity = self, .shape = block.shape, .collides_with = block.collides_with, .x = block.x, .y = block.y};
}

}  // namespace

bool shapes_overlap(const MatchState& match, std::uint32_t a, std::int32_t ax, std::int32_t ay, std::uint32_t b,
                    std::int32_t bx, std::int32_t by) {
    if (a >= SHAPE_COUNT || b >= SHAPE_COUNT || !match.setup.shapes[a] || !match.setup.shapes[b]) {
        return false;
    }

    const CollisionShape& first = match.setup.shapes[a].value();
    const CollisionShape& second = match.setup.shapes[b].value();
    const std::int32_t dx = bx - ax;
    const std::int32_t dy = by - ay;
    if (!first.landscape) {
        const std::int32_t offset_x = second.hot_x - first.hot_x - dx;
        const std::int32_t offset_y = second.hot_y - first.hot_y - dy;
        return overlap_walk(*shape_mask(match, second), first.mask, offset_x & 31, offset_x & ~31, offset_y);
    }

    const std::int32_t offset_x = dx + first.hot_x - second.hot_x;
    const std::int32_t offset_y = dy + first.hot_y - second.hot_y;

    if (!second.landscape) {
        return overlap_walk(*shape_mask(match, first), second.mask, offset_x & 31, offset_x & ~31, offset_y);
    }

    // Two landscape shapes: WA.exe blits one into the other; never reached.
    return false;
}

ObjectId probe_shape(const MatchState& match, std::uint32_t shape, Fixed x, Fixed y, std::uint32_t layers) {
    for (std::uint32_t layer = 0; layer < WORLD_LAYER_COUNT; ++layer) {
        if ((layers & (1u << layer)) == 0) {
            continue;
        }

        const SlotList& list = match.world.layers[layer];
        for (std::size_t index = 0; index < list.size(); ++index) {
            const EntityBase* const other = entity_of(match, list[index]);
            if (other != nullptr && other->block.targetable != 0 &&
                shapes_overlap(match, shape, x.whole(), y.whole(), other->block.shape, other->block.x.whole(),
                               other->block.y.whole())) {
                return list[index];
            }
        }
    }

    return NO_OBJECT;
}

ObjectId find_collision(MatchState& match, ObjectId self, Fixed x, Fixed y, std::uint32_t shape, std::uint32_t layers) {
    EntityBase* const entity = entity_of(match, self);
    if (entity == nullptr) {
        return NO_OBJECT;
    }

    const Settings& settings = match.settings;
    const bool apart = hidden_move(match);
    const std::int32_t own_team = apart ? owner_team(match, self) : 0;
    std::int32_t alliance = -1;
    bool among_worms = false;
    if (settings.friendly_phasing != Phasing::NONE || settings.enemy_phasing != Phasing::NONE) {
        if (const std::int32_t team = owner_team(match, self); team != 0) {
            alliance = alliance_of(match, static_cast<std::uint32_t>(team));
        }

        among_worms = worm_layer(entity->block.layer);
    }

    if (layers == 0) {
        return NO_OBJECT;
    }

    refresh_overlaps_of(match, self, entity->block);

    for (std::uint32_t layer = 0; layer < WORLD_LAYER_COUNT; ++layer) {
        if ((layers & (1u << layer)) == 0) {
            continue;
        }

        const SlotList& list = match.world.layers[layer];
        for (std::size_t index = 0; index < list.size(); ++index) {
            const ObjectId id = list[index];
            const EntityBase* const other = entity_of(match, id);
            if (other == nullptr || id == self || other->block.targetable == 0 || other->broadphase_overlap) {
                continue;
            }

            if (apart && kept_apart(match, own_team, entity->block.layer, id, other->block)) {
                continue;
            }

            if (alliance >= 0) {
                if (const std::int32_t team = owner_team(match, id); team != 0) {
                    const bool allied = alliance_of(match, static_cast<std::uint32_t>(team)) == alliance;
                    const Phasing phasing = allied ? settings.friendly_phasing : settings.enemy_phasing;
                    const Phasing threshold =
                        among_worms && worm_layer(other->block.layer) ? Phasing::WORMS : Phasing::ENTITIES;
                    if (phasing >= threshold) {
                        continue;
                    }
                }
            }

            // The top of the map blocks worms under the scheme's roof rule.
            if (settings.roof_mode != RoofMode::NONE && (settings.roof_without_border || match.setup.has_border) &&
                layer == std::to_underlying(Layer::LANDSCAPE) && is_worm(match, self) &&
                static_cast<std::int32_t>(static_cast<std::uint32_t>(y.raw()) & 0xFFFF0000) < 0x110000) {
                const auto probe_limit = static_cast<std::uint32_t>(x.whole()) + 4u;
                const auto map_limit = static_cast<std::uint32_t>(match.setup.map_width) + 8u;
                if (settings.roof_mode > RoofMode::MAP_WIDTH || probe_limit < map_limit) {
                    return id;
                }
            }

            if (shapes_overlap(match, shape, x.whole(), y.whole(), other->block.shape, other->block.x.whole(),
                               other->block.y.whole())) {
                return id;
            }
        }
    }

    return NO_OBJECT;
}

void refresh_overlaps(MatchState& match, ObjectId self) {
    if (const EntityBase* const entity = entity_of(match, self)) {
        refresh_overlaps_of(match, self, entity->block);
    }
}

ObjectId find_collision_at(MatchState& match, ObjectId self, Fixed x, Fixed y) {
    const EntityBase* const entity = entity_of(match, self);
    if (entity == nullptr) {
        return NO_OBJECT;
    }

    return find_collision(match, self, x, y, entity->block.shape, entity->block.collides_with);
}

bool move_to(MatchState& match, ObjectId self, Fixed x, Fixed y) {
    if (find_collision_at(match, self, x, y) != NO_OBJECT) {
        return false;
    }

    EntityBlock& block = entity_of(match, self)->block;
    const bool was_resting = block.resting > 0;
    block.x = x;
    block.y = y;

    if (was_resting) {
        block.resting = 0;
    }

    return true;
}

bool probe_position(MatchState& match, ObjectId self, Fixed x, Fixed y) {
    EntityBlock& block = entity_of(match, self)->block;

    if (!match.settings.rules().probe_by_collision()) {
        const Fixed saved_x = block.x;
        const Fixed saved_y = block.y;

        if (!move_to(match, self, x, y)) {
            return false;
        }

        move_to(match, self, saved_x, saved_y);
        return true;
    }

    if (find_collision_at(match, self, x, y) != NO_OBJECT) {
        return false;
    }

    block.resting = std::min(block.resting, 0);
    return true;
}

Slide slide_x(MatchState& match, ObjectId self, Fixed dx, Fixed& x, Fixed& y, std::int32_t max_steps) {
    std::int32_t next_x = wrapping_add(x.raw(), dx.raw());

    if (match.settings.rules().slide_saturates()) {
        if (x.raw() < 0) {
            if (dx.raw() < 0 && next_x > 0) {
                next_x = std::numeric_limits<std::int32_t>::min();
            }
        } else if (x.raw() > 0 && dx.raw() > 0 && next_x < 0) {
            next_x = std::numeric_limits<std::int32_t>::max();
        }
    }

    const Fixed new_x = Fixed::from_raw(next_x);
    Fixed new_y = y;
    if (find_collision_at(match, self, new_x, new_y) != NO_OBJECT) {
        if (max_steps <= 0) {
            return Slide::BLOCKED;
        }

        for (std::int32_t steps = 0;;) {
            new_y -= Fixed::from_raw(PIXEL);

            if (find_collision_at(match, self, new_x, new_y) == NO_OBJECT) {
                break;
            }

            if (++steps >= max_steps) {
                return Slide::BLOCKED;
            }
        }

        x = new_x;
        y = new_y;
        return Slide::MOVED;
    }

    if (max_steps > 0) {
        for (std::int32_t steps = 0;
             find_collision_at(match, self, new_x, new_y + Fixed::from_raw(PIXEL)) == NO_OBJECT;) {
            new_y += Fixed::from_raw(PIXEL);

            if (++steps >= max_steps) {
                x = new_x;
                return Slide::FALLING;
            }
        }

        x = new_x;
        y = new_y;
        return Slide::MOVED;
    }

    x = new_x;
    return Slide::FALLING;
}

std::optional<std::int32_t> ground_slope(MatchState& match, ObjectId self, Fixed x, Fixed y, std::int32_t max_steps) {
    EntityBlock& block = entity_of(match, self)->block;
    const std::uint32_t saved_layers = block.collides_with;
    block.collides_with = layer_bit(Layer::LANDSCAPE);

    if (find_collision(match, self, x, y + Fixed::from_raw(PIXEL), block.shape, layer_bit(Layer::LANDSCAPE)) ==
        NO_OBJECT) {
        block.collides_with = saved_layers;
        return std::nullopt;
    }

    std::int32_t samples = 0;
    std::int32_t total = 0;
    Fixed left_x = x;
    Fixed left_y = y;

    for (std::int32_t step = 0; step < 3; ++step) {
        const Fixed before = left_y;

        if (slide_x(match, self, Fixed::from_raw(-PIXEL), left_x, left_y, max_steps) == Slide::BLOCKED) {
            break;
        }

        total = wrapping_add(total, wrapping_sub(before.raw(), left_y.raw()));
        ++samples;
    }

    Fixed right_x = x;
    Fixed right_y = y;

    for (std::int32_t step = 0; step < 3; ++step) {
        const Fixed before = right_y;

        if (slide_x(match, self, Fixed::from_raw(PIXEL), right_x, right_y, max_steps) == Slide::BLOCKED) {
            break;
        }

        total = wrapping_add(total, wrapping_sub(right_y.raw(), before.raw()));
        ++samples;
    }

    entity_of(match, self)->block.collides_with = saved_layers;

    if (samples == 0) {
        return std::nullopt;
    }

    return total / samples;
}

Hit move_along_speed(MatchState& match, ObjectId self, std::int32_t& time_left) {
    EntityBlock& block = entity_of(match, self)->block;
    const auto step_x = static_cast<std::int32_t>((static_cast<std::int64_t>(time_left) * block.speed_x.raw()) >> 16);
    const std::int32_t start_x = block.x.raw();
    const auto step_y = static_cast<std::int32_t>((static_cast<std::int64_t>(time_left) * block.speed_y.raw()) >> 16);
    const Rules rules = match.settings.rules();
    const std::int32_t start_y = block.y.raw();
    // By the rules the move saturates instead of wrapping.
    const auto advance = [&](std::int32_t start, std::int32_t step) {
        const std::int32_t next = wrapping_add(start, step);

        if (!rules.move_saturates()) {
            return next;
        }

        if (start < 0 && step < 0 && next > 0) {
            return std::numeric_limits<std::int32_t>::min();
        }

        if (start <= 0 || step <= 0 || next >= 0) {
            return next;
        }

        return std::numeric_limits<std::int32_t>::max();
    };
    const std::int32_t target_x = advance(start_x, step_x);
    const std::int32_t target_y = advance(start_y, step_y);
    const auto finish = [&] {
        block.x = Fixed::from_raw(target_x);
        block.y = Fixed::from_raw(target_y);
        time_left = 0;
        return Hit{};
    };
    // A drowned barrel, mine or layer-12 entity sinks through everything; a
    // move within one pixel cell needs no test.
    const bool sinks =
        rules.drowned_entities_sink() && block.drowned != 0 &&
        ((rules.drowned_layer_12_sinks() && block.layer == Layer::UNKNOWN_12) || block.shape == 5 || block.shape == 9);
    if (sinks || ((static_cast<std::uint32_t>(start_x ^ target_x) & 0xFFFF0000u) == 0 &&
                  (static_cast<std::uint32_t>(start_y ^ target_y) & 0xFFFF0000u) == 0)) {
        return finish();
    }

    const std::int32_t delta_y = wrapping_sub(target_y, start_y);
    const std::int32_t delta_x = wrapping_sub(target_x, start_x);
    const std::int32_t span_y = wrapping_abs(delta_y);
    const std::int32_t span_x = wrapping_abs(delta_x);
    std::int32_t progress = 0;
    std::int32_t safe_x = start_x;
    std::int32_t safe_y = start_y;
    const auto stop = [&](ObjectId other, HitSide direction, std::int32_t x, std::int32_t y) {
        time_left =
            wrapping_sub(time_left, static_cast<std::int32_t>((static_cast<std::int64_t>(progress) * time_left) >> 16));
        EntityBlock& moved = entity_of(match, self)->block;
        moved.x = Fixed::from_raw(x);
        moved.y = Fixed::from_raw(y);
        return Hit{.other = other, .direction = direction};
    };
    const auto ratio = [&](std::int32_t covered, std::int32_t span) {
        if (const auto value = math::fixed_divide(covered, span)) {
            return *value;
        }

        fault(match, "a division WA.exe faults on (the physics step's progress)");
        return 0;
    };
    const auto test = [&](std::int32_t x, std::int32_t y) {
        return find_collision_at(match, self, Fixed::from_raw(x), Fixed::from_raw(y));
    };

    if (span_x >= span_y) {
        if (start_x == target_x) {
            return finish();
        }

        std::int32_t scan_x = start_x;
        const std::int32_t direction_x = start_x >= target_x ? -PIXEL : PIXEL;
        std::int32_t test_x = target_x;
        ObjectId other = NO_OBJECT;

        for (;;) {
            if (wrapping_abs(wrapping_sub(test_x, scan_x)) >= PIXEL) {
                test_x = static_cast<std::int32_t>(static_cast<std::uint32_t>(wrapping_add(scan_x, direction_x)) &
                                                   0xFFFF0000);
            }

            scan_x = test_x;
            other = test(test_x, safe_y);

            if (other != NO_OBJECT) {
                break;
            }

            safe_x = test_x;
            progress = ratio(wrapping_sub(span_x, wrapping_abs(wrapping_sub(target_x, test_x))), span_x);
            const std::int32_t test_y =
                wrapping_add(start_y, static_cast<std::int32_t>((static_cast<std::int64_t>(progress) * delta_y) >> 16));
            if ((static_cast<std::uint32_t>(safe_y ^ test_y) & 0xFFFF0000u) != 0) {
                if (const ObjectId below = test(test_x, test_y); below != NO_OBJECT) {
                    if (target_y >= start_y) {
                        return stop(below, HitSide::DOWN, test_x, safe_y | 0xFFFF);
                    }

                    return stop(below, HitSide::UP, test_x,
                                static_cast<std::int32_t>(static_cast<std::uint32_t>(safe_y) & 0xFFFF0000));
                }
            }

            const bool reached = test_x == target_x;
            test_x = target_x;
            safe_y = test_y;

            if (reached) {
                return finish();
            }
        }

        if (direction_x >= 0) {
            return stop(other, HitSide::RIGHT, safe_x | 0xFFFF, safe_y);
        }

        return stop(other, HitSide::LEFT, static_cast<std::int32_t>(static_cast<std::uint32_t>(safe_x) & 0xFFFF0000),
                    safe_y);
    }

    std::int32_t scan_y = start_y;
    const std::int32_t direction_y = start_y < target_y ? PIXEL : -PIXEL;
    std::int32_t test_y = 0;
    ObjectId other = NO_OBJECT;

    for (;;) {
        test_y = target_y;

        if (wrapping_abs(wrapping_sub(target_y, scan_y)) < PIXEL) {
            scan_y = target_y;
        } else {
            test_y =
                static_cast<std::int32_t>(static_cast<std::uint32_t>(wrapping_add(scan_y, direction_y)) & 0xFFFF0000);
            scan_y = test_y;
        }

        if (const ObjectId hit = test(safe_x, test_y); hit != NO_OBJECT) {
            if (direction_y >= 0) {
                return stop(hit, HitSide::DOWN, safe_x, safe_y | 0xFFFF);
            }

            return stop(hit, HitSide::UP, safe_x,
                        static_cast<std::int32_t>(static_cast<std::uint32_t>(safe_y) & 0xFFFF0000));
        }

        safe_y = test_y;
        progress = ratio(wrapping_sub(span_y, wrapping_abs(wrapping_sub(target_y, test_y))), span_y);
        const std::int32_t test_x =
            wrapping_add(start_x, static_cast<std::int32_t>((static_cast<std::int64_t>(progress) * delta_x) >> 16));
        if ((static_cast<std::uint32_t>(safe_x ^ test_x) & 0xFFFF0000u) != 0) {
            other = test(test_x, test_y);

            if (other != NO_OBJECT) {
                break;
            }
        }

        safe_x = test_x;

        if (test_y == target_y) {
            return finish();
        }
    }

    if (target_x >= start_x) {
        return stop(other, HitSide::RIGHT, safe_x | 0xFFFF, test_y);
    }

    return stop(other, HitSide::LEFT, static_cast<std::int32_t>(static_cast<std::uint32_t>(safe_x) & 0xFFFF0000),
                test_y);
}

void change_layer(MatchState& match, ObjectId self, Layer to) {
    EntityBlock& block = entity_of(match, self)->block;
    if (block.layer == to) {
        return;
    }

    const auto from = std::to_underlying(block.layer);
    const auto layer = std::to_underlying(to);
    if (from >= WORLD_LAYER_COUNT || layer >= WORLD_LAYER_COUNT) {
        fault(match, "an entity layer out of range");
        return;
    }

    match.transient.collision_cache.entity = NO_OBJECT;
    match.world.layers[from].empty_slot(self);
    match.world.entities.empty_slot(self);
    block.layer = to;
    match.world.entities.append(self);
    match.world.layers[layer].append(self);
}

}  // namespace wh::sim
