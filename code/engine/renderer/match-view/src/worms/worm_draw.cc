// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/worms/worm_draw.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/state/rules.hh>

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_neg;
using math::wrapping_sub;

constexpr std::uint32_t LOW_WORD = 0xFFFF;
constexpr std::uint32_t FLIP = 0x40000;
constexpr std::uint32_t INVISIBLE_FLAG = 0x200000;
constexpr std::uint32_t SICK_FLAG = 0x400000;
constexpr std::uint32_t HANDLE_THRESHOLD = 0x100;
// A flag some glyphs carry over their sprite's id.
constexpr std::uint32_t GLYPH_FLAG = 0x800000;

// The glyphs the body's sprite choice adjusts.
enum class Glyph : std::uint32_t {
    WALK = std::to_underlying(ids::Sprite::WWALK),
    AIM = std::to_underlying(ids::Sprite::WBLOWW),
    FLY = std::to_underlying(ids::Sprite::WFLY1),  // then wfly2/3 by position
    LEAN_FROM_VERSION = std::to_underlying(ids::Sprite::WMOLLNK),
    LEAN_FROM_VERSION_ALT = GLYPH_FLAG | std::uint32_t{std::to_underlying(ids::Sprite::WMOLLNK)},
    TELEPORT = std::to_underlying(ids::Sprite::WTELDSV),
    SPIN_A = std::to_underlying(ids::Sprite::WBOW),
    SPIN_B = std::to_underlying(ids::Sprite::WBOWP),
    SPIN_C = std::to_underlying(ids::Sprite::WBOWF),
};

constexpr std::uint32_t value(Glyph glyph) { return static_cast<std::uint32_t>(glyph); }

// The glyphs that lean with the slope (0x18A, 0x2AD, 0x2B0, 0x2B3, 0x2B6,
// 0x80012D, 0x8002B3 and 0x8002B6 among them).
constexpr auto LEANING_GLYPHS = std::to_array<std::uint32_t>({
    0x89,     0x8F,     0xB3,     0xB6,     0xB9,     0xBC,     0xBF,     0xC2,     0xC5,     0xC8,     0xCB,
    0xCE,     0xD1,     0xD4,     0xD7,     0xDA,     0xE2,     0xE5,     0xE8,     0xEB,     0xEE,     0xF2,
    0xF5,     0xF8,     0xFB,     0xFE,     0x101,    0x104,    0x107,    0x10A,    0x10D,    0x110,    0x113,
    0x118,    0x11C,    0x121,    0x124,    0x127,    0x12A,    0x12D,    0x130,    0x133,    0x136,    0x139,
    0x13C,    0x13F,    0x142,    0x145,    0x148,    0x14B,    0x14E,    0x151,    0x154,    0x157,    0x15A,
    0x15D,    0x163,    0x166,    0x16A,    0x16D,    0x170,    0x173,    0x177,    0x17A,    0x17D,    0x181,
    0x184,    0x187,    0x18A,    0x18D,    0x190,    0x193,    0x196,    0x199,    0x19C,    0x19F,    0x1A2,
    0x1A5,    0x1A8,    0x1AB,    0x1AE,    0x1B1,    0x1B4,    0x1B7,    0x1BA,    0x1BD,    0x1C0,    0x1C3,
    0x1C6,    0x1C9,    0x1CC,    0x1CF,    0x1D2,    0x1D5,    0x1D8,    0x1DB,    0x1E2,    0x1E5,    0x1E8,
    0x1EB,    0x1EE,    0x1F1,    0x1F4,    0x1F7,    0x201,    0x204,    0x207,    0x20A,    0x20D,    0x210,
    0x213,    0x216,    0x219,    0x21C,    0x21F,    0x222,    0x225,    0x228,    0x22B,    0x22E,    0x231,
    0x234,    0x237,    0x23A,    0x23D,    0x240,    0x243,    0x246,    0x249,    0x24C,    0x24F,    0x2AD,
    0x2B0,    0x2B3,    0x2B6,    0x80012D, 0x800130, 0x800133, 0x800136, 0x800139, 0x80013C, 0x80013F, 0x800142,
    0x800145, 0x800148, 0x80014B, 0x80014E, 0x800151, 0x800154, 0x800157, 0x80015A, 0x80015D, 0x800166, 0x80016A,
    0x800184, 0x800187, 0x80018A, 0x80018D, 0x800199, 0x80019C, 0x8001A2, 0x8001AE, 0x8001B4, 0x8001B7, 0x8001BA,
    0x8001BD, 0x8001C0, 0x8001D5, 0x8001DB, 0x8001E2, 0x8001E8, 0x8001EB, 0x8001EE, 0x8001F4, 0x8001F7, 0x8002B3,
    0x8002B6,
});

