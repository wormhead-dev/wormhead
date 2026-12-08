// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/weapons/projectile_binding.hh>

#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/objects/object_view.hh>
#include <wh/renderer/match_view/objects/objects_binding.hh>
#include <wh/sim/state/shot_looks.hh>

#include <cstdint>

namespace wh::renderer::match_view {

bool projectile_drawn_ahead(const sim::Projectile& shot) {
    const sim::EntityBlock& block = shot.entity.block;
    return (block.targetable != 0 && block.settle_hold == 0) || shot.block.phase == sim::WalkPhase::FLYING;
}

std::int32_t projectile_lean(const sim::Projectile& shot, const sim::EntityBlock& drawn, math::Fixed view_x) {
    if (shot.block.phase == sim::WalkPhase::WALKING) {
        return 0;
    }

    return math::wrapping_sub(view_x.raw(), drawn.x.raw());
}

std::int32_t first_projectile_phase(const sim::Projectile& shot) {
    constexpr std::int32_t PLACE_DIVISOR = 25;
    constexpr std::uint32_t WORD = 0xFFFF;
    const sim::LaunchParams& launch = shot.block.launch;
    const std::int32_t place = math::wrapping_add(launch.x.raw(), launch.y.raw()) / PLACE_DIVISOR;
    const std::int32_t sum = math::wrapping_add(math::wrapping_add(place, launch.speed_y.raw()), launch.speed_x.raw());
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(sum) & WORD);
}

void spin_projectile(ProjectileLook& look, const sim::ShotSpun& spun) {
    look.phase = math::wrapping_add(spun.from_zero ? 0 : look.phase, spun.turn);
}

void roll_projectile(ProjectileLook& look, const sim::Projectile& shot) {
    constexpr std::int32_t SPEED_SHARE = 100;
    constexpr std::int32_t LEAST_ROLL = 0xCCC;
    constexpr std::uint32_t WORD = 0xFFFF;
    const sim::ProjectileBlock& block = shot.block;
    const sim::EntityBlock& entity = shot.entity.block;
    const std::int32_t mode = block.homing_started != 0 ? block.shot.friction_percent : block.shot.spin_mode;
    if (static_cast<ShotSpin>(mode) != ShotSpin::ROLL) {
        return;
    }

    if (block.shot.flight == sim::Flight::WALKING && (entity.drowned != 0 || block.phase == sim::WalkPhase::FLYING)) {
        return;
    }

    const std::int32_t rolled = math::wrapping_abs(entity.speed_x.raw()) / SPEED_SHARE;
    look.phase = static_cast<std::int32_t>(
        static_cast<std::uint32_t>(math::wrapping_add(math::wrapping_add(rolled, look.phase), LEAST_ROLL)) & WORD);
}

// What a shot's drawing reads.
ProjectileScene projectile_scene(const sim::MatchState& match, const sim::Projectile& shot,
                                 const sim::EntityBlock& drawn, const HudLook& look, const ObjectLabels& labels) {
    const sim::ProjectileBlock& block = shot.block;
    const sim::ShotConfig& config = block.shot;
    return {.x = drawn.x,
            .y = drawn.y,
            .speed_x = drawn.speed_x,
            .speed_y = drawn.speed_y,
            .angle = static_cast<std::int32_t>(drawn.angle),
            .spin = drawn.spin,
            .targetable = drawn.targetable != 0,
            .settle_hold = drawn.settle_hold != 0,
            .drowned = drawn.drowned != 0,
            .halve_impulse = drawn.halve_impulse != 0,
            .handle = object_handle(match, block.handle_slot),
            .direction = block.direction,
            .look = {.sprite = config.sprite, .spin = static_cast<ShotSpin>(config.spin_mode)},
            .homing_look = {.sprite = sim::homing_look(config).sprite,
                            .spin = static_cast<ShotSpin>(sim::homing_look(config).spin)},
            .homing_started = block.homing_started != 0,
            .flight = config.flight,
            .fuse_left_ms = block.fuse_left_ms,
            .fuse_ms = config.fuse_ms,
            .fuse_shown_ms = config.fuse_shown_ms,
            .walk_phase = block.phase,
            .heading = block.heading,
            .walk_sprites = sim::walk_sprites(config),
            .walk_lift = sim::walk_lift(config),
            .alternate = block.gas_released != 0,
            .alternate_sprite = config.alternate_sprite,
            .digging = block.dig_frames != 0,
            .dig_sprites = sim::dig_sprites(config),
            .between_frames = look.between_steps,
            .frame = match.data.frame.frame,
            .water_level = match.data.frame.water_level,
            .frame_count = look.frames_shown,
            .fuse_labels = labels_shown(labels) && labels.precise,
            .background = hud_colour(look, HudColour::BACKGROUND),
            .border = hud_colour(look, HudColour::TEXT_BORDER),
            .highlight = hud_colour(look, HudColour::HIGHLIGHT)};
}

bool projectile_pointed_at(const sim::Projectile& shot) { return shot.block.drowned_handled == 0; }

// What the shot's pointer reads.
ProjectilePointerScene projectile_pointer_scene(const sim::MatchState& match, const sim::Projectile& shot,
                                                const sim::EntityBlock& drawn, const sim::SettingsBlock& settings,
                                                const HudLook& look) {
    const std::int32_t team = shot.block.launch.team;
    return {.x = drawn.x,
            .y = drawn.y,
            .speed_x = drawn.speed_x,
            .speed_y = drawn.speed_y,
            .handle = object_handle(match, shot.block.handle_slot),
            .team = team,
            .team_marker = team != 0 ? team_colour(settings, team) : 0,
            .map_left = match.setup.map_left,
            .map_right = match.setup.map_right,
            .map_top = match.setup.map_top,
            .logic_version = match.settings.logic_version,
            .background = hud_colour(look, HudColour::BACKGROUND),
            .border = hud_colour(look, HudColour::TEXT_BORDER)};
}

}  // namespace wh::renderer::match_view
