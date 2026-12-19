// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::LightSources: an explosion's flash, its size by the
// blast's strength and its fading over the steps, the fires' flickering glow,
// and what the instant replay's reload leaves lit.
#include <wh/renderer/match_view/effects/light_sources.hh>
#include <wh/renderer/match_view/objects/objects.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

using wh::math::Fixed;
using wh::renderer::match_view::fire_place;
using wh::renderer::match_view::FireGlow;
using wh::renderer::match_view::FirePlace;
using wh::renderer::match_view::FireScene;
using wh::renderer::match_view::FlashLook;
using wh::renderer::match_view::LightSources;
using wh::renderer::match_view::SceneLight;

namespace {

namespace sim = wh::sim;

sim::ExplosionEffects blast(std::int32_t x, std::int32_t y, std::int32_t strength) {
    sim::ExplosionEffects effects{};
    effects.blast.x = Fixed::from_int(x);
    effects.blast.y = Fixed::from_int(y);
    effects.blast.strength = strength;
    return effects;
}

// The step's explosions, then its end.
void step(LightSources& sources, const std::vector<sim::ExplosionEffects>& blasts) {
    for (const sim::ExplosionEffects& effects : blasts) {
        sources.exploded(effects);
    }

    sources.after_step();
}

struct Fixture {
    std::unique_ptr<sim::MatchState> match = std::make_unique<sim::MatchState>();

    Fixture() { static_cast<void>(match->objects.add_root(sim::Manager{})); }

    sim::ObjectId fire(std::int32_t x, std::int32_t y) {
        sim::Fire lit{};
        lit.block.x = Fixed::from_int(x);
        lit.block.y = Fixed::from_int(y);
        return match->objects.add(match->objects.root(), lit);
    }
};

}  // namespace

TEST_CASE("an explosion flashes where it went off, as wide as its strength says, and fades over the steps",
          "[light-sources]") {
    const Fixture fixture;
    LightSources sources;
    CHECK(sources.lights(*fixture.match).empty());
    const std::vector<sim::ExplosionEffects> blasts{blast(100, 200, 50)};
    step(sources, blasts);
    const FlashLook look{};
    CHECK(sources.lights(*fixture.match) ==
          std::vector{SceneLight{.x = 100, .y = 200, .radius = 150, .colour = look.colour, .strength = 256}});
    // Each step takes a twelfth of it, and the twelfth step puts it out.
    sources.after_step();
    CHECK(sources.lights(*fixture.match).at(0).strength == 234);  // 256 * 11 / 12
    for (int step = 0; step < 10; ++step) {
        sources.after_step();
    }

    CHECK(sources.lights(*fixture.match).at(0).strength == 21);  // 256 / 12
    sources.after_step();
    CHECK(sources.lights(*fixture.match).empty());
}

TEST_CASE("a flash is never narrower or wider than its look allows, and the newest shows first", "[light-sources]") {
    const Fixture fixture;
    LightSources sources;
    const std::vector<sim::ExplosionEffects> blasts{blast(0, 0, 1), blast(5, 5, 1000), blast(9, 9, -40)};
    step(sources, blasts);
    const std::vector<SceneLight> lights = sources.lights(*fixture.match);
    REQUIRE(lights.size() == 3);
    CHECK(lights.at(0).radius == 32);
    CHECK(lights.at(1).radius == 400);
    CHECK(lights.at(2).radius == 32);
    CHECK(lights.at(0).x == 9);
    // A look that lasts no steps lights nothing; one whose most is under
    // its least is its least.
    LightSources none(FlashLook{.steps = 0}, FireGlow{});
    step(none, blasts);
    CHECK(none.lights(*fixture.match).empty());
    LightSources narrow(FlashLook{.least_radius = 20, .most_radius = 10}, FireGlow{});
    step(narrow, blasts);
    CHECK(narrow.lights(*fixture.match).at(0).radius == 20);
}

