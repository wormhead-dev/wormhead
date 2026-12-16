// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/effects/thrown_effects.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/angle.hh>
#include <wh/math/fixed.hh>
#include <wh/math/random.hh>
#include <wh/math/wrapping.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::uint32_t LOW_WORD = 0xFFFF;
constexpr std::int32_t MOST_EMBERS = 24;
constexpr renderer::SortKey FLASH_KEY{0x80000};
constexpr renderer::SortKey TOPMOST_KEY{0x40000};
constexpr std::int32_t WHOLE_ANIMATION = 0x10000;
// The sprites' animation steps: a fifth, a tenth, a 25th and a 50th of it.
constexpr std::int32_t FIFTH_A_STEP = 6553;
constexpr std::int32_t TENTH_A_STEP = 3276;
constexpr std::int32_t WORD_STEP = 2621;
constexpr std::int32_t FIFTIETH_A_STEP = 1310;

// A 16.16 product: bits 16..47 of the signed product.
std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

std::int32_t low_of(std::uint32_t drawn) { return static_cast<std::int32_t>(drawn & LOW_WORD); }

// A ring: how far out its puffs start and how fast they fly, as shares of
// the size plus 5, and the least they age a step.
struct Ring {
    std::int32_t reach_share;
    std::int32_t speed_share;
    std::int32_t least_ageing;
};

constexpr std::array<Ring, 2> RINGS{Ring{.reach_share = 60, .speed_share = 30, .least_ageing = 1638},
                                    Ring{.reach_share = 100, .speed_share = 15, .least_ageing = 983}};

// The puffs' sprite: 609, 610 from a size of 30, 611 from 45.
std::uint32_t puff_sprite(std::int32_t size) {
    constexpr std::uint32_t SMALL_PUFF = 609;
    constexpr std::int32_t MIDDLE = 30;
    constexpr std::int32_t LARGE = 45;

    if (size >= LARGE) {
        return SMALL_PUFF + 2;
    }

    return size >= MIDDLE ? SMALL_PUFF + 1 : SMALL_PUFF;
}

// The flashes' step in size: 0 below 40, 1 from 40, 2 from 60, 3 from 80.
std::uint32_t flash_step(std::int32_t size) {
    constexpr std::int32_t SECOND = 40;
    constexpr std::int32_t THIRD = 60;
    constexpr std::int32_t FOURTH = 80;

    if (size >= FOURTH) {
        return 3;
    }

    if (size >= THIRD) {
        return 2;
    }

    return size >= SECOND ? 1 : 0;
}

PoolSprite still_sprite(renderer::SortKey key, const sim::SmokeThrown& thrown, std::uint32_t sprite,
                        std::int32_t frame_step) {
    return {.key = key,
            .x = thrown.x,
            .y = thrown.y,
            .speed_x = {},
            .speed_y = {},
            .accel_x = {},
            .accel_y = {},
            .frame = 0,
            .last_frame = WHOLE_ANIMATION,
            .frame_step = frame_step,
            .sprite = sprite};
}

// Kind 1's two flashes, and from a size of 40 the word.
std::vector<PoolSprite> flashes(const sim::SmokeThrown& thrown, bool topmost_words) {
    constexpr std::uint32_t FIRST_FLASH = 600;
    constexpr std::uint32_t SECOND_FLASH = 604;
    constexpr std::uint32_t FIRST_WORD = 596;
    constexpr std::int32_t WORDED = 40;
    const std::uint32_t step = flash_step(thrown.size);
    std::vector<PoolSprite> sprites{still_sprite(FLASH_KEY, thrown, FIRST_FLASH + step, FIFTH_A_STEP),
                                    still_sprite(FLASH_KEY, thrown, SECOND_FLASH + step, TENTH_A_STEP)};

    if (thrown.size >= WORDED && thrown.word != sim::SmokeThrown::NO_WORD) {
        PoolSprite word = still_sprite(topmost_words ? TOPMOST_KEY : FLASH_KEY, thrown,
                                       FIRST_WORD + static_cast<std::uint32_t>(thrown.word), WORD_STEP);
        word.readable = true;
        sprites.push_back(word);
    }

    return sprites;
}

