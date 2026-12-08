// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_blow_torch.hh>

#include <match/camera.hh>
#include <teams/team_records.hh>
#include <weapons/melee.hh>
#include <weapons/weapon_settings.hh>
#include <world/collision.hh>
#include <world/crater.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_weapons.hh>

#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/frame_rate.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;

// The torch's own animation; the frame does nothing while another plays.
constexpr std::int32_t TORCH_GLYPH = 140;
// The burn's phase moves on by this much a frame (0.06), and the worm by 9
// pixels a turn of it.
constexpr std::uint32_t BURN_STEP = 3932;
constexpr std::int32_t BURN_PIXELS = 9;
// The strike: 12 pixels ahead, reaching 12 sideways and 25 up or down.
constexpr std::int32_t STRIKE_AHEAD = 0xC0000;
constexpr std::int32_t STRIKE_REACH_X = 0xC0000;
constexpr std::int32_t STRIKE_REACH_Y = 0x190000;
// The layers struck: worms standing and moving, swimming, three kinds of
// object and the worms of layer 13; from control rules 2 swinging worms,
// from 8 jumping ones.
constexpr std::uint32_t STRUCK_LAYERS = 0x21C4C;
// The aim's vertical part that bends the tunnel up or down (0.1).
constexpr std::int32_t LEVEL_BAND = 6553;
// The cut shapes of a level tunnel and of one going up or down, facing right
// (9..11) and left (6..8).
constexpr std::size_t CUT_RIGHT_DOWN = 9;
constexpr std::size_t CUT_LEFT_DOWN = 6;

const WeaponDef& held_definition(const Worm& worm, const MatchState& match) {
    const std::uint32_t kind = worm.block.weapon;
    return match.setup.weapons[kind < WEAPON_COUNT ? kind : 0];
}

Fixed below(Fixed y, std::int32_t pixels) { return y + Fixed::from_int(pixels); }

// The strike's push along the weapon's angle (in degrees) at its strength (the
// parameter), in tenths.
struct TorchPush {
    std::int32_t dx;
    std::int32_t dy;
};

TorchPush push_of(const WeaponDef& weapon, std::int32_t facing) {
    const ToolSettings torch = weapon_settings<ToolSettings>(weapon);
    const math::Angle angle{static_cast<std::uint16_t>(Fixed::from_int(torch.degrees).raw() / 360)};
    return {.dx = wrapping_mul(wrapping_mul(torch.strength, math::sine(angle).raw()) / 10, facing),
            .dy = math::wrapping_neg(wrapping_mul(torch.strength, math::cosine(angle).raw()) / 10)};
}

// How far the aim takes the tunnel down per frame: 0.06 of 9 times the aim's
// vertical part, four fifths of it.
std::int32_t drop_of(Fixed aim_dy) {
    const auto nine = static_cast<std::int32_t>((std::int64_t{aim_dy.raw()} * 0x90000) >> 16);
    const auto stepped = static_cast<std::int32_t>((std::int64_t{nine} * static_cast<std::int32_t>(BURN_STEP)) >> 16);
    return wrapping_mul(stepped, 4) / 5;
}

std::size_t cut_of(std::int32_t facing, std::int32_t aim_dy) {
    const std::size_t first = facing >= 0 ? CUT_RIGHT_DOWN : CUT_LEFT_DOWN;

    if (aim_dy < -LEVEL_BAND) {
        return first;
    }

    return first + (aim_dy > LEVEL_BAND ? 2 : 1);
}

}  // namespace

void enter_blow_torch(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    EntityBlock& entity = worm.entity.block;
    WormRecord& record = record_of(match, worm);
    record.turn_seconds = wrapping_add(record.turn_seconds, 3);
    record.teleports = wrapping_add(record.teleports, 5);
    // The launch's aim is worked out and not used; the torch's aim draws
    // nothing.
    const Fixed x =
        Fixed::from_raw(static_cast<std::int32_t>(static_cast<std::uint32_t>(entity.x.raw()) & 0xFFFF0000u));
    const Fixed y =
        Fixed::from_raw(static_cast<std::int32_t>(static_cast<std::uint32_t>(entity.y.raw()) & 0xFFFF0000u));
    static_cast<void>(move_to(match, delivery.self(), x, y));
    block.walk_start_x = x.raw();
    block.walk_cycle = 0;
    block.walk_phase = 0;
    reset_animation(worm.animation);
    queue_animation(worm.animation, TORCH_GLYPH, match);
    block.aim_shown = 0;
    block.tool_ms = wrapping_mul(weapon_settings<ToolSettings>(held_definition(worm, match)).tool_ms, 1000) / 1000;
    entity.settle_hold = match.settings.rules().settle_hold_until_released() ? -1 : 1;
}