TEST_CASE("each fire glows where it is, flickering step by step the same way every time", "[light-sources]") {
    Fixture fixture;
    const sim::ObjectId first = fixture.fire(30, 40);
    static_cast<void>(fixture.fire(60, 70));
    LightSources sources;
    LightSources again;
    std::vector<std::uint32_t> strengths;

    for (int step = 0; step < 50; ++step) {
        sources.after_step();
        again.after_step();
        const std::vector<SceneLight> lights = sources.lights(*fixture.match);
        REQUIRE(lights.size() == 2);
        CHECK(lights == again.lights(*fixture.match));
        CHECK(lights.at(0).x == 30);
        CHECK(lights.at(1).y == 70);
        CHECK(lights.at(0).radius == 40);
        CHECK(lights.at(0).strength >= 80);
        CHECK(lights.at(0).strength <= 128);
        strengths.push_back(lights.at(0).strength);
    }

    std::ranges::sort(strengths);
    CHECK(strengths.front() != strengths.back());
    // A fire gone from the match no longer glows; a glow with no flicker
    // is steady.
    fixture.match->objects.remove(first);
    CHECK(sources.lights(*fixture.match).size() == 1);
    LightSources steady(FlashLook{}, FireGlow{.flicker = 0});
    steady.after_step();
    CHECK(steady.lights(*fixture.match).at(0).strength == 80);

    constexpr auto MAXIMUM = std::numeric_limits<std::uint32_t>::max();
    LightSources bright(FlashLook{}, FireGlow{.strength = MAXIMUM, .flicker = MAXIMUM});
    CHECK(bright.lights(*fixture.match).at(0).strength == 256);
}

TEST_CASE("the instant replay's reload puts every flash out", "[light-sources]") {
    const Fixture fixture;
    LightSources sources;
    const std::vector<sim::ExplosionEffects> blasts{blast(1, 2, 50)};
    step(sources, blasts);
    sources.clear();
    CHECK(sources.lights(*fixture.match).empty());
    // An explosion of the step the reload cut short is gone too.
    sources.exploded(blasts.front());
    sources.clear();
    sources.after_step();
    CHECK(sources.lights(*fixture.match).empty());
}

TEST_CASE("a fire's light follows its drawn place between steps, and the reload starts its flicker over",
          "[light-sources]") {
    Fixture fixture;
    const sim::ObjectId lit = fixture.fire(30, 40);
    sim::Fire& fire = fixture.match->objects.get<sim::Fire>(lit);
    fire.block.speed_x = Fixed::from_int(2);
    fire.block.jitter_x = Fixed::from_int(6).raw();
    fixture.match->world.water.wind = Fixed::from_int(4).raw();
    LightSources sources;
    sources.after_step();
    const SceneLight steady = sources.lights(*fixture.match).front();
    const Fixed half = Fixed::from_raw(0x8000);
    const FireScene scene{.x = fire.block.x,
                          .y = fire.block.y,
                          .speed_x = fire.block.speed_x,
                          .speed_y = fire.block.speed_y,
                          .heat = fire.block.heat,
                          .flicker = fire.block.flicker,
                          .jitter_x = Fixed::from_raw(fire.block.jitter_x),
                          .jitter_y = Fixed::from_raw(fire.block.jitter_y),
                          .blown = fire.block.blown != 0,
                          .key = static_cast<std::int32_t>(fire.sprite_key),
                          .wind = Fixed::from_raw(fixture.match->world.water.wind),
                          .gravity = Fixed::from_raw(fixture.match->world.water.gravity),
                          .between_frames = half.raw()};
    const FirePlace place = fire_place(scene);
    const SceneLight between = sources.lights(*fixture.match, half).front();
    CHECK(between.x == place.x.whole());
    CHECK(between.y == place.y.whole());
    CHECK(between.x != steady.x);

    sources.after_step();
    sources.after_step();
    sources.clear();
    LightSources fresh;
    for (int step = 0; step < 10; ++step) {
        sources.after_step();
        fresh.after_step();
        CHECK(sources.lights(*fixture.match).front().strength == fresh.lights(*fixture.match).front().strength);
    }
}