std::vector<PoolSprite> sprites_of(const sim::SmokeThrown& thrown, bool topmost_words) {
    constexpr std::uint32_t SPARK = 116;
    constexpr std::uint32_t SMALL_PUFF = 114;

    switch (thrown.kind) {
    case sim::BlastKind::PLAIN:
        return flashes(thrown, topmost_words);
    case sim::BlastKind::SHOTGUN:
        return {still_sprite(FLASH_KEY, thrown, SPARK, FIFTIETH_A_STEP)};
    case sim::BlastKind::MINIGUN:
    case sim::BlastKind::HANDGUN:
    case sim::BlastKind::UZI:
        return {still_sprite(FLASH_KEY, thrown, SMALL_PUFF, FIFTH_A_STEP)};
    default:
        return {};
    }
}

}  // namespace

std::vector<EmberStart> ember_starts(const sim::EmbersThrown& thrown) {
    constexpr std::int32_t DRIFT_MIDDLE = 0x8000;
    constexpr std::int32_t LIFT_MIDDLE = 0x18000;
    constexpr std::int32_t FACING_MIDDLE = 0x8000;
    constexpr std::uint32_t EMBER_SPRITE = std::to_underlying(ids::Sprite::FLAME1);
    constexpr std::uint32_t MIRRORED = 0x40000;
    constexpr std::int32_t AGEING_SHARE = 40;
    constexpr std::int32_t LEAST_AGEING = 0x28F;
    math::Lcg random(thrown.secondary_random);
    std::vector<EmberStart> starts;
    const std::int32_t count = std::min(thrown.count, MOST_EMBERS);
    for (std::int32_t ember = 0; ember < count; ++ember) {
        const std::int32_t drift = low_of(random.next()) - DRIFT_MIDDLE;
        const std::int32_t lift = low_of(random.next()) - LIFT_MIDDLE;
        const bool facing_left = low_of(random.next()) < FACING_MIDDLE;
        const std::int32_t ageing = low_of(random.next()) / AGEING_SHARE + LEAST_AGEING;
        starts.push_back({.x = thrown.x,
                          .y = thrown.y,
                          .speed_x = Fixed::from_raw(scaled(drift, thrown.scale)),
                          .speed_y = Fixed::from_raw(scaled(lift, thrown.scale)),
                          .sprite = (facing_left ? MIRRORED : 0) + EMBER_SPRITE,
                          .age_step = ageing});
    }

    return starts;
}

std::vector<PoolSprite> shed_sprites(const sim::ParticlesShed& shed) {
    constexpr std::int32_t SPEED_SHARE = 20;
    constexpr std::int32_t LEAST_SPEED = 0x20000;
    constexpr std::int32_t JITTER_MIDDLE = 0x10000;
    constexpr std::int32_t PLACE_MIDDLE = 0x8000;
    constexpr std::int32_t AGEING_SHARE = 100;
    constexpr std::int32_t JITTERED_AGEING = 1966;
    constexpr std::int32_t STEADY_AGEING = 3276;
    constexpr std::uint32_t HIT_SPRITE = std::to_underlying(ids::Sprite::WORMHIT1);
    math::MatchRandom random(shed.match_random);
    const auto draw = [&] { return low_of(random.next(shed.frame)); };
    const std::int32_t speed = Fixed::from_int(shed.hit).raw() / SPEED_SHARE + LEAST_SPEED;
    const std::int32_t least_ageing = shed.jitter ? JITTERED_AGEING : STEADY_AGEING;
    std::vector<PoolSprite> sprites;
    for (std::int32_t across = -shed.spread; across <= shed.spread && sprites.size() < SpritePool::CAPACITY; ++across) {
        std::int32_t jitter_y = 0;
        std::int32_t jitter_x = 0;

        if (shed.jitter) {
            jitter_y = 2 * draw() - JITTER_MIDDLE;
            jitter_x = 2 * draw() - JITTER_MIDDLE;
        }

        const std::int32_t ageing = draw() / AGEING_SHARE + least_ageing;
        const std::int32_t down = draw();
        const std::int32_t sideways = draw();
        const std::int32_t off_x = wrapping_mul(wrapping_mul(2, shed.dy.raw()), across);
        const std::int32_t off_y = wrapping_mul(wrapping_mul(2, shed.dx.raw()), across);
        sprites.push_back(
            {.key = FLASH_KEY,
             .x =
                 Fixed::from_raw(wrapping_sub(wrapping_add(shed.x.raw(), sideways), wrapping_add(off_x, PLACE_MIDDLE))),
             .y = Fixed::from_raw(wrapping_sub(wrapping_add(wrapping_add(shed.y.raw(), down), off_y), PLACE_MIDDLE)),
             .speed_x = Fixed::from_raw(wrapping_add(jitter_x, scaled(speed, shed.dx.raw()))),
             .speed_y = Fixed::from_raw(wrapping_add(jitter_y, scaled(speed, shed.dy.raw()))),
             .accel_x = {},
             .accel_y = Fixed::from_raw(shed.gravity),
             .frame = 0,
             .last_frame = WHOLE_ANIMATION,
             .frame_step = ageing,
             .sprite = HIT_SPRITE + (shed.second_sprite ? 1U : 0U)});
    }

    return sprites;
}