// The game's table of the walk's ease across a step, by fifteenths of it.
constexpr std::array<std::int32_t, 15> WALK_EASE{32768,  65536,  98304,  131072, 229376, 344064, 442368, 524288,
                                                 540672, 557056, 573440, 589824, 589824, 589824, 589824};
static_assert(std::ranges::is_sorted(LEANING_GLYPHS));
constexpr std::uint32_t WALK_EASE_STEPS = 15;
constexpr std::uint32_t WALK_PHASE_MIRROR = 0xFFFFAAAA;

constexpr std::int32_t HALF_TURN = 0x8000;
constexpr std::int32_t QUARTER_TURN = 0x4000;
constexpr std::int32_t THREE_QUARTER_TURN = 0xC000;
constexpr std::int32_t TURN = 0x10000;

// A 16.16 product: bits 16..47 of the signed product.
std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

std::uint32_t word(std::int32_t value) { return static_cast<std::uint32_t>(value) & LOW_WORD; }

// The aim's glyph by the aim angle, in eight steps by the rules and six before;
// the middle step keeps the glyph.
std::uint32_t aim_variant(std::uint32_t glyph, const WormScene& worm) {
    constexpr std::int32_t ROUND = 0x8000;

    if (sim::Rules{worm.logic_version}.eight_aim_steps()) {
        constexpr std::int32_t STEPS = 8;
        std::int32_t step = wrapping_add(wrapping_mul(worm.aim_angle, STEPS), ROUND) >> Fixed::WHOLE_SHIFT;
        if (static_cast<std::uint32_t>(step - 3) > 2) {
            step = step >= 3 ? 5 : 3;
        }

        if (step == 5) {
            return glyph + 1;
        }

        return step == 3 ? glyph + 2 : glyph;
    }

    constexpr std::int32_t STEPS = 6;
    std::int32_t step = wrapping_add(wrapping_mul(worm.aim_angle, STEPS), ROUND) >> Fixed::WHOLE_SHIFT;
    if (static_cast<std::uint32_t>(step - 2) > 2) {
        step = step >= 2 ? 4 : 2;
    }

    if (step == 4) {
        return glyph + 1;
    }

    return step == 2 ? glyph + 2 : glyph;
}

// The variant a glyph takes for the aim or the slope.
std::uint32_t lean_variant(std::uint32_t glyph, const WormScene& worm) {
    if (glyph == value(Glyph::AIM)) {
        return aim_variant(glyph, worm);
    }

    const bool leans = glyph == value(Glyph::LEAN_FROM_VERSION) || glyph == value(Glyph::LEAN_FROM_VERSION_ALT)
                           ? sim::Rules{worm.logic_version}.more_glyphs_lean()
                           : std::ranges::binary_search(LEANING_GLYPHS, glyph);
    if (!leans) {
        return glyph;
    }

    if (worm.slope_direction == sim::SlopeStance::UPHILL) {
        return glyph + 1;
    }

    return worm.slope_direction == sim::SlopeStance::DOWNHILL ? glyph + 2 : glyph;
}

// The spin a speed gives, by the larger of a third of the vertical speed and
// the horizontal one, over the roll factor's circumference (2 pi, 0x6487E).
std::expected<std::int32_t, WormDrawError> roll(const WormScene& worm) {
    constexpr std::int32_t TWO_PI = 0x6487E;
    constexpr std::int32_t VERTICAL_SHARE = 3;

    if (worm.roll_factor == 0) {
        return std::unexpected(WormDrawError::ROLL_WITHOUT_FACTOR);
    }

    const std::int32_t circumference = scaled(worm.roll_factor, TWO_PI);
    const std::int32_t vertical = wrapping_abs(worm.speed_y.raw()) / VERTICAL_SHARE;
    const std::int32_t horizontal = worm.speed_x.raw();
    const bool by_vertical = vertical > wrapping_abs(horizontal);
    // A 16.16 division.
    const auto spin = math::fixed_divide(by_vertical ? vertical : horizontal, circumference);
    if (!spin) {
        return std::unexpected(WormDrawError::ROLL_DIVIDE_FAULT);
    }

    return by_vertical && horizontal < 0 ? wrapping_neg(*spin) : *spin;
}

