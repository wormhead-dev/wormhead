// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/weapons/weapon_entities.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/objects/object_view.hh>

#include <algorithm>
#include <array>
#include <utility>

namespace wh::renderer::match_view {

namespace {

using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::uint32_t ARROW_SPRITE = std::to_underlying(ids::Sprite::ARROW);
constexpr std::int32_t ARROW_FIRST_KEY = 0x50001;
constexpr std::int32_t DROPPED_PROP_FIRST_KEY = 0x40000;
constexpr std::int32_t CREATURE_FIRST_KEY = 0xD0000;
constexpr std::uint32_t MIRRORED = 0x40000;
constexpr std::int32_t EFFECT_KEY = 0x40000;

// The worm sprites the creature leans with the slope, 0x18A and 0x80012D among
// them.
constexpr auto LEANING_SPRITES = std::to_array<std::uint32_t>({
    0x89,     0x8F,     0xB3,     0xB6,     0xB9,     0xBC,     0xBF,     0xC2,     0xC5,     0xC8,     0xCB,
    0xCE,     0xD1,     0xD4,     0xD7,     0xDA,     0xE2,     0xE5,     0xE8,     0xEB,     0xEE,     0xF2,
    0x107,    0x10A,    0x10D,    0x110,    0x113,    0x118,    0x11C,    0x121,    0x124,    0x127,    0x12A,
    0x12D,    0x130,    0x133,    0x136,    0x139,    0x13C,    0x13F,    0x142,    0x145,    0x148,    0x14E,
    0x151,    0x154,    0x157,    0x15A,    0x163,    0x166,    0x16A,    0x16D,    0x170,    0x173,    0x177,
    0x17A,    0x17D,    0x181,    0x184,    0x187,    0x18A,    0x18D,    0x190,    0x193,    0x196,    0x199,
    0x19C,    0x19F,    0x1A2,    0x1A5,    0x1A8,    0x1AB,    0x1AE,    0x1B1,    0x1B4,    0x1B7,    0x1BA,
    0x1C0,    0x1E2,    0x1E5,    0x1E8,    0x1EB,    0x1EE,    0x1F1,    0x1F4,    0x1F7,    0x201,    0x204,
    0x207,    0x20A,    0x20D,    0x210,    0x213,    0x219,    0x21C,    0x21F,    0x222,    0x225,    0x228,
    0x22B,    0x22E,    0x231,    0x234,    0x237,    0x23A,    0x23D,    0x240,    0x243,    0x246,    0x249,
    0x24C,    0x24F,    0x80012D, 0x800130, 0x800133, 0x800136, 0x800139, 0x80013C, 0x80013F, 0x800142, 0x800145,
    0x800148, 0x80014E, 0x800151, 0x800154, 0x800157, 0x80015A, 0x800166, 0x80016A, 0x800184, 0x800187, 0x80018A,
    0x80018D, 0x800199, 0x80019C, 0x8001A2, 0x8001AE, 0x8001B4, 0x8001B7, 0x8001BA, 0x8001C0, 0x8001E2, 0x8001E8,
    0x8001EB, 0x8001EE, 0x8001F4, 0x8001F7,
});
static_assert(std::ranges::is_sorted(LEANING_SPRITES));

// wfly1.spr, then wfly2 and wfly3 by where the creature is.
constexpr std::uint32_t FLY_SPRITE = std::to_underlying(ids::Sprite::WFLY1);

// A 16.16 product: bits 16..47 of the signed product.
std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> math::Fixed::WHOLE_SHIFT);
}

std::uint32_t leaned(std::uint32_t sprite, std::int32_t slope) {
    if (!std::ranges::binary_search(LEANING_SPRITES, sprite)) {
        return sprite;
    }

    if (slope < 0) {
        return sprite + 1;
    }

    return slope > 0 ? sprite + 2 : sprite;
}