PoolSprite dust_sprite(const sim::DustPuffed& puff) {
    constexpr renderer::SortKey WALK_KEY{0xE0000};
    constexpr renderer::SortKey RUN_KEY{0xDFFFF};
    constexpr std::int32_t WALK_DROP = 7;
    constexpr std::int32_t RUN_DROP = 8;
    constexpr std::uint32_t WALK_SPRITE = std::to_underlying(ids::Sprite::SKDSMOKE);
    constexpr std::uint32_t RUN_SPRITE = std::to_underlying(ids::Sprite::WEXHAUST);
    constexpr std::int32_t WALK_STEPS = 20;

    if (puff.running) {
        return {.key = RUN_KEY,
                .x = puff.x,
                .y = Fixed::from_raw(wrapping_add(puff.y.raw(), Fixed::from_int(RUN_DROP).raw())),
                .speed_x = {},
                .speed_y = {},
                .accel_x = {},
                .accel_y = {},
                .frame = 0,
                .last_frame = WHOLE_ANIMATION,
                .frame_step = WORD_STEP,
                .sprite = RUN_SPRITE};
    }

    return {.key = WALK_KEY,
            .x = puff.x,
            .y = Fixed::from_raw(wrapping_add(puff.y.raw(), Fixed::from_int(WALK_DROP).raw())),
            .speed_x = {},
            .speed_y = {},
            .accel_x = {},
            .accel_y = {},
            .frame = 0,
            .last_frame = puff.rate,
            .frame_step = puff.rate / WALK_STEPS,
            .sprite = WALK_SPRITE};
}

PoolSprite impact_sprite(const sim::ImpactPuffed& puff) {
    constexpr renderer::SortKey IMPACT_KEY{0xE0000};
    constexpr std::int32_t DROP = 7;
    constexpr std::uint32_t HIT_SPRITE = std::to_underlying(ids::Sprite::WORMHIT1);
    return {.key = IMPACT_KEY,
            .x = puff.x,
            .y = Fixed::from_raw(wrapping_add(puff.y.raw(), Fixed::from_int(DROP).raw())),
            .speed_x = {},
            .speed_y = {},
            .accel_x = {},
            .accel_y = {},
            .frame = 0,
            .last_frame = WHOLE_ANIMATION,
            .frame_step = FIFTH_A_STEP,
            .sprite = HIT_SPRITE + (puff.second_sprite ? 1U : 0U)};
}

PoolSprite placement_sprite(const sim::PlacementSparkled& sparkle) {
    constexpr renderer::SortKey PLACEMENT_KEY{0x80000};
    constexpr std::uint32_t PLACEMENT_SPARKLE = 600;
    return {.key = PLACEMENT_KEY,
            .x = sparkle.x,
            .y = sparkle.y,
            .speed_x = {},
            .speed_y = {},
            .accel_x = {},
            .accel_y = {},
            .frame = 0,
            .last_frame = WHOLE_ANIMATION,
            .frame_step = FIFTH_A_STEP,
            .sprite = PLACEMENT_SPARKLE};
}

PoolSprite rain_sprite(const sim::RainPuffed& puff) {
    constexpr renderer::SortKey RAIN_KEY{0x10000};
    constexpr std::uint32_t RAIN_PUFF = 600;
    return {.key = RAIN_KEY,
            .x = puff.x,
            .y = puff.y,
            .speed_x = {},
            .speed_y = {},
            .accel_x = {},
            .accel_y = {},
            .frame = 0,
            .last_frame = WHOLE_ANIMATION,
            .frame_step = FIFTH_A_STEP,
            .sprite = RAIN_PUFF};
}

