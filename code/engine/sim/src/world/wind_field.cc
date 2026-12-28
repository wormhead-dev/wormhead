// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/wind_field.hh>

#include <teams/team_effects.hh>
#include <world/collision.hh>
#include <world/entities.hh>

#include <wh/math/wide_float.hh>
#include <wh/math/wind_division.hh>
#include <wh/math/wrapping.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;

constexpr std::int64_t ONE = 0x10000;

std::int64_t wrapping_mul64(std::int64_t a, std::int64_t b) {
    return std::bit_cast<std::int64_t>(std::bit_cast<std::uint64_t>(a) * std::bit_cast<std::uint64_t>(b));
}

std::int64_t wrapping_add64(std::int64_t a, std::int64_t b) {
    return std::bit_cast<std::int64_t>(std::bit_cast<std::uint64_t>(a) + std::bit_cast<std::uint64_t>(b));
}

// A 16.16 product, divided toward zero and kept to its low word.
std::int32_t scaled(std::int32_t value, std::int32_t scale) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(value) * scale) / ONE);
}

// The field's gravity less a quarter of it, the quarter rounded as WA.exe
// rounds it, in wrapping 32-bit steps, times the world's gravity.
std::int64_t plain_gravity(const MatchState& match) {
    const auto gravity = static_cast<std::uint32_t>(match.settings.field_gravity);
    const std::uint32_t sign = gravity >> 31;
    const std::int32_t quarter = std::bit_cast<std::int32_t>(gravity + (sign * 3U) - 2U) >> 2;
    const auto adjusted = std::bit_cast<std::int32_t>(gravity + sign - std::bit_cast<std::uint32_t>(quarter) - 1U);
    return static_cast<std::int64_t>(felt_gravity(match)) * adjusted;
}

// The entity's offset from the map's centre, in subpixels: the centre wraps
// as a 32-bit 16.16 value, the difference is taken on 64 bits.
std::int64_t centre_offset(std::int32_t extent, Fixed position) {
    const auto centre = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(extent / 2) << 16);
    return static_cast<std::int64_t>(centre) - position.raw();
}

// Rounded to single precision and back, as WA.exe keeps it.
double as_float(double value) { return static_cast<double>(static_cast<float>(value)); }

// A quotient converted to an integer, kept as a float first when the scheme
// emulates the pixel bug (SettingsBlock::pixel_bug).
std::int64_t converted(const MatchState& match, double quotient) {
    return math::wide_truncate(match.settings.pixel_bug ? as_float(quotient) : quotient);
}

FieldPull plain_pull(const MatchState& match, const EntityBlock& block, bool full_precision) {
    const std::int64_t linear = plain_gravity(match);
    return FieldPull{
        .x = scaled(match.world.water.wind, block.wind_scale.raw()),
        .y = full_precision ? math::wind_divide(math::wind_product(linear, block.gravity_scale.raw()))
                            : math::wind_divide(linear),
        .kind = match.settings.wind_delivery != WindDelivery::NONE ? FieldPullKind::PLAIN : FieldPullKind::NONE,
    };
}

FieldPull radial_pull(MatchState& match, const EntityBlock& block) {
    const Settings& settings = match.settings;
    const std::int64_t dx = centre_offset(match.setup.map_width, block.x);
    const std::int64_t dy = centre_offset(match.setup.map_height, block.y);
    // Past 2^31.5 subpixels the squares' sum wraps negative, and its square
    // root is a NaN: the field then has no centre, every quotient converts to
    // the least int64, and the caller lets the entity go.
    const double root = math::wide_sqrt(wrapping_add64(wrapping_mul64(dy, dy), wrapping_mul64(dx, dx)))
                            .value_or(-std::numeric_limits<double>::quiet_NaN());
    // Outside emulation bucket 10 the distance is kept as a float.
    const double distance = settings.emulation_bucket != 10 ? as_float(root) : root;

    // A NaN compares as no centre either.
    if (distance == 0.0) {
        return FieldPull{.kind = settings.centre_pushes ? FieldPullKind::PUSHES : FieldPullKind::PULLS,
                         .pulled = false};
    }

    const std::int64_t gravity = static_cast<std::int64_t>(felt_gravity(match)) * settings.field_gravity;
    const std::int64_t pull = settings.wind_delivery == WindDelivery::RADIAL_BY_DISTANCE
                                  ? converted(match, math::wide_divide(gravity, distance))
                                  : gravity / ONE;
    // The wind's push across is a 32-bit product.
    const std::int32_t wind = math::wrapping_mul(match.world.water.wind, block.wind_scale.raw());
    const std::int64_t across = converted(match, math::wide_divide(wrapping_mul64(pull, dx), distance));
    const std::int64_t down = converted(match, math::wide_divide(wrapping_mul64(pull, dy), distance));
    const std::int32_t scale = block.gravity_scale.raw();
    return FieldPull{
        .x = static_cast<std::int32_t>(wrapping_add64(wrapping_mul64(scale, across), wind) / ONE),
        .y = static_cast<std::int32_t>(wrapping_mul64(scale, down) / ONE),
        .distance = static_cast<float>(distance),
        .kind = settings.field_gravity <= 0 ? FieldPullKind::PUSHES : FieldPullKind::PULLS,
    };
}