// Walking, the body slides across the step from where it began.
void walk_slide(const WormScene& worm, BodySprite& sprite) {
    if (worm.state == sim::WormState::WALKING && sprite.glyph == value(Glyph::WALK)) {
        sprite.x = worm.walk_start_x;

        if (worm.facing != worm.walk_direction) {
            const std::uint32_t mirrored = (WALK_PHASE_MIRROR - worm.walk_phase) & LOW_WORD;
            sprite.phase = static_cast<std::int32_t>(mirrored);
            const auto ease = [](std::uint32_t phase) {
                return WALK_EASE[(WALK_EASE_STEPS * phase) >> Fixed::WHOLE_SHIFT];
            };
            sprite.x = Fixed::from_raw(wrapping_add(
                sprite.x.raw(), wrapping_mul(ease(worm.walk_phase & LOW_WORD) + ease(mirrored), worm.walk_direction)));
        }
    }

    if (worm.state == sim::WormState::BLOW_TORCH && sprite.glyph == value(Glyph::AIM)) {
        sprite.x = worm.walk_start_x;
    }
}

// The teleport's shimmer and the bow's draw.
void glyph_spin(const WormScene& worm, BodySprite& sprite) {
    if (sprite.glyph == value(Glyph::TELEPORT)) {
        const std::int32_t progress = worm.teleport_progress;
        sprite.phase = wrapping_mul(progress < HALF_TURN ? progress : wrapping_sub(TURN, progress), 2);
    }

    if (sprite.glyph == value(Glyph::SPIN_A) || sprite.glyph == value(Glyph::SPIN_B) ||
        sprite.glyph == value(Glyph::SPIN_C)) {
        const std::int32_t clamped = std::clamp(sprite.phase, QUARTER_TURN, THREE_QUARTER_TURN);
        sprite.phase = (2 * clamped) - HALF_TURN;
    }
}

// Flying, the three frames by where the worm is.
void fly_frame(BodySprite& sprite) {
    constexpr std::int32_t SPAN = 20;
    constexpr std::int32_t FRAMES = 4;
    constexpr std::int32_t MIRRORED_FRAME = 3;

    if (sprite.glyph != value(Glyph::FLY)) {
        return;
    }

    std::int32_t frame = ((sprite.x + sprite.y).whole() / SPAN) & (FRAMES - 1);
    if (frame >= MIRRORED_FRAME) {
        frame = FRAMES - frame;
    }

    sprite.glyph = value(Glyph::FLY) + static_cast<std::uint32_t>(frame);
}

// The spins of a knocked or flying worm, and of one on the ninja rope or the
// bungee.
std::expected<void, WormDrawError> state_spin(const WormScene& worm, BodySprite& sprite) {
    const auto angle = static_cast<std::int32_t>(worm.angle);

    if (worm.state == sim::WormState::KNOCKED || worm.state == sim::WormState::FLYING) {
        const auto spin = roll(worm);
        if (!spin) {
            return std::unexpected(spin.error());
        }

        const std::uint32_t turned = word(wrapping_add(scaled(*spin, worm.step_fraction), angle));
        sprite.phase = wrapping_mul(static_cast<std::int32_t>(turned), worm.facing);
    } else if (worm.state == sim::WormState::NINJA_ROPE) {
        constexpr std::int32_t SPIN_OFFSET = 0xBE00;
        sprite.phase = static_cast<std::int32_t>(word(wrapping_neg(wrapping_mul(angle, worm.facing)))) - SPIN_OFFSET;
    } else if (worm.state == sim::WormState::BUNGEE) {
        if (sim::Rules{worm.logic_version}.tumble_spins_by_facing()) {
            constexpr std::int32_t SPIN_OFFSET = 0x8600;
            sprite.phase = static_cast<std::int32_t>(word(wrapping_mul(worm.facing, angle))) + SPIN_OFFSET;
        } else {
            constexpr std::int32_t LEAST = 0x6000;
            constexpr std::int32_t MOST = 0xA000;
            constexpr std::int32_t GAIN = 4;
            const auto upright = static_cast<std::int32_t>(word(wrapping_sub(angle, HALF_TURN)));
            const std::int32_t lean = std::clamp(upright, LEAST, MOST) - LEAST;
            sprite.phase = static_cast<std::int32_t>(word(wrapping_mul(wrapping_mul(lean, worm.facing), GAIN)));
        }
    }

    return {};
}

