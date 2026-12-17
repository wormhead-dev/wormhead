// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_drill.hh>

#include <match/camera.hh>
#include <match/draws.hh>
#include <match/realtime.hh>
#include <teams/team_records.hh>
#include <weapons/melee.hh>
#include <weapons/weapon_settings.hh>
#include <world/collision.hh>
#include <world/crater.hh>
#include <world/entity_sound.hh>
#include <world/physics.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_sound.hh>

#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/frame_rate.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t DRILL_GLYPH = 361;
// Five times in sixteen a frame the drill bites, at a point jittered three
// sixteenths of a pixel each way across and up to a pixel down, two pixels
// behind the worm's facing.
constexpr std::uint32_t BITE_BITS = 0xF0000;
constexpr std::uint32_t BITE_BELOW = 0x50000;
constexpr std::int32_t JITTER_SCALE = 3;
constexpr std::int32_t BEHIND_SHIFT = 17;
constexpr std::size_t BITE_CUT = 2;
// The strike: 16 pixels each way, push kind 2.
constexpr std::int32_t STRIKE_REACH = 0x100000;
// The drill's loop is heard while something is 8 pixels below the bite.
constexpr std::int32_t GROUND_BELOW = 0x80000;
constexpr std::uint32_t STRUCK_LAYERS = 0x21C4C;
constexpr std::uint32_t PUSH_LEFT_BIT = 0x100;

const WeaponDef& held_definition(const Worm& worm, const MatchState& match) {
    const std::uint32_t kind = worm.block.weapon;
    return match.setup.weapons[kind < WEAPON_COUNT ? kind : 0];
}

}  // namespace

void enter_drill(Worm& worm, MatchState& match) {
    WormRecord& record = record_of(match, worm);
    record.teleports = wrapping_add(record.teleports, 3);
    reset_animation(worm.animation);
    queue_animation(worm.animation, DRILL_GLYPH, match);
    worm.block.tool_ms = wrapping_mul(1000, weapon_settings<ToolSettings>(held_definition(worm, match)).tool_ms) / 1000;
    EntityBlock& entity = worm.entity.block;

    // From logic version 53 a worm at rest is given the least speed down, so
    // that the physics takes it.
    if (match.settings.rules().drill_starts_falling() && !physically_active(entity)) {
        entity.speed_x = {};
        entity.speed_y = Fixed::from_raw(1);
    }
}

void tick_drill(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const EntityBlock& entity = worm.entity.block;
    // Unless the worm's ACTION slot holds a sound, the drill's loop starts
    // there, silent; at the frame's end its level follows the ground.
    restart_action(worm, delivery, ids::EffectSample::DRILL, true, true, 0);
    record_worm_focus(match, worm);
    block.tool_ms = wrapping_sub(block.tool_ms, FRAME_MS);
    std::int32_t x = entity.x.raw();
    const std::int32_t y = entity.y.raw();
    std::int32_t ground_y = y;
    bool bites = (draw_team_random(match, worm.block.team) & BITE_BITS) < BITE_BELOW;

    // The physics asks for a bite at once (-1) when the drilling worm runs
    // into something (worm_physics.cc).
    if (block.last_hit_frame < 0) {
        block.last_hit_frame = 0;
        bites = true;
    }

    const std::int32_t carried = match.settings.drill_push_carries_speed ? entity.speed_x.raw() : 0;

    if (bites) {
        const auto across = static_cast<std::int32_t>(draw_team_random(match, worm.block.team) & 0xFFFF) - 0x8000;
        x = wrapping_sub(wrapping_add(x, wrapping_mul(JITTER_SCALE, across)),
                         static_cast<std::int32_t>(static_cast<std::uint32_t>(block.facing) << BEHIND_SHIFT));
        const std::int32_t bite_y =
            wrapping_add(static_cast<std::int32_t>(draw_team_random(match, worm.block.team) & 0xFFFF), y);
        ground_y = bite_y;
        cut_landscape(delivery, BITE_CUT, x >> 16, bite_y >> 16);
        // The push along the weapon's angle (in degrees) at its strength
        // in tenths, across one way or the other at random.
        const ToolSettings drill = weapon_settings<ToolSettings>(held_definition(worm, match));
        const std::int32_t strength = drill.strength;
        const math::Angle angle{static_cast<std::uint16_t>(Fixed::from_int(drill.degrees).raw() / 360)};
        const std::int32_t way = (draw_team_random(match, worm.block.team) & PUSH_LEFT_BIT) != 0 ? -1 : 1;
        const std::uint8_t control = match.setup.control_rules;
        const std::uint32_t layers = (control >= 8 ? 0x10U : 0U) | (control >= 3 ? 0x20U : 0U) | STRUCK_LAYERS;
        const bool struck = strike(
            delivery,
            Strike{.x = Fixed::from_raw(x),
                   .y = Fixed::from_raw(bite_y),
                   .reach_x = STRIKE_REACH,
                   .reach_y = STRIKE_REACH,
                   .damage = drill.damage,
                   .dx = wrapping_add(carried, wrapping_mul(wrapping_mul(strength, math::sine(angle).raw()) / 10, way)),
                   .dy = wrapping_mul(strength, math::cosine(angle).raw()) / -10,
                   .kind = PushKind::DRILL,
                   .layers = layers,
                   .at_rest_only = true,
                   .hit_sound = ids::EffectSample::DRILL_IMPACT});
        if (struck) {
            worm.block.last_hit_frame = static_cast<std::int32_t>(match.data.frame.frame);
        }
    }

    // The loop is heard while the worm's shape 8 pixels below the bite
    // (below the worm when it did not bite) meets something, silent
    // otherwise. WA.exe tests only while the ACTION slot holds a handle,
    // which with a sound device it always does here (the restart above
    // leaves a handle or -1); the test works the collision cache out again.
    const bool on_ground = find_collision_at(match, delivery.self(), Fixed::from_raw(x),
                                             Fixed::from_raw(wrapping_add(ground_y, GROUND_BELOW))) != NO_OBJECT;
    delivery.emit(SoundLevelSet{.slot = worm_slot(delivery.self(), WormSound::ACTION),
                                .volume = Fixed::from_raw(on_ground ? UNIT_SOUND : 0)});

    if (worm.block.tool_ms <= 0) {
        set_state(worm, WormState::IDLE, delivery);
    }
}

}  // namespace wh::sim