// The field lets go of the entity. It no longer hits the landscape, the
// worms out of the water or any object, feels no wind or gravity, and
// falls at 60 pixels a frame.
void release(MatchState& match, ObjectId id, EntityBlock& block) {
    constexpr std::uint32_t KEPT_LAYERS = 0xBFFC4081U;
    block.collides_with &= KEPT_LAYERS;
    block.gravity_scale = {};
    block.wind_scale = {};
    block.speed_scale = Fixed::from_raw(Fixed::ONE_RAW);
    block.speed_x = {};
    block.speed_y = Fixed::from_int(60);

    if (is_worm(match, id)) {
        block.projectile_physics = 0;
    }
}

// The speed kept on a hit along the other axis, damped to nothing below the
// world's least.
Fixed rubbed(const MatchState& match, Fixed speed, Fixed friction) {
    const std::int32_t kept = scaled(speed.raw(), friction.raw());
    return Fixed::from_raw(wrapping_abs(kept) < match.world.settling.damp_below.raw() ? 0 : kept);
}

// The radial field's forces.
void feel_radial_field(MatchState& match, ObjectId id, EntityBase& entity) {
    EntityBlock& block = entity.block;
    if ((block.collides_with & layer_bit(Layer::LANDSCAPE)) == 0) {
        release(match, id, block);
        return;
    }

    const Settings& settings = match.settings;

    if (is_worm(match, id)) {
        block.bounce_x = Fixed::from_raw(settings.bounce);
        block.bounce_y = Fixed::from_raw(settings.bounce);
    }

    // Both bounces take the lesser.
    if (block.bounce_x < block.bounce_y) {
        block.bounce_y = block.bounce_x;
    } else {
        block.bounce_x = block.bounce_y;
    }

    const FieldPull pull = field_pull(match, block, true);
    // Pulled in, the resting kinds and worms keep at most 0xFF7C of their
    // speed.
    constexpr std::array HELD{KindTag::GRAVESTONE, KindTag::OIL_DRUM, KindTag::MINE, KindTag::CRATE, KindTag::WORM};
    const std::optional<KindTag> tag = kind_tag_of(match, id);
    constexpr std::int32_t HELD_SCALE = 0xFF7C;

    if (pull.kind == FieldPullKind::PULLS && tag && std::ranges::contains(HELD, *tag) &&
        block.speed_scale.raw() < HELD_SCALE) {
        block.speed_scale = Fixed::from_raw(HELD_SCALE);
    }

    if (settings.field_gravity < 0) {
        // A pushing field lets go beyond its reach: half the map's diagonal in
        // pixels (from emulation bucket 10 the diagonal over the square root of
        // two), plus 1000 pixels in subpixels.
        const bool high_mode = settings.emulation_bucket >= 10;
        const auto width = static_cast<std::uint64_t>(static_cast<std::uint32_t>(match.setup.map_width));
        const auto height = static_cast<std::uint64_t>(static_cast<std::uint32_t>(match.setup.map_height));
        const auto squared = std::bit_cast<std::int64_t>((width * width) + (height * height));
        const double diagonal = std::sqrt(math::wide_divide(squared, high_mode ? 2.0 : 1.0));
        const std::int64_t reach = (math::wide_truncate(diagonal) / (high_mode ? 1 : 2)) + 0x3E80000;
        if (static_cast<double>(reach) <= static_cast<double>(pull.distance)) {
            release(match, id, block);
            return;
        }
    }

    // Within 15 pixels of the centre, where the pull has no direction, too.
    if (math::wide_truncate(static_cast<double>(pull.distance)) < 0xF0000) {
        release(match, id, block);
        return;
    }

    const ObjectId below = find_collision_at(match, id, block.x, block.y + Fixed::from_int(pull.y > 0 ? 1 : -1));
    const ObjectId beside = find_collision_at(match, id, block.x + Fixed::from_int(pull.x > 0 ? 1 : -1), block.y);
    if (below == NO_OBJECT) {
        block.speed_y += Fixed::from_raw(pull.y);
    }

    if (beside == NO_OBJECT) {
        block.speed_x += Fixed::from_raw(pull.x);
    }

    if (below != NO_OBJECT && block.speed_y.raw() == 0) {
        block.speed_x = rubbed(match, block.speed_x, block.friction);
    }

    if (beside != NO_OBJECT && block.speed_x.raw() == 0) {
        block.speed_y = rubbed(match, block.speed_y, block.friction);
    }

    block.speed_x = Fixed::from_raw(scaled(block.speed_x.raw(), block.speed_scale.raw()));
    block.speed_y = Fixed::from_raw(scaled(block.speed_y.raw(), block.speed_scale.raw()));

    if (below == NO_OBJECT && beside == NO_OBJECT) {
        block.accelerated = 1;
    }
}

