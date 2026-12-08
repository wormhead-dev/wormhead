// SPDX-License-Identifier: GPL-3.0-or-later
// The drop point's sampler, for the landscape's spawn pick's box and
// the worm's respawn pick's. WA.exe works on two one-bit pictures, the second
// the first turned on its side, and rewrites the second in place; the passes
// below keep its byte walks, since a pick's run of free rows is read from
// what earlier passes left there. Below logic version 56 the passes step the
// pictures' rows by their widths' whole bytes rather than by the rows' real
// strides.
#include <objects/drop_point.hh>

#include <match/draws.hh>
#include <world/collision.hh>
#include <world/entities.hh>

#include <wh/math/wrapping.hh>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace wh::sim {

namespace {

using math::Fixed;

// How far to each side of an entity the air above the ground is ruled out.
constexpr std::int32_t REACH = 64;

// A worm put above a map without a border waits seven pixels above it, by
// the rules.
constexpr std::int32_t FIXED_WAIT_Y = -0x70000;
// By the rules the worm's respawn pick puts a bordered map's worm a pixel
// above the lowest place one may be put; before it, 64 pixels below, with
// the error shown.
constexpr std::int32_t BELOW_LOWEST = 64;

// The draw a place is picked with.
std::uint32_t draw(MatchState& match, DropRandom random) {
    if (random == DropRandom::PLACEMENT) {
        return match.transient.placement_random.next();
    }

    return draw_match_random(match);
}

// The layers drawn into the picture: the standing worms, the crates and
// layer 12; the floating worms by the rules, and the swinging worms
// when the scheme's control rules are 2 or more.
std::uint32_t drawn_layers(const MatchState& match) {
    std::uint32_t layers = 0x1804;

    if (match.settings.rules().drop_points_see_floating_worms()) {
        layers |= 0x40;
    }

    if (match.settings.control_rules >= 2) {
        layers |= 0x20;
    }

    return layers;
}

// A one-bit picture as the picture keeps it: rows of whole
// dwords, pixels from bit 0 of each byte.
struct Picture {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::size_t stride = 0;
    std::vector<std::uint8_t> bytes;

    Picture(std::int32_t picture_width, std::int32_t picture_height)
        : width(picture_width)
        , height(picture_height)
        , stride((((static_cast<std::size_t>(picture_width) + 7) / 8) + 3) & ~std::size_t{3})
        ,
        // A dword read past the last row stays inside.
        bytes((stride * static_cast<std::size_t>(picture_height)) + 32, 0) {}

    [[nodiscard]] std::size_t row(std::int32_t y) const { return static_cast<std::size_t>(y) * stride; }

