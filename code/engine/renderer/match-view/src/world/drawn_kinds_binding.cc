// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/world/drawn_kinds_binding.hh>

#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/objects/objects_binding.hh>

#include <cstdint>

namespace wh::renderer::match_view {

namespace {}  // namespace

ArrowScene arrow_scene(const sim::MatchState& match, const sim::Arrow& arrow, const sim::EntityBlock& drawn) {
    return {.x = drawn.x,
            .y = drawn.y,
            .handle = object_handle(match, arrow.block.handle_slot),
            .under_water = drawn.drowned != 0 || drawn.halve_impulse != 0,
            .angle = arrow.block.heading};
}

ScatterRing gas_cloud_ring(const sim::MatchState& match, const sim::GasCloud& cloud) {
    const sim::GasCloudBlock& block = cloud.block;
    return {.x = block.x,
            .y = block.y,
            .speed_x = block.speed_x,
            .speed_y = block.speed_y,
            .age = block.age,
            .age_step = block.ageing,
            .sprite = static_cast<std::uint32_t>(block.sprite),
            // Its place among the rings (the frame it started).
            .key = renderer::SortKey{block.sprite_frame},
            .lift = block.rise,
            // The rise comes first by the rules.
            .lift_first = match.settings.rules().gas_rises_first()};
}

ClusterDropScene air_strike_carrier(const sim::AirStrike& strike, std::int32_t between_steps) {
    const sim::AirStrikeBlock& block = strike.block;
    return {.x = block.x,
            .y = block.y,
            .time = block.age,
            .sprite = static_cast<std::uint32_t>(block.weapon.one_by_one),
            .spacing = block.weapon.spacing,
            .heading = block.launch.speed_x.raw(),
            .between_frames = between_steps};
}

LevelFlyerScene dragon_ball_flyer(const sim::DragonBall& ball, std::int32_t between_steps) {
    const sim::DragonBallBlock& block = ball.block;
    return {.x = block.x,
            .y = block.y,
            .spin = block.spin,
            .sprite = static_cast<std::uint32_t>(block.sprite),
            .speed = block.launch.speed_x.raw(),
            .between_frames = between_steps};
}

Decor decor_sprite(const sim::Decor& decor) {
    const sim::DecorBlock& block = decor.block;
    return {.key = renderer::SortKey{block.depth.raw()},
            .phase = block.frame,
            .sprite = static_cast<std::uint32_t>(block.sprite),
            .x = block.x,
            .y = block.y,
            .drift = block.drift,
            .wind = block.wind};
}

}  // namespace wh::renderer::match_view