// A frame every 20 pixels of x + y, the fourth the second again.
std::uint32_t fly_frame(const CreatureScene& creature) {
    constexpr std::int32_t SPAN = 20;
    constexpr std::int32_t FRAMES = 4;
    constexpr std::int32_t MIRRORED_FRAME = 3;
    std::int32_t frame = ((creature.x + creature.y).whole() / SPAN) & (FRAMES - 1);
    if (frame >= MIRRORED_FRAME) {
        frame = FRAMES - frame;
    }

    return FLY_SPRITE + static_cast<std::uint32_t>(frame);
}

}  // namespace

void draw_arrow(const ArrowScene& arrow, renderer::DrawList& list) {
    static_cast<void>(list.push(
        renderer::WorldSprite{.key = renderer::SortKey{wrapping_add(wrapping_mul(arrow.handle, 2), ARROW_FIRST_KEY)},
                              .x = arrow.x,
                              .y = arrow.y,
                              .sprite = arrow.under_water ? underwater_sprite(ARROW_SPRITE) : ARROW_SPRITE,
                              .phase = arrow.angle}));
}

std::expected<void, WeaponEntityError> draw_dropped_prop(const DroppedPropScene& prop, renderer::DrawList& list) {
    std::int32_t phase = prop.spin;
    std::uint32_t sprite = prop.settling_sprite;

    if (prop.settling == 0) {
        const auto gone =
            math::divide(wrapping_sub(prop.lifetime, prop.lifetime_left) << math::Fixed::WHOLE_SHIFT, prop.lifetime);
        if (!gone) {
            return std::unexpected(WeaponEntityError::LIFETIME_DIVIDE_FAULT);
        }

        phase = *gone;
        sprite = prop.sprite;
    }

    if (prop.under_water) {
        sprite = underwater_sprite(sprite);
    }

    static_cast<void>(list.push(renderer::WorldSprite{
        .key = renderer::SortKey{wrapping_add(wrapping_mul(prop.handle, 2), DROPPED_PROP_FIRST_KEY)},
        .x = prop.x,
        .y = prop.y,
        .sprite = sprite,
        .phase = phase}));
    return {};
}

void draw_creature(const CreatureScene& creature, renderer::DrawList& list) {
    std::uint32_t sprite = leaned(creature.sprite, creature.slope);
    if (sprite == FLY_SPRITE) {
        sprite = fly_frame(creature);
    }

    if (creature.facing > 0) {
        sprite ^= MIRRORED;
    }

    static_cast<void>(list.push(renderer::WorldSprite{
        .key = renderer::SortKey{wrapping_add(wrapping_mul(creature.handle, 4), CREATURE_FIRST_KEY)},
        .x = creature.x,
        .y = creature.y,
        .sprite = sprite,
        .phase = creature.phase}));
}

void draw_cluster_drop(const ClusterDropScene& carrier, renderer::DrawList& list) {
    constexpr std::int32_t QUARTER = 0x4000;
    const std::int32_t step = wrapping_mul(carrier.spacing, carrier.heading);
    static_cast<void>(list.push(renderer::WorldSprite{
        .key = renderer::SortKey{EFFECT_KEY},
        .x = math::Fixed::from_raw(wrapping_add(carrier.x.raw(), scaled(carrier.between_frames, step))),
        .y = carrier.y,
        .sprite = carrier.heading > 0 ? carrier.sprite | MIRRORED : carrier.sprite,
        .phase = wrapping_add(carrier.time, scaled(QUARTER, carrier.between_frames))}));
}

void draw_level_flyer(const LevelFlyerScene& flyer, renderer::DrawList& list) {
    constexpr std::int32_t STEPS_OF_SPEED = 6;
    constexpr std::int32_t SPIN_A_STEP = 0x1999;
    static_cast<void>(list.push(renderer::WorldSprite{
        .key = renderer::SortKey{EFFECT_KEY},
        .x = math::Fixed::from_raw(
            wrapping_add(flyer.x.raw(), scaled(flyer.between_frames, wrapping_mul(STEPS_OF_SPEED, flyer.speed)))),
        .y = flyer.y,
        .sprite = flyer.speed < 0 ? flyer.sprite | MIRRORED : flyer.sprite,
        .phase = wrapping_add(flyer.spin, scaled(SPIN_A_STEP, flyer.between_frames))}));
}

}  // namespace wh::renderer::match_view