    [[nodiscard]] std::uint32_t dword_at(std::size_t offset) const {
        return static_cast<std::uint32_t>(bytes[offset]) | (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
               (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
               (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
    }

    void set(std::int32_t x, std::int32_t y) {
        bytes[row(y) + static_cast<std::size_t>(x >> 3)] |= static_cast<std::uint8_t>(1U << (x & 7));
    }
};

bool mask_bit(const CollisionMask& mask, std::int32_t x, std::int32_t y) {
    const std::size_t at = (static_cast<std::size_t>(y) * mask.stride) + static_cast<std::size_t>(x >> 3);
    return ((mask.rows[at] >> (x & 7)) & 1U) != 0;
}

// The mask blit into the picture, clipped to it: the shape's set pixels
// are set.
void stamp(Picture& picture, const CollisionShape& shape, std::int32_t x, std::int32_t y) {
    const std::int32_t left = x - shape.hot_x;
    const std::int32_t top = y - shape.hot_y;

    for (std::int32_t row = 0; row < shape.mask.height; ++row) {
        const std::int32_t to_y = top + row;
        if (to_y < 0 || to_y >= picture.height) {
            continue;
        }

        for (std::int32_t column = 0; column < shape.mask.width; ++column) {
            const std::int32_t to_x = left + column;
            if (to_x >= 0 && to_x < picture.width && mask_bit(shape.mask, column, row)) {
                picture.set(to_x, to_y);
            }
        }
    }
}

// The landscape's mask and the solid entities.
Picture draw_solids(const MatchState& match, std::int32_t width, std::int32_t height) {
    Picture picture(width, height);
    const CollisionMask& mask = match.landscape.mask;

    // The mask is the map's size, or larger (checked by find_drop_point).
    for (std::int32_t y = 0; y < height; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            if (mask_bit(mask, x, y)) {
                picture.set(x, y);
            }
        }
    }

    const std::uint32_t layers = drawn_layers(match);

    for (std::uint32_t layer = 0; layer < WORLD_LAYER_COUNT; ++layer) {
        if ((layers & (1U << layer)) == 0) {
            continue;
        }

        const SlotList& list = match.world.layers[layer];
        for (std::size_t index = 0; index < list.size(); ++index) {
            const EntityBase* const entity = entity_of(match, list[index]);
            if (entity == nullptr || entity->block.targetable == 0) {
                continue;
            }

            const std::uint32_t shape = entity->block.shape;
            if (shape >= SHAPE_COUNT || !match.setup.shapes[shape]) {
                continue;
            }

            // The words of the pixel position, as 16-bit values.
            stamp(picture, match.setup.shapes[shape].value(), static_cast<std::int16_t>(entity->block.x.whole()),
                  static_cast<std::int16_t>(entity->block.y.whole()));
        }
    }

    return picture;
}

// The picture on its side, a row per x, its bit y set when the box's top
// row at (x, y) meets something. Rows from `rows` down stay clear. Unless
// `by_strides`, the solids' rows are read `width / 8` bytes apart and the
// turned picture's `height / 8`.
Picture turn(const Picture& solids, std::int32_t rows, std::int32_t box_width, bool by_strides) {
    Picture turned(solids.height, solids.width);
    std::size_t solid_stride = solids.stride;

    if (!by_strides) {
        solid_stride = static_cast<std::size_t>(solids.width / 8);
        turned.stride = static_cast<std::size_t>(solids.height / 8);
    }

    const std::uint32_t box_row = (1U << box_width) - 1;

    for (std::int32_t y = 0; y < rows; ++y) {
        for (std::int32_t x = 0; x <= solids.width - box_width; ++x) {
            const std::uint32_t pixels =
                solids.dword_at((static_cast<std::size_t>(y) * solid_stride) + static_cast<std::size_t>(x >> 3));
            if ((pixels & (box_row << (x & 7))) != 0) {
                turned.set(y, x);
            }
        }
    }

    return turned;
}

class Sampler {
public:
    Sampler(MatchState& match, std::int32_t width, std::int32_t rows, const DropBox& box, DropRandom random)
        : match_(match)
        , random_(random)
        , box_(box)
        , width_(width)
        , last_(rows - box.height)
        , places_(turn(draw_solids(match, width, match.setup.map_height), rows, box.width,
                       match.settings.rules().drop_points_by_strides())) {}

    // Each place the whole box is clear becomes a set bit, in place; then
    // a column clear down to the last row loses that run.
    void mark_free() {
        const std::uint32_t box_column = (1U << box_.height) - 1;

        for (std::int32_t x = 0; x <= width_ - box_.width; ++x) {
            const std::size_t row = places_.row(x);

            for (std::int32_t y = 0; y <= last_; ++y) {
                const std::size_t at = row + static_cast<std::size_t>(y >> 3);
                const std::uint32_t window = box_column << (y & 7);
                // The bits shifted past the dword, against the fifth byte.
                const std::uint32_t spilled = (y & 7) + box_.height <= 32 ? 0 : box_column >> (32 - (y & 7));
                const auto bit = static_cast<std::uint8_t>(1U << (y & 7));
                if ((window & places_.dword_at(at)) != 0 || (spilled & places_.bytes[at + 4]) != 0) {
                    places_.bytes[at] &= static_cast<std::uint8_t>(~bit);
                } else {
                    places_.bytes[at] |= bit;
                    ++count_;
                }
            }

            drop_bottom_run(row);
        }
    }

    void drop_bottom_run(std::size_t row) {
        const std::int32_t y = last_;
        std::size_t at = row + static_cast<std::size_t>(y >> 3);
        if ((places_.bytes[at] & (1U << (y & 7))) == 0) {
            return;
        }

        count_ += static_cast<std::uint32_t>(~y & 7);
        places_.bytes[at] |= static_cast<std::uint8_t>(0xFFU << (y & 7));

        if (places_.bytes[at] == 0xFF) {
            do {
                if (at <= row) {
                    break;
                }

                places_.bytes[at--] = 0;
                count_ -= 8;
            } while (places_.bytes[at] == 0xFF);
        }

        std::uint32_t bit = 0x80;

        if ((places_.bytes[at] & 0x80) != 0) {
            do {
                places_.bytes[at] &= static_cast<std::uint8_t>(~bit);
                bit >>= 1;
                --count_;
            } while ((bit & places_.bytes[at]) != 0);
        }
    }

    // Around each worm and some other entities, the run of air the
    // entity would stand on, within 64 pixels each side (a diamond), is
    // no place.
    void clear_around_entities() {
        const bool diamond = match_.settings.rules().drop_points_clear_diamonds();
        const SlotList& entities = match_.world.entities;
        for (std::size_t index = 0; index < entities.size(); ++index) {
            const EntityBase* const entity = entity_of(match_, entities[index]);
            if (entity != nullptr && clears_around(entity->block.layer, diamond)) {
                clear_around(entity->block, diamond);
            }
        }
    }

    std::optional<DropPoint> pick(bool from_top) {
        if (count_ == 0) {
            return std::nullopt;
        }

        std::uint32_t remaining = draw(match_, random_) % count_;

        // The count is the number of places, so the walk ends on one.
        for (std::int32_t x = 0;; ++x) {
            assert(x <= width_ - box_.width);
            const std::size_t row = places_.row(x);

            for (std::int32_t y = 0; y <= last_; ++y) {
                const std::size_t at = row + static_cast<std::size_t>(y >> 3);
                if ((places_.bytes[at] & (1U << (y & 7))) == 0) {
                    continue;
                }

                if (static_cast<std::int32_t>(--remaining) < 0) {
                    return DropPoint{.x = Fixed::from_int(box_.point_x + x),
                                     .y = Fixed::from_int(box_.point_y +
                                                          (from_top ? top_of_run(row, at, y) : bottom_of_run(at, y)))};
                }
            }
        }
    }

private:
    [[nodiscard]] static bool clears_around(Layer layer, bool diamond) {
        switch (layer) {
        case Layer::STANDING_WORMS:
        case Layer::MINES:
        case Layer::CRATES:
        case Layer::UNKNOWN_12:
        case Layer::OIL_DRUMS:
            return true;
        case Layer::SWINGING_WORMS:
        case Layer::FLOATING_WORMS:
            return diamond;
        default:
            return false;
        }
    }

    void clear_around(const EntityBlock& block, bool diamond) {
        const std::int32_t entity_y = block.y.whole();
        std::int32_t x = static_cast<std::int16_t>(block.x.whole()) - box_.point_x - REACH;
        for (std::int32_t step = 2 * REACH; step >= 0; --step, ++x) {
            if (x < 0 || x > width_ - box_.width) {
                continue;
            }

            const std::int32_t half = diamond ? REACH - (step - REACH < 0 ? REACH - step : step - REACH) : REACH;
            clear_column(places_.row(x), entity_y - box_.point_y + half + 1, (2 * half) + 1);
        }
    }

    // From row `y` up: the first place whose row below is no place, then
    // its run up, and every place within `span` rows.
    void clear_column(std::size_t row, std::int32_t y, std::int32_t span) {
        bool below = true;

        for (;; --y) {
            if (y >= 0 && y < last_) {
                const bool here = place(row, y);
                if (!below && here) {
                    break;
                }

                below = here;
            }

            if (--span < 0) {
                return;
            }
        }

        // From below the last row up: WA.exe's test against it always
        // passes here.
        for (; y >= 0; --y, --span) {
            if (place(row, y)) {
                places_.bytes[row + static_cast<std::size_t>(y >> 3)] &= static_cast<std::uint8_t>(~(1U << (y & 7)));
                --count_;
            } else if (span < 0) {
                return;
            }
        }
    }

    [[nodiscard]] bool place(std::size_t row, std::int32_t y) const {
        return (places_.bytes[row + static_cast<std::size_t>(y >> 3)] & (1U << (y & 7))) != 0;
    }

    // The run's top, over the map without a border.
    std::int32_t top_of_run(std::size_t row, std::size_t at, std::int32_t y) {
        std::int32_t last = y | 7;
        for (places_.bytes[at] |= static_cast<std::uint8_t>(0xFFU << (y & 7)); places_.bytes[at] == 0xFF; last -= 8) {
            if (at <= row) {
                break;
            }

            --at;
        }

        std::int32_t top = last + 1;
        std::uint32_t bit = 0x80;

        if ((places_.bytes[at] & 0x80) != 0) {
            do {
                bit >>= 1;
                --top;
            } while ((places_.bytes[at] & bit) != 0);
        }

        if (top == 0 && !match_.setup.has_border) {
            top = -256;
        }

        return top;
    }

    // The run's bottom.
    std::int32_t bottom_of_run(std::size_t at, std::int32_t y) {
        // A run left over ends above the last row, on a cleared bit, so the
        // walk never meets the row's end.
        std::int32_t first = y & ~7;
        for (places_.bytes[at] |= static_cast<std::uint8_t>(0xFFU >> (~y & 7)); places_.bytes[at] == 0xFF; first += 8) {
            ++at;
        }

        std::int32_t bottom = first - 1;
        std::uint32_t bit = 1;

        if ((places_.bytes[at] & 1) != 0) {
            do {
                bit = (bit << 1) & 0xFF;
                ++bottom;
            } while ((places_.bytes[at] & bit) != 0);
        }

        return bottom;
    }

    MatchState& match_;
    DropRandom random_;
    DropBox box_;
    std::int32_t width_;
    std::int32_t last_;
    Picture places_;
    std::uint32_t count_ = 0;
};

// 16.16 from a pixel count, wrapping as WA.exe's shift does.
std::int32_t raw_of(std::int32_t pixels) { return Fixed::from_int(pixels).raw(); }

// The least Manhattan distance from (x, y) to an entity of the world in
// `layers`, or none.
std::optional<std::int32_t> nearest_entity(const MatchState& match, std::int32_t x, std::int32_t y,
                                           std::uint32_t layers) {
    std::optional<std::int32_t> nearest;
    const SlotList& entities = match.world.entities;
    for (std::size_t index = 0; index < entities.size(); ++index) {
        const EntityBase* const entity = entity_of(match, entities[index]);
        if (entity == nullptr || ((1U << (std::to_underlying(entity->block.layer) & 31U)) & layers) == 0) {
            continue;
        }

        const std::int32_t distance =
            math::wrapping_add(math::wrapping_abs(math::wrapping_sub(y, entity->block.y.raw())),
                               math::wrapping_abs(math::wrapping_sub(x, entity->block.x.raw())));
        if (!nearest || distance < *nearest) {
            nearest = distance;
        }
    }

    return nearest;
}

// The landscape's spawn pick below logic version -1: up to 75 tries of a point
// from the match's generator, 32 pixels or more in from the map's left and
// less than 32 from its right, in the top 1920 rows of a bordered map or
// the top 480 of one without. The drop wants shape 5 to fit there in layers 0x1806
// and to come to rest, falling 8 pixels at a time, before 64 pixels above
// the water: the place is where it rests (or, `from_top`, the top of the
// free column above the point, at most 256 pixels above the map).
// `clear_of_worms` wants no entity in layers 0x21C04 within 64 pixels of
// where it rests, and that must be above the water less 32 pixels and below
// the map's top.
std::optional<DropPoint> oldest_drop_point(MatchState& match, bool from_top, bool clear_of_worms) {
    constexpr std::int32_t TRIES = 75;
    constexpr std::uint32_t PROBE = 5;
    constexpr std::uint32_t PROBE_LAYERS = 0x1806;
    constexpr std::uint32_t NEAR_LAYERS = 0x21C04;
    constexpr std::int32_t STEP = 0x80000;     // 8 pixels
    constexpr std::int32_t HIGHEST = -0x1000000;  // 256 pixels above the map
    constexpr std::int32_t NEAREST_ALLOWED = 0x400000;  // 64 pixels
    const auto across = static_cast<std::uint32_t>(math::wrapping_sub(match.setup.map_width, 64));
    const std::uint32_t down = match.setup.has_border ? 1920 : 480;
    const std::int32_t water = match.data.frame.water_level;
    const auto taken = [&](std::int32_t x, std::int32_t y) {
        return probe_shape(match, PROBE, Fixed::from_raw(x), Fixed::from_raw(y), PROBE_LAYERS) != NO_OBJECT;
    };

    for (std::int32_t attempt = 0; attempt < TRIES; ++attempt) {
        const std::uint32_t draw_x = draw_match_random(match) & 0xFFFFU;

        if (across == 0) {
            match.unported.note("a division WA.exe faults on (an old drop point's map width)");
            return std::nullopt;
        }

        const std::int32_t x = raw_of(static_cast<std::int32_t>((draw_x % across) + 32));
        const std::int32_t y = raw_of(static_cast<std::int32_t>((draw_match_random(match) & 0xFFFFU) % down));
        if (taken(x, y)) {
            continue;
        }

        std::int32_t rest = y;
        bool stopped = taken(x, math::wrapping_add(rest, STEP));
        while (!stopped && rest < raw_of(math::wrapping_sub(water, 64))) {
            rest = math::wrapping_add(rest, STEP);
            stopped = taken(x, math::wrapping_add(rest, STEP));
        }

        if (!stopped) {
            continue;
        }

        std::int32_t place = rest;

        if (from_top) {
            place = y;

            while (!taken(x, math::wrapping_sub(place, STEP)) && place > HIGHEST) {
                place = math::wrapping_sub(place, STEP);
            }
        }

        if (clear_of_worms) {
            const std::optional<std::int32_t> nearest = nearest_entity(match, x, rest, NEAR_LAYERS);
            if (nearest && *nearest < NEAREST_ALLOWED) {
                continue;
            }
        }

        if (rest < raw_of(math::wrapping_sub(water, 32)) && rest > 0) {
            return DropPoint{.x = Fixed::from_raw(x), .y = Fixed::from_raw(place)};
        }
    }

    return std::nullopt;
}

}  // namespace

std::optional<DropPoint> find_drop_point(MatchState& match, bool from_top, bool clear_of_worms, const DropBox& box,
                                         DropRandom random) {
    const std::int32_t width = match.setup.map_width;
    // The rows above the water.
    const std::int32_t rows = match.data.frame.water_level;

    // By the rules the landscape's spawn pick (a crate's box) may try places of
    // its own instead; the worm's respawn pick samples whatever the version.
    if (!match.settings.rules().crate_drop_points_sampled() && box == CRATE_BOX) {
        return oldest_drop_point(match, from_top, clear_of_worms);
    }

    if (rows - box.height < 0 || rows > match.setup.map_height || width < box.width ||
        match.landscape.mask.width != width || match.landscape.mask.height < match.setup.map_height) {
        match.unported.note("a drop point on an unusual map");
        return std::nullopt;
    }

    Sampler sampler(match, width, rows, box, random);
    sampler.mark_free();

    if (clear_of_worms) {
        sampler.clear_around_entities();
    }

    return sampler.pick(from_top);
}

std::optional<DropPoint> fallback_drop_point(MatchState& match, DropRandom random) {
    const std::int32_t width = match.setup.map_width;
    const auto width_raw = Fixed::from_int(width).raw();

    if (match.setup.has_border) {
        return DropPoint{.x = Fixed::from_raw(width_raw / 2),
                         .y = Fixed::from_int(math::wrapping_add(match.data.frame.lowest_spawn_y, BELOW_LOWEST))};
    }

    if (width == 0) {
        match.unported.note("a division WA.exe faults on (a map of no width)");
        return std::nullopt;
    }

    const auto across = (draw(match, random) & 0xFFFFU) % static_cast<std::uint32_t>(width);
    return DropPoint{.x = Fixed::from_int(static_cast<std::int32_t>(across)),
                     .y = Fixed::from_raw(match.settings.rules().fallback_waits_above_map()
                                              ? FIXED_WAIT_Y
                                              : math::wrapping_mul(-Fixed::ONE_RAW, match.setup.map_height) / 4)};
}

std::optional<DropPoint> pick_worm_respawn_position(MatchState& match, DropRandom random) {
    if (auto point = find_drop_point(match, false, true, WORM_BOX, random)) {
        return point;
    }

    if (auto point = find_drop_point(match, false, false, WORM_BOX, random)) {
        return point;
    }

    if (!match.setup.has_border) {
        return fallback_drop_point(match, random);
    }

    if (match.settings.rules().respawn_above_lowest()) {
        const auto width_raw = Fixed::from_int(match.setup.map_width).raw();
        const auto lowest_raw = Fixed::from_int(match.data.frame.lowest_spawn_y).raw();
        return DropPoint{.x = Fixed::from_raw(width_raw / 2),
                         .y = Fixed::from_raw(math::wrapping_sub(lowest_raw, Fixed::ONE_RAW))};
    }

    // The error's text (string 1820) is the front end's.
    match.data.random.game_state = GameState::FAULT;
    return fallback_drop_point(match, random);
}

}  // namespace wh::sim