renderer::SortKey key(std::int32_t handle, std::int32_t layer) {
    constexpr std::int32_t PER_HANDLE = 4;
    return renderer::SortKey{wrapping_add(wrapping_mul(handle, PER_HANDLE), layer)};
}

}  // namespace

// The handle each of a worm's drawings works out.
std::int32_t draw_handle(std::int32_t handle_slot, std::span<const std::uint32_t, HANDLE_SLOTS> handle_to_slot,
                         std::uint32_t capacity, std::uint32_t next_handle) {
    // A slot past the registry reads past the match's array in WA.exe; the
    // stream holds only slots inside it.
    if (handle_slot >= 0) {
        return static_cast<std::int32_t>(handle_to_slot[static_cast<std::size_t>(handle_slot)]);
    }

    return static_cast<std::int32_t>(
        static_cast<std::int32_t>(capacity) > static_cast<std::int32_t>(HANDLE_THRESHOLD) ? capacity : next_handle);
}

// The body's sprite, where it is drawn and its phase.
std::expected<BodySprite, WormDrawError> body_sprite(const WormScene& worm) {
    BodySprite sprite{.glyph = static_cast<std::uint32_t>(worm.animation_glyph),
                      .x = worm.x,
                      .y = worm.y,
                      .phase = worm.animation_value};

    if (worm.state == sim::WormState::JET_PACK) {
        if (worm.jet_pack_lean >= 0) {
            sprite.glyph ^= FLIP;
        }

        return sprite;
    }

    walk_slide(worm, sprite);
    glyph_spin(worm, sprite);
    sprite.glyph = lean_variant(sprite.glyph, worm);
    fly_frame(sprite);

    if (worm.facing > 0) {
        sprite.glyph ^= FLIP;
    }

    if (const auto spun = state_spin(worm, sprite); !spun) {
        return std::unexpected(spun.error());
    }

    return sprite;
}

// The body.
std::expected<void, WormDrawError> draw_body(const WormScene& worm, renderer::DrawList& list) {
    constexpr std::int32_t FRONT_LAYER = 0xC0000;
    constexpr std::int32_t BACK_LAYER = 0xD0000;
    auto sprite = body_sprite(worm);
    if (!sprite) {
        return std::unexpected(sprite.error());
    }

    if (worm.invisible) {
        sprite->glyph |= INVISIBLE_FLAG;
    }

    if (worm.poisoned) {
        sprite->glyph |= SICK_FLAG;
    }

    // Charging through the Axe, settling, the Suicide Bomber and firing again
    // draw in front of the land.
    const bool front = (worm.state >= sim::WormState::CHARGING && worm.state <= sim::WormState::AXE) ||
                       (worm.state >= sim::WormState::SETTLING && worm.state <= sim::WormState::SUICIDE_BOMBER) ||
                       worm.state == sim::WormState::FIRING_AGAIN;
    list.push(renderer::WorldSprite{.key = key(worm.handle, front ? FRONT_LAYER : BACK_LAYER),
                                    .x = sprite->x,
                                    .y = sprite->y,
                                    .sprite = sprite->glyph,
                                    .phase = sprite->phase});
    return {};
}

