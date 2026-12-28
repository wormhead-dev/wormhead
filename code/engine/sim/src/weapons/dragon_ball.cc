// SPDX-License-Identifier: GPL-3.0-or-later
// A Dragon Ball (its handler): it flies across until it reaches
// something, the landscape or the end of its range, and bursts; past the
// map's sides it is gone.
#include <weapons/dragon_ball.hh>

#include <manager/turn.hh>
#include <match/camera.hh>
#include <match/object_random.hh>
#include <match/registry.hh>
#include <match/send.hh>
#include <teams/team_records.hh>
#include <turn/attack_binding.hh>
#include <turn/immediate_shots.hh>
#include <weapons/weapon_settings.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/line.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/push.hh>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::sim {

namespace {

constexpr std::int32_t HIT_PRIORITY = 5;

using math::Fixed;
using math::wrapping_mul;

// Its step across is six times the launch's speed.
constexpr std::int32_t STEP_SCALE = 6;
constexpr std::int32_t SPIN_STEP = 6553;
// It is gone 32 pixels past the map's sides.
constexpr std::int32_t PAST_SIDES = 0x200000;
// What it reaches: an entity within 4 pixels across and 20 down, of the
// worm layers, the mines, crates, gravestones and list 12, and from the
// control rules 2 and 8 the swinging and jumping worms.
constexpr std::int32_t REACH_ACROSS = 0x40000;
constexpr std::int32_t REACH_DOWN = 0x140000;
constexpr std::uint32_t REACHED_LAYERS = 0x21C0C;
constexpr std::int32_t PUSH_TENTHS = 10;
constexpr std::int32_t HELD_PHYSICS_FRAMES = 12;
// Its burst's puff: firehit.spr, the Fire Punch's.
constexpr std::uint32_t BURST_SPRITE = std::to_underlying(ids::Sprite::FIREHIT);

// The first entity it reaches takes its push; whether one did. Entities
// of a team its own team's phasing passes through are passed by.
bool reach(DragonBall& ball, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const DragonBallBlock& block = ball.block;
    const std::int32_t team = block.launch.team;
    const std::uint8_t rules = match.setup.control_rules;
    const std::uint32_t layers = REACHED_LAYERS | (rules >= 2 ? 0x20U : 0U) | (rules >= 8 ? 0x10U : 0U);
    for (std::size_t index = 0; index < match.world.entities.size(); ++index) {
        const ObjectId target = match.world.entities[index];
        const EntityBase* const entity = entity_of(match, target);
        if (entity == nullptr || ((1U << (std::to_underlying(entity->block.layer) & 31U)) & layers) == 0) {
            continue;
        }

        if (math::wrapping_abs(math::wrapping_sub(block.x.raw(), entity->block.x.raw())) >= REACH_ACROSS ||
            math::wrapping_abs(math::wrapping_sub(block.y.raw(), entity->block.y.raw())) >= REACH_DOWN) {
            continue;
        }

        if (team != 0) {
            if (const std::int32_t owner = owner_team(match, target); owner != 0) {
                const bool allied = alliance_of(match, static_cast<std::uint32_t>(owner)) ==
                                    alliance_of(match, static_cast<std::uint32_t>(team));
                if ((allied ? match.settings.friendly_phasing : match.settings.enemy_phasing) >= Phasing::ENTITIES) {
                    continue;
                }
            }
        }

        const ImmediateShotScope source(delivery.context(), delivery.self());
        const AttackBinding binding(match, static_cast<std::uint32_t>(block.launch.worm));
        const math::Angle angle{static_cast<std::uint16_t>(Fixed::from_int(block.degrees).raw() / 360)};
        const std::int32_t across = block.launch.speed_x.raw() < 0 ? -PUSH_TENTHS : PUSH_TENTHS;
        send_to(delivery, target,
                Push{.kind = PushKind::DRAGON_BALL,
                     .x = block.x,
                     .y = block.y,
                     .dx = wrapping_mul(block.strength, math::sine(angle).raw()) / across,
                     .dy = wrapping_mul(block.strength, math::cosine(angle).raw()) / -PUSH_TENTHS,
                     .damage = block.damage,
                     .team = team});
        // The hit's sound where the ball is, priority 5 (the step's sound queue
        // and the queued sound).
        queue_sound_at_point(delivery, block.x, block.y, static_cast<ids::EffectSample>(block.hit_sound & 0xFFFF),
                             HIT_PRIORITY);
        return true;
    }

    return false;
}

// Message FRAME.
void frame(DragonBall& ball, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    DragonBallBlock& block = ball.block;
    block.spin = math::wrapping_add(block.spin, SPIN_STEP);
    block.x += Fixed::from_raw(wrapping_mul(STEP_SCALE, block.launch.speed_x.raw()));

    if (block.range_ms != 0) {
        block.range_ms = math::wrapping_sub(block.range_ms, FRAME_MS);

        if (block.range_ms <= 0) {
            block.range_ms = 0;
        }
    }

    const bool bursts =
        block.range_ms == 0 || reach(ball, delivery) ||
        landscape_solid(match, static_cast<std::int16_t>(block.x.whole()), static_cast<std::int16_t>(block.y.whole()));
    if (bursts) {
        // Its puff where it bursts, as a strike's.
        delivery.emit(StrikePuffed{.x = block.x, .y = block.y, .sprite = BURST_SPRITE});
    } else if (block.x.raw() >= math::wrapping_sub(match.setup.map_left.raw(), PAST_SIDES) &&
               block.x.raw() <= math::wrapping_add(match.setup.map_right.raw(), PAST_SIDES)) {
        record_focus(match, block.x, block.y, FocusReason::WEAPON);
        hold_physics(match, HELD_PHYSICS_FRAMES);
        return;
    }

    // When it goes: it leaves the match.
    match.objects.remove(delivery.self());
}

}  // namespace

void throw_dragon_ball(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch) {
    MatchState& match = delivery.context();
    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);
    if (owner == NO_OBJECT) {
        match.unported.note("a Dragon Ball without its launcher");
        return;
    }

    DragonBall ball{};
    DragonBallBlock& block = ball.block;
    // The weapon's settings from its options on.
    const DragonBallSettings settings = weapon_settings<DragonBallSettings>(weapon);
    block.options = settings.options;
    block.hit_sound = settings.hit_sound;
    block.sprite = settings.sprite;
    block.damage = settings.damage;
    block.degrees = settings.degrees;
    block.strength = settings.strength;
    block.range_ms = settings.range_ms;
    block.launch = launch;
    block.x = launch.x;
    block.y = launch.y;
    const ObjectId id = add_object(match, owner, ball);
    keep_immediate_shot_object(match, id);
    hold_physics(match, HELD_PHYSICS_FRAMES);
}

void receive(DragonBall& ball, const Message& message, MatchDelivery& delivery) {
    // Its sprite (message RENDER) is drawing; it takes no other message.
    if (message.id == MessageId::FRAME) {
        frame(ball, delivery);
    }
}

}  // namespace wh::sim