PoolSprite sparkle_sprite(const sim::TargetSparkled& sparkle) {
    constexpr renderer::SortKey FRONT_KEY{0};
    constexpr std::uint32_t FIRST_SPARKLE = 8;
    return {.key = FRONT_KEY,
            .x = sparkle.x,
            .y = sparkle.y,
            .speed_x = {},
            .speed_y = {},
            .accel_x = {},
            .accel_y = {},
            .frame = 0,
            .last_frame = WHOLE_ANIMATION,
            .frame_step = TENTH_A_STEP,
            .sprite = FIRST_SPARKLE + static_cast<std::uint32_t>(sparkle.colour)};
}

PoolSprite trail_sprite(const sim::TrailLeft& trail) {
    constexpr std::int32_t DRIFT_MIDDLE = 0x8000;
    constexpr std::int32_t AGEING_UNIT = 0x147A;
    constexpr std::int32_t AGEING_SHARE = 100;
    math::Lcg random(trail.secondary_random);
    const std::int32_t down = low_of(random.next()) - DRIFT_MIDDLE;
    const std::int32_t across = low_of(random.next()) - DRIFT_MIDDLE;
    return {.key = FLASH_KEY,
            .x = trail.x,
            .y = trail.y,
            .speed_x = Fixed::from_raw(across),
            .speed_y = Fixed::from_raw(down),
            .accel_x = {},
            .accel_y = {},
            .frame = 0,
            .last_frame = WHOLE_ANIMATION,
            .frame_step = wrapping_mul(trail.scale, AGEING_UNIT) / AGEING_SHARE,
            .sprite = static_cast<std::uint32_t>(trail.sprite)};
}

BubbleStart bubble_start(const sim::TrailLeft& trail) {
    constexpr std::uint32_t SIZES = 3;
    math::Lcg random(trail.secondary_random);
    const auto size = static_cast<std::int32_t>((random.next() >> Fixed::WHOLE_SHIFT) % SIZES) + 1;
    return {.x = trail.x, .y = trail.y, .speed_x = {}, .speed_y = {}, .size = size};
}

namespace {

constexpr std::uint32_t DARK_SMOKE_SPRITE = std::to_underlying(ids::Sprite::SMKDRK40);

// `count` puffs from one place (as the explosions ask for them): three draws
// each, the two speeds then the ageing.
std::vector<PuffStart> puff_starts(renderer::SortKey key, Fixed x, Fixed y, std::uint32_t sprite, std::int32_t count,
                                   std::uint32_t secondary_random) {
    constexpr std::int32_t DRIFT_MIDDLE = 0x8000;
    constexpr std::int32_t AGEING_SHARE = 200;
    constexpr std::int32_t LEAST_AGEING = 524;
    math::Lcg random(secondary_random);
    std::vector<PuffStart> starts;

    for (std::int32_t puff = 0; puff < count; ++puff) {
        const std::int32_t speed_x = low_of(random.next()) - DRIFT_MIDDLE;
        const std::int32_t speed_y = low_of(random.next()) - DRIFT_MIDDLE;
        const std::int32_t ageing = low_of(random.next()) / AGEING_SHARE + LEAST_AGEING;
        starts.push_back({.key = key,
                          .x = x,
                          .y = y,
                          .speed_x = Fixed::from_raw(speed_x),
                          .speed_y = Fixed::from_raw(speed_y),
                          .sprite = sprite,
                          .age_step = ageing});
    }

    return starts;
}

}  // namespace

std::vector<PuffStart> fire_puff_starts(const sim::FireSmoked& smoked) {
    constexpr renderer::SortKey FIRE_SMOKE_KEY{0x10FF00};
    constexpr std::uint32_t BURNING_SOMETHING_SPRITE = std::to_underlying(ids::Sprite::SMKLT25);
    constexpr std::uint32_t STEAM_SPRITE = std::to_underlying(ids::Sprite::SMKLT50);
    std::uint32_t sprite = DARK_SMOKE_SPRITE;

    if (smoked.kind == sim::FireSmoke::BURNING_SOMETHING) {
        sprite = BURNING_SOMETHING_SPRITE;
    } else if (smoked.kind == sim::FireSmoke::STEAM) {
        sprite = STEAM_SPRITE;
    }

    return puff_starts(FIRE_SMOKE_KEY, smoked.x, smoked.y, sprite, smoked.count, smoked.secondary_random);
}