// The jet pack's flames, with their offsets.
void draw_jet_pack_flames(const WormScene& worm, renderer::DrawList& list) {
    constexpr std::int32_t LAYER = 0xD0001;
    constexpr std::uint32_t BIG_FLAME = std::to_underlying(ids::Sprite::WJETFLMB);
    constexpr std::uint32_t SMALL_FLAME = std::to_underlying(ids::Sprite::WJETFLMD);
    constexpr std::int32_t BIG_LEAN = 14;
    constexpr std::int32_t SMALL_LEAN = 7;
    constexpr std::int32_t LEAN_SPAN = 0x38000;  // 3.5
    constexpr Fixed BIG_DROP = Fixed::from_int(3);
    constexpr Fixed SMALL_DROP = Fixed::from_int(16);

    if (worm.state != sim::WormState::JET_PACK) {
        return;
    }

    // (n << 16) / 3.5 always fits: no fault.
    const auto offset = [&](std::int32_t gain) {
        return wrapping_neg(static_cast<std::int32_t>(
            (static_cast<std::int64_t>(wrapping_mul(worm.jet_pack_lean, gain)) << Fixed::WHOLE_SHIFT) / LEAN_SPAN));
    };
    const renderer::SortKey flames_key = key(worm.handle, LAYER);
    list.push(renderer::WorldSprite{.key = flames_key,
                                    .x = Fixed::from_raw(wrapping_add(worm.x.raw(), offset(BIG_LEAN))),
                                    .y = worm.y + BIG_DROP,
                                    .sprite = worm.jet_pack_lean > 0 ? BIG_FLAME | FLIP : BIG_FLAME,
                                    .phase = worm.thrust_x});
    list.push(renderer::WorldSprite{.key = flames_key,
                                    .x = Fixed::from_raw(wrapping_add(worm.x.raw(), offset(SMALL_LEAN))),
                                    .y = worm.y + SMALL_DROP,
                                    .sprite = SMALL_FLAME,
                                    .phase = worm.thrust_y});
}

// The cloud a locked position shows.
void draw_lock_cloud(const WormScene& worm, renderer::DrawList& list) {
    constexpr std::int32_t LAYER = 0xCFFFF;
    constexpr std::uint32_t CLOUD = std::to_underlying(ids::Sprite::TCLOUD);
    constexpr Fixed RIGHT = Fixed::from_raw(0x80000);
    constexpr Fixed UP = Fixed::from_int(32);

    if (worm.lock_state == sim::PositionLock::OFF) {
        return;
    }

    const bool held = worm.lock_state == sim::PositionLock::HOLDING;
    const Fixed x = held ? worm.lock_x : worm.x;
    const Fixed y = held ? worm.lock_y : worm.y;
    list.push(renderer::WorldSprite{
        .key = key(worm.handle, LAYER), .x = x + RIGHT, .y = y - UP, .sprite = CLOUD, .phase = worm.lock_progress});
}

// The arrow over the worm whose turn it is.
void draw_turn_arrow(const WormScene& worm, renderer::DrawList& list) {
    constexpr std::int32_t EASE = 0xCCC;     // a twentieth of the gap a step
    constexpr std::int32_t LEAST_STEP = 0x20C;
    constexpr std::int32_t FRAMES_PER_SECOND = 50;
    // arrowdnr.spr and the five after it by team colour, or arrowsdr.spr's
    // six, shadowed.
    constexpr std::uint32_t ARROWS = std::to_underlying(ids::Sprite::ARROWDNR);
    constexpr std::uint32_t SHADOWED = std::uint32_t{std::to_underlying(ids::Sprite::ARROWSDR)} - ARROWS;
    constexpr std::int32_t BASE_HEIGHT = 0x1800000;
    constexpr std::int32_t RAISE = 0x1D00000;
    constexpr renderer::SortKey ARROW_KEY{0x30000};

    if (worm.arrow_factor == 0) {
        return;
    }

    const std::int32_t gap = wrapping_sub(worm.arrow_target, worm.arrow_factor);
    std::int32_t step = scaled(gap, EASE);
    if (wrapping_abs(gap) <= LEAST_STEP) {
        step = gap;
    } else if (wrapping_abs(step) < LEAST_STEP) {
        step = step >= 0 ? LEAST_STEP : -LEAST_STEP;
    }

    const std::int32_t height = wrapping_add(worm.arrow_factor, scaled(step, worm.between_steps));
    const std::int32_t y = wrapping_sub(scaled(wrapping_add(worm.y.raw(), BASE_HEIGHT), height), RAISE);
    const std::int32_t phase = Fixed::from_int(worm.frame_count).raw() / FRAMES_PER_SECOND;
    list.push(renderer::WorldSprite{.key = ARROW_KEY,
                                    .x = worm.x,
                                    .y = Fixed::from_raw(y),
                                    .sprite = static_cast<std::uint32_t>(worm.team_colour) + ARROWS +
                                              (worm.shadowed_arrows ? SHADOWED : 0),
                                    .phase = phase},
              true);
}

}  // namespace wh::renderer::match_view
