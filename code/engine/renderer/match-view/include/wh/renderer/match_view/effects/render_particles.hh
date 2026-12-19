// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::RenderParticles -- the particles WORMHEAD's
// effects draw, which WA.exe never draws: embers and dust thrown by each
// explosion, embers rising from the fires, and drops thrown up where something
// enters the water. They are render-only: they read the match and its
// events and never write them, and they draw no record, so the frames WA.exe
// draws are untouched. Their randomness is their own generator's, seeded from
// the match seed through a fixed mix and never a draw of the match's
// generators, and they move by the match's steps, so a recording throws the
// same particles every time it is played.
#pragma once

#include <wh/assets/pictures/rgb.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/stage/object_id.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::renderer::match_view {

// A particle in the match's world: its centre in 16ths of a pixel, its radius
// in pixels, its colour, its strength in 256ths, and whether its light adds
// to what is under it (or it is drawn over it).
struct SceneParticle {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t radius = 1;
    assets::Rgb colour{};
    std::uint32_t strength = 0;
    bool glows = false;

    friend bool operator==(const SceneParticle&, const SceneParticle&) = default;
};

// The particles kept at once; the oldest go first.
inline constexpr std::size_t MOST_SCENE_PARTICLES = 256;

class RenderParticles {
public:
    explicit RenderParticles(std::uint32_t match_seed);

    // What the match told during the step in progress: its explosions, and
    // its splashes (the SPLASH sound queued where it was heard from).
    void on_event(const sim::MatchEvent& event);

    // After each step: the particles move a step and age, those gone are left
    // (a drop when it falls back into the water), the step's explosions and
    // splashes throw theirs, and each fire may send an ember up.
    void after_step(const sim::MatchState& match);

    // The particles now, oldest first, `between_steps` (0..1) of the way to
    // where the next step moves them.
    [[nodiscard]] std::vector<SceneParticle> particles(math::Fixed between_steps) const;

    // The match starts over (the instant replay's reload): none is left,
    // nothing waits to be thrown, and the generator starts over from the
    // match seed.
    void clear();

private:
    enum class Kind : std::uint8_t {
        EMBER,
        DUST,
        DROP,
    };

    // In 256ths of a pixel, and 256ths of a pixel a step.
    struct Moving {
        Kind kind = Kind::EMBER;
        std::int32_t x = 0;
        std::int32_t y = 0;
        std::int32_t speed_x = 0;
        std::int32_t speed_y = 0;
        std::int32_t radius = 1;
        std::int32_t left = 0;
        std::int32_t life = 1;
    };

    struct Splash {
        math::Fixed x{};
        math::Fixed y{};
        sim::ObjectId object{};
    };

    [[nodiscard]] std::uint32_t next();
    // A draw from `least` to `most`, both included.
    [[nodiscard]] std::int32_t between(std::int32_t least, std::int32_t most);
    void thrown(const sim::ExplosionEffects& blast);
    void splashed(const Splash& splash, std::int32_t water_line);
    void add(const Moving& moving);

    std::uint32_t seed_ = 0;
    std::uint32_t state_ = 0;
    std::vector<Moving> moving_;
    std::vector<sim::ExplosionEffects> blasts_;
    std::vector<Splash> splashes_;
};

}  // namespace wh::renderer::match_view