std::vector<PuffStart> dud_puff_starts(const sim::DudSmoked& smoked) {
    constexpr renderer::SortKey DUD_SMOKE_KEY{0x8FF00};
    constexpr std::int32_t PUFFS = 10;
    return puff_starts(DUD_SMOKE_KEY, smoked.x, smoked.y, DARK_SMOKE_SPRITE, PUFFS, smoked.secondary_random);
}

BubbleStart bubble_start(const sim::BubbleReleased& released) {
    constexpr std::uint32_t QUARTER = 3;  // the two low bits
    constexpr std::uint32_t THIRDS = 3;
    math::Lcg random(released.secondary_random);
    const std::uint32_t drawn = random.next();
    const std::uint32_t high = drawn >> Fixed::WHOLE_SHIFT;
    std::uint32_t pick = high % THIRDS;

    if (released.sizing == sim::BubbleSizing::LOW_QUARTER) {
        pick = drawn & QUARTER;
    } else if (released.sizing == sim::BubbleSizing::HIGH_QUARTER) {
        pick = high & QUARTER;
    }

    return {.x = released.x,
            .y = released.y,
            .speed_x = released.speed_x,
            .speed_y = {},
            .size = static_cast<std::int32_t>(pick) + 1};
}

namespace {

// A spark from (x, y) less `shift` both ways, four draws from
// `secondary_random`: its speed down and across, then its place below and
// across, up to 4 pixels.
PoolSprite drifting_spark(renderer::SortKey key, Fixed x, Fixed y, std::int32_t shift, std::uint32_t secondary_random) {
    constexpr std::int32_t DRIFT_MIDDLE = 0x8000;
    constexpr std::int32_t SPREAD = 4;
    constexpr std::uint32_t SPARK_SPRITE_ID = std::to_underlying(ids::Sprite::KAMISMK);
    constexpr std::int32_t SPARK_AGEING = 0x51E;
    math::Lcg random(secondary_random);
    const std::int32_t down = low_of(random.next()) - DRIFT_MIDDLE;
    const std::int32_t across = low_of(random.next()) - DRIFT_MIDDLE;
    const std::int32_t place_y = low_of(random.next());
    const std::int32_t place_x = low_of(random.next());
    return {.key = key,
            .x = Fixed::from_raw(wrapping_sub(wrapping_add(x.raw(), place_x * SPREAD), shift)),
            .y = Fixed::from_raw(wrapping_sub(wrapping_add(y.raw(), place_y * SPREAD), shift)),
            .speed_x = Fixed::from_raw(across),
            .speed_y = Fixed::from_raw(down),
            .accel_x = {},
            .accel_y = {},
            .frame = 0,
            .last_frame = WHOLE_ANIMATION,
            .frame_step = SPARK_AGEING,
            .sprite = SPARK_SPRITE_ID};
}

}  // namespace

PoolSprite spark_sprite(const sim::SparkThrown& spark) {
    constexpr renderer::SortKey SPARK_KEY{0xE0000};
    constexpr std::int32_t SPREAD_MIDDLE = 0x20000;
    return drifting_spark(SPARK_KEY, spark.x, spark.y, SPREAD_MIDDLE, spark.secondary_random);
}

PoolSprite flame_sprite(const sim::FlameSparked& flame) {
    constexpr renderer::SortKey FLAME_KEY{0x80000};
    return drifting_spark(FLAME_KEY, flame.x, flame.y, 0, flame.secondary_random);
}

PoolSprite strike_sprite(const sim::StrikePuffed& puff) {
    constexpr renderer::SortKey STRIKE_KEY{0x80000};
    return {.key = STRIKE_KEY,
            .x = puff.x,
            .y = puff.y,
            .speed_x = {},
            .speed_y = {},
            .accel_x = {},
            .accel_y = {},
            .frame = 0,
            .last_frame = WHOLE_ANIMATION,
            .frame_step = FIFTH_A_STEP,
            .sprite = puff.sprite};
}