// Without a pull the entity only slows, and stops when slow enough. Below
// emulation bucket 10 each speed is divided as it is scaled; in mode 10 each is
// the 32-bit product's high half, unsigned; above it the test takes the products
// shifted down.
void slow_down(MatchState& match, EntityBlock& block) {
    const std::int32_t scale = block.speed_scale.raw();

    if (match.settings.emulation_bucket == 10) {
        const auto unsigned_scale = static_cast<std::uint32_t>(scale);
        const std::uint32_t slowed_y = (static_cast<std::uint32_t>(block.speed_y.raw()) * unsigned_scale) >> 16;
        const std::uint32_t slowed_x = (static_cast<std::uint32_t>(block.speed_x.raw()) * unsigned_scale) >> 16;
        block.speed_y = Fixed::from_raw(static_cast<std::int32_t>(slowed_y));
        block.speed_x = Fixed::from_raw(static_cast<std::int32_t>(slowed_x));

        // Both are below 2^16, so their sum is its own absolute value.
        if (static_cast<std::int32_t>(slowed_x + slowed_y) < match.world.settling.settle_below.raw()) {
            block.speed_x = {};
            block.speed_y = {};
            return;
        }

        block.accelerated = 1;
        return;
    }

    const std::int64_t product_x = static_cast<std::int64_t>(block.speed_x.raw()) * scale;
    const std::int64_t product_y = static_cast<std::int64_t>(block.speed_y.raw()) * scale;
    const bool divided = match.settings.emulation_bucket < 10;
    if (divided) {
        block.speed_x = Fixed::from_raw(static_cast<std::int32_t>(product_x / ONE));
        block.speed_y = Fixed::from_raw(static_cast<std::int32_t>(product_y / ONE));
    }

    const std::int32_t weighed_x = divided ? block.speed_x.raw() : static_cast<std::int32_t>(product_x >> 16);
    const std::int32_t weighed_y = divided ? block.speed_y.raw() : static_cast<std::int32_t>(product_y >> 16);
    if (wrapping_add(wrapping_abs(weighed_y), wrapping_abs(weighed_x)) < match.world.settling.settle_below.raw()) {
        block.speed_x = {};
        block.speed_y = {};
        return;
    }

    block.speed_x = Fixed::from_raw(static_cast<std::int32_t>(product_x / ONE));
    block.speed_y = Fixed::from_raw(static_cast<std::int32_t>(product_y / ONE));
    block.accelerated = 1;
}

}  // namespace

FieldPull field_pull(MatchState& match, const EntityBlock& block, bool full_precision) {
    if (match.settings.wind_delivery < WindDelivery::RADIAL) {
        return plain_pull(match, block, full_precision);
    }

    return radial_pull(match, block);
}

std::optional<std::int32_t> feel_field(MatchState& match, ObjectId id, EntityBase& entity) {
    if (match.settings.wind_delivery >= WindDelivery::RADIAL) {
        feel_radial_field(match, id, entity);
        return std::nullopt;
    }

    EntityBlock& block = entity.block;
    const std::int32_t pull = math::wind_divide(plain_gravity(match));
    if (pull > 0) {
        return pull;
    }

    if ((block.collides_with & layer_bit(Layer::LANDSCAPE)) == 0) {
        release(match, id, block);
        return std::nullopt;
    }

    // Pushed up, an entity higher than twice the map's height (or 1000
    // pixels) above it is let go.
    const std::int32_t twice_height = math::wrapping_mul(match.setup.map_height, 2);
    const std::int32_t ceiling = twice_height > 1000 ? -twice_height : -1000;
    if (block.y.raw() / Fixed::ONE_RAW <= ceiling) {
        release(match, id, block);
        return std::nullopt;
    }

    if (pull != 0) {
        return pull;
    }

    slow_down(match, block);
    return std::nullopt;
}

}  // namespace wh::sim
