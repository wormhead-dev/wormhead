// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::LightSources -- the lights WORMHEAD's lighting
// shows, which WA.exe never draws: a flash where each explosion went off,
// fading over the steps after it, and the glow of each fire, flickering. It
// is render-only: it reads the match and the step's explosions and never
// writes them, and it draws no record, so the frames WA.exe draws are
// untouched. Its flicker counts the steps it has seen since the start or
// reload, so a replay lights the same way every time.
#pragma once

#include <wh/assets/pictures/rgb.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/events/explosion_effects.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>
#include <vector>

namespace wh::renderer::match_view {

// A light in the match's world, in whole pixels: its centre, how far its
// light reaches, its colour and its strength in 256ths.
struct SceneLight {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t radius = 0;
    assets::Rgb colour{};
    std::uint32_t strength = 0;

    friend bool operator==(const SceneLight&, const SceneLight&) = default;
};

// How an explosion's flash looks: it reaches `reach_per_strength` pixels per
// point of the blast's strength, between `least_radius` and `most_radius`,
// and fades evenly from whole to nothing over `steps` steps.
struct FlashLook {
    std::int32_t reach_per_strength = 3;
    std::int32_t least_radius = 32;
    std::int32_t most_radius = 400;
    std::int32_t steps = 12;
    assets::Rgb colour{.red = 255, .green = 208, .blue = 136};
};

// How a fire glows: `radius` pixels, at `strength` 256ths and up to
// `flicker` more, picked each step.
struct FireGlow {
    std::int32_t radius = 40;
    std::uint32_t strength = 144;
    std::uint32_t flicker = 64;
    assets::Rgb colour{.red = 255, .green = 144, .blue = 48};
};

class LightSources {
public:
    LightSources() = default;

    explicit LightSources(const FlashLook& flash, const FireGlow& fire) : flash_(flash), fire_(fire) {}

    // An explosion of the step in progress (message 28 or 118, whatever the
    // landscape's detail).
    void exploded(const sim::ExplosionEffects& blast);

    // After each step: the flashes fade a step, those gone out are left, and
    // the step's explosions start theirs.
    void after_step();

    // The lights now: the flashes, newest first, then the match's fires in
    // its order, their places following the fires as they are drawn at
    // `between_steps` (0..1) of the way to the next step.
    [[nodiscard]] std::vector<SceneLight> lights(const sim::MatchState& match, math::Fixed between_steps = {}) const;

    // The match starts over (the instant replay's reload): no flash is lit,
    // no explosion waits and the steps' flicker starts over.
    void clear();

private:
    struct Flash {
        std::int32_t x = 0;
        std::int32_t y = 0;
        std::int32_t radius = 0;
        std::int32_t left = 0;
    };

    FlashLook flash_{};
    FireGlow fire_{};
    std::vector<Flash> flashes_;
    std::vector<sim::ExplosionEffects> blasts_;
    std::uint32_t steps_ = 0;
};

}  // namespace wh::renderer::match_view
