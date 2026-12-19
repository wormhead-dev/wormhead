// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/effects/light_sources.hh>

#include <wh/renderer/match_view/hud/hud_binding.hh>
#include <wh/renderer/match_view/objects/objects.hh>
#include <wh/renderer/match_view/objects/objects_binding.hh>

#include <algorithm>
#include <cstdint>
#include <ranges>
#include <utility>
#include <variant>

namespace wh::renderer::match_view {

namespace {

// A step's flicker for the fire `id`: an integer mix of the two, the same on
// every replay.
std::uint32_t flicker_bits(std::uint32_t id, std::uint32_t step) {
    constexpr std::uint32_t GOLDEN = 0x9E3779B1U;
    constexpr std::uint32_t STIR = 0x85EBCA6BU;
    constexpr std::uint32_t SPREAD = 0x2C1B3C6DU;
    constexpr std::uint32_t FIRST_SHIFT = 15;
    constexpr std::uint32_t SECOND_SHIFT = 12;
    std::uint32_t bits = (id * GOLDEN) ^ (step * STIR);
    bits ^= bits >> FIRST_SHIFT;
    bits *= SPREAD;
    bits ^= bits >> SECOND_SHIFT;
    return bits;
}

}  // namespace

void LightSources::exploded(const sim::ExplosionEffects& blast) { blasts_.push_back(blast); }

void LightSources::after_step() {
    const std::vector<sim::ExplosionEffects> blasts = std::exchange(blasts_, {});
    ++steps_;

    for (Flash& flash : flashes_) {
        --flash.left;
    }

    std::erase_if(flashes_, [](const Flash& flash) { return flash.left <= 0; });

    if (flash_.steps <= 0) {
        return;
    }

    for (const sim::ExplosionEffects& blast : blasts) {
        const std::int64_t reach = static_cast<std::int64_t>(blast.blast.strength) * flash_.reach_per_strength;
        const auto radius = static_cast<std::int32_t>(
            std::clamp<std::int64_t>(reach, flash_.least_radius, std::max(flash_.least_radius, flash_.most_radius)));
        flashes_.push_back(
            Flash{.x = blast.blast.x.whole(), .y = blast.blast.y.whole(), .radius = radius, .left = flash_.steps});
    }
}

std::vector<SceneLight> LightSources::lights(const sim::MatchState& match, math::Fixed between_steps) const {
    constexpr std::uint32_t WHOLE = 256;
    std::vector<SceneLight> shown;

    for (const Flash& flash : flashes_ | std::views::reverse) {
        shown.push_back(SceneLight{
            .x = flash.x,
            .y = flash.y,
            .radius = flash.radius,
            .colour = flash_.colour,
            .strength = (WHOLE * static_cast<std::uint32_t>(flash.left)) / static_cast<std::uint32_t>(flash_.steps)});
    }

    for (const auto& node : match.objects) {
        const auto* fire = std::get_if<sim::Fire>(&node.kind);
        if (node.removed || fire == nullptr) {
            continue;
        }

        const HudLook look{.between_steps = between_steps.raw()};
        const FirePlace place = fire_place(fire_scene(match, *fire, look));
        const std::uint64_t range = std::uint64_t{fire_.flicker} + 1;
        const std::uint64_t extra = flicker_bits(node.id.value, steps_) % range;
        const auto strength = std::min<std::uint64_t>(fire_.strength + extra, WHOLE);
        shown.push_back(SceneLight{.x = place.x.whole(),
                                   .y = place.y.whole(),
                                   .radius = fire_.radius,
                                   .colour = fire_.colour,
                                   .strength = static_cast<std::uint32_t>(strength)});
    }

    return shown;
}

void LightSources::clear() {
    flashes_.clear();
    blasts_.clear();
    steps_ = 0;
}

}  // namespace wh::renderer::match_view
