// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/world/landscape_binding.hh>

#include <wh/math/wrapping.hh>

#include <variant>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;

// The floor sits 160 pixels below the water, at least 768 (0x300 << 16) under
// the map's top; from logic version 287 a floor whose whole part plus 40
// reaches 0x8000 is pinned.
constexpr std::int32_t FLOOR_BELOW_WATER = 160;
constexpr std::int32_t FLOOR_BELOW_TOP = 0x3000000;
constexpr std::int32_t FLOOR_SPAWN_MARGIN = 40;
constexpr std::int32_t FLOOR_LIMIT = 0x8000;
constexpr std::int32_t PINNED_FLOOR = 0x7FD70000;

}  // namespace

const sim::LandscapeEntity* find_landscape(const sim::MatchState& match) {
    for (const auto& node : match.objects) {
        if (const auto* landscape = std::get_if<sim::LandscapeEntity>(&node.kind); landscape && !node.removed) {
            return landscape;
        }
    }

    return nullptr;
}

// The camera's floor.
Fixed camera_floor(const sim::MatchState& match) {
    const std::int32_t below_water =
        Fixed::from_int(math::wrapping_add(match.data.frame.water_level, FLOOR_BELOW_WATER)).raw();
    const std::int32_t below_top = math::wrapping_add(match.setup.map_top.raw(), FLOOR_BELOW_TOP);
    const std::int32_t floor = below_water <= below_top ? below_top : below_water;
    if (match.settings.rules().spawn_floor_capped() && (floor >> 16) + FLOOR_SPAWN_MARGIN >= FLOOR_LIMIT) {
        return Fixed::from_raw(PINNED_FLOOR);
    }

    return Fixed::from_raw(floor);
}

// What the landscape entity's setup reads from the match.
LandscapeViewSetup landscape_view_setup(const sim::MatchState& match,
                                        std::span<const std::uint8_t> sky_gradient_column) {
    return {.has_display = match.setup.has_display,
            .has_border = match.setup.has_border,
            .map_left = match.setup.map_left,
            .map_right = match.setup.map_right,
            .water_line = match.data.frame.water_level,
            .sky_gradient_column = sky_gradient_column};
}

// What the landscape entity's message PRESENTATION reads.
LandscapeTick landscape_tick(const sim::MatchState& match, const sim::LandscapeEntity& landscape,
                             const LandscapeLook& look) {
    return {.wind = landscape.block.wind,
            .map_width = static_cast<std::int32_t>(landscape.block.map_width),
            .replaying = match.transient.sync.replaying != 0,
            .detail = look.detail,
            .water_line = match.data.frame.water_level,
            .bubble_line = match.data.frame.lowest_spawn_y,
            .map_left = match.setup.map_left,
            .map_right = match.setup.map_right};
}

// What the landscape's drawing reads.
LandscapeScene landscape_scene(const sim::MatchState& match, const sim::LandscapeEntity& landscape,
                               const LandscapeView& view, const LandscapeLook& look, std::int32_t between_steps) {
    return {.land_x = landscape.entity.block.x,
            .land_y = landscape.entity.block.y,
            .map_width = static_cast<std::int32_t>(landscape.block.map_width),
            .wave_phase = view.wave_phase,
            .sky_bands = view.sky_bands,
            .sky_band_count = view.sky_band_count,
            .water_line = match.data.frame.water_level,
            .between_steps = between_steps,
            .detail = look.detail,
            .sky_gradient = look.sky_gradient,
            .map_left = match.setup.map_left,
            .map_right = match.setup.map_right,
            .map_top = match.setup.map_top,
            .map_bottom = camera_floor(match),
            .map_height = match.setup.map_height,
            .backdrop_colour = look.backdrop_colour,
            .water_colour = look.water_colour,
            .sky_in_bands = look.sky_in_bands,
            .sky_fixed = look.sky_fixed,
            .transparent_capture = look.transparent_capture};
}

// What the debris push reads, as the explosion's handler passes it.
DebrisBlast debris_blast(const sim::MatchState& match, const sim::ExplosionEffects& effects, const LandscapeLook& look,
                         const renderer::Camera& camera) {
    return {.radius = effects.blast.strength,
            .x = effects.blast.x,
            .y = effects.blast.y,
            .parallax_depth = look.debris_parallax,
            .camera = camera,
            .logic_version = match.settings.logic_version};
}

}  // namespace wh::renderer::match_view