PoolSprite case_sprite(const sim::CaseEjected& thrown) {
    constexpr renderer::SortKey CASE_KEY{0x80000};
    constexpr std::int32_t THROW_MIDDLE = 0x18000;
    constexpr std::uint32_t GUN_CASE = 115;
    constexpr std::uint32_t SHOTGUN_CASE = 117;
    constexpr std::uint32_t MIRRORED = 0x40000;
    constexpr std::int32_t CASE_ANIMATION = 0xA0000;
    math::Lcg random(thrown.secondary_random);
    const std::int32_t up = low_of(random.next()) - THROW_MIDDLE;
    const std::int32_t back = low_of(random.next()) - THROW_MIDDLE;
    const std::uint32_t sprite = thrown.shotgun ? SHOTGUN_CASE : GUN_CASE;
    return {.key = CASE_KEY,
            .x = thrown.x,
            .y = thrown.y,
            .speed_x = Fixed::from_raw(wrapping_mul(thrown.facing, back)),
            .speed_y = Fixed::from_raw(up),
            .accel_x = {},
            .accel_y = Fixed::from_raw(thrown.gravity),
            .frame = 0,
            .last_frame = CASE_ANIMATION,
            .frame_step = FIFTH_A_STEP,
            .sprite = thrown.facing > 0 ? sprite | MIRRORED : sprite};
}

SmokeStarts smoke_starts(const sim::SmokeThrown& thrown, bool topmost_words) {
    constexpr std::int32_t PUFF_SHARE = 10;
    constexpr std::int32_t LEAST_PUFFS = 3;
    constexpr std::int32_t SIZE_BIAS = 5;
    constexpr std::int32_t FIRST_ANGLE = 0x8000;
    constexpr std::int32_t TURN = 0x10000;
    constexpr std::int32_t KEYS = 32;
    constexpr std::int32_t FIRST_KEY = 0x80001;
    constexpr std::int32_t AGEING_SHARE = 100;
    math::Lcg random(thrown.secondary_random);
    SmokeStarts starts;
    const std::int32_t puffs = thrown.size / PUFF_SHARE + LEAST_PUFFS;
    const std::uint32_t sprite = puff_sprite(thrown.size);
    const std::int32_t biased = wrapping_add(thrown.size, SIZE_BIAS);

    for (const Ring& ring : RINGS) {
        const std::int32_t reach = biased / ring.reach_share;
        const std::int32_t speed = biased / ring.speed_share;
        std::int32_t angle = FIRST_ANGLE;
        std::int32_t key = 0;

        for (std::int32_t puff = 0; puff < puffs; ++puff) {
            const math::Angle at{static_cast<std::uint16_t>(angle / puffs)};
            const std::int32_t across = math::cosine(at).raw();
            const std::int32_t down = math::sine(at).raw();
            starts.puffs.push_back({.key = renderer::SortKey{key % KEYS + FIRST_KEY},
                                    .x = Fixed::from_raw(wrapping_add(thrown.x.raw(), wrapping_mul(reach, across))),
                                    .y = Fixed::from_raw(wrapping_add(thrown.y.raw(), wrapping_mul(reach, down))),
                                    .speed_x = Fixed::from_raw(wrapping_mul(speed, across)),
                                    .speed_y = Fixed::from_raw(wrapping_mul(speed, down)),
                                    .sprite = sprite,
                                    .age_step = low_of(random.next()) / AGEING_SHARE + ring.least_ageing});
            angle = wrapping_add(angle, TURN);
            key = wrapping_add(key, puffs);
        }
    }

    starts.sprites = sprites_of(thrown, topmost_words);
    return starts;
}

ChipStart chip_start(const sim::ChipThrown& chip) {
    constexpr std::int32_t THRUST = 5;
    const math::Angle heading{static_cast<std::uint16_t>(chip.direction)};
    const auto jitter = [](std::uint32_t drawn) { return wrapping_sub(2 * low_of(drawn), Fixed::from_int(1).raw()); };
    return {.x = chip.x,
            .y = chip.y,
            .speed_x =
                Fixed::from_raw(wrapping_sub(jitter(chip.first_draw), wrapping_mul(THRUST, math::sine(heading).raw()))),
            .speed_y = Fixed::from_raw(
                wrapping_add(wrapping_mul(THRUST, math::cosine(heading).raw()), jitter(chip.second_draw)))};
}

}  // namespace wh::renderer::match_view