void tick_blow_torch(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    WormBlock& block = worm.block;
    EntityBlock& entity = worm.entity.block;

    if (animation_frame(worm.animation).glyph != TORCH_GLYPH) {
        return;
    }

    const WeaponDef& weapon = held_definition(worm, match);
    const std::int32_t aim_dy = launch_aim(worm, weapon, match).dy.raw();
    block.walk_phase += BURN_STEP;
    const Fixed start_x = entity.x;
    const Fixed start_y = entity.y;
    set_animation_value(worm.animation, static_cast<std::int32_t>(block.walk_phase));
    const std::int32_t turns = static_cast<std::int32_t>(block.walk_phase) >> 16;
    if (turns != block.walk_cycle) {
        block.walk_start_x = start_x.raw();
        block.walk_cycle = turns;
    }

    const std::int32_t facing = block.facing;
    const std::int32_t along = wrapping_mul(static_cast<std::int32_t>(block.walk_phase & 0xFFFFu), facing);
    const Fixed x = Fixed::from_raw(wrapping_add(wrapping_mul(along, BURN_PIXELS), block.walk_start_x));
    const Fixed y = start_y + Fixed::from_raw(drop_of(Fixed::from_raw(aim_dy)));
    const TorchPush push = push_of(weapon, facing);
    const std::uint8_t control = match.setup.control_rules;
    std::uint32_t layers = STRUCK_LAYERS;
    if (control >= 2) {
        layers |= 0x20;
    }

    if (control >= 8) {
        layers |= 0x10;
    }

    // The dust is drawing.
    strike(delivery, Strike{.x = x + Fixed::from_raw(wrapping_mul(facing, STRIKE_AHEAD)),
                            .y = y,
                            .reach_x = STRIKE_REACH_X,
                            .reach_y = STRIKE_REACH_Y,
                            .damage = weapon_settings<ToolSettings>(weapon).damage,
                            .dx = push.dx,
                            .dy = push.dy,
                            .kind = PushKind::BLOW_TORCH,
                            .layers = layers,
                            .at_rest_only = true,
                            .hit_sound = ids::EffectSample::SIZZLE});
    cut_landscape(delivery, cut_of(facing, aim_dy), x.whole(), y.whole());
    // The worm moves into the tunnel against the landscape alone.
    const std::uint32_t saved = entity.collides_with;
    entity.collides_with = layer_bit(Layer::LANDSCAPE);
    const bool moved = move_to(match, self, x, y);
    entity.collides_with = saved;

    if (!moved) {
        set_state(worm, WormState::IDLE, delivery);
        return;
    }

    // A worm that could fall six pixels has burned out of the ground: it goes
    // back and stops.
    if (move_to(match, self, x, below(y, 6))) {
        static_cast<void>(move_to(match, self, start_x, start_y));
        set_state(worm, WormState::IDLE, delivery);
        return;
    }

    // Otherwise it sinks two pixels of whatever room there is below.
    if (move_to(match, self, x, below(y, 5))) {
        static_cast<void>(move_to(match, self, x, below(y, 3)));
    } else if (move_to(match, self, x, below(y, 4))) {
        static_cast<void>(move_to(match, self, x, below(y, 2)));
    } else if (move_to(match, self, x, below(y, 3))) {
        static_cast<void>(move_to(match, self, x, below(y, 1)));
    }

    block.tool_ms = math::wrapping_sub(block.tool_ms, FRAME_MS);

    if (block.tool_ms <= 0) {
        set_state(worm, WormState::IDLE, delivery);
    } else {
        record_worm_focus(match, worm);
    }
}

void leave_blow_torch(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    EntityBlock& entity = worm.entity.block;
    entity.settle_hold = 0;
    const Fixed x = entity.x;
    Fixed y = entity.y;
    if (find_collision_at(match, self, x, below(y, 6)) == NO_OBJECT) {
        return;
    }

    for (y = below(y, 1); find_collision_at(match, self, x, y) == NO_OBJECT; y = below(y, 1)) {
        entity.x = x;
        entity.y = y;
        entity.resting = std::min(entity.resting, 0);
    }

    reset_animation(worm.animation);
    queue_animation(worm.animation, aim_glyph(held_definition(worm, match)), worm.block.aim_angle, match);
    worm.block.probe_ground = 1;
}

}  // namespace wh::sim
