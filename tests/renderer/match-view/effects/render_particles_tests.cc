// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::RenderParticles: what an explosion, a splash and a
// fire throw, how the particles move, age and go, their own generator from the
// match seed, their limit, and what the instant replay's reload leaves.
#include <wh/renderer/match_view/effects/render_particles.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <ranges>
#include <variant>
#include <vector>

using wh::ids::EffectSample;
using wh::ids::SpeechLine;
using wh::math::Fixed;
using wh::renderer::match_view::MOST_SCENE_PARTICLES;
using wh::renderer::match_view::RenderParticles;
using wh::renderer::match_view::SceneParticle;

namespace {

namespace sim = wh::sim;

sim::ExplosionEffects blast(std::int32_t x, std::int32_t y, std::int32_t strength, std::int32_t crater = 20) {
    sim::ExplosionEffects effects{};
    effects.blast.x = Fixed::from_int(x);
    effects.blast.y = Fixed::from_int(y);
    effects.blast.strength = strength;
    effects.crater_radius = crater;
    return effects;
}

sim::SoundQueued heard(wh::ids::Sound sound, sim::Heard from, std::int32_t x, std::int32_t y) {
    return {.sound = sound, .source = {.from = from, .x = Fixed::from_int(x), .y = Fixed::from_int(y)}};
}

struct Fixture {
    std::unique_ptr<sim::MatchState> match = std::make_unique<sim::MatchState>();

    Fixture() {
        static_cast<void>(match->objects.add_root(sim::Manager{}));
        match->data.frame.water_level = 300;
    }

    sim::ObjectId fire(std::int32_t x, std::int32_t y) {
        sim::Fire lit{};
        lit.block.x = Fixed::from_int(x);
        lit.block.y = Fixed::from_int(y);
        return match->objects.add(match->objects.root(), lit);
    }

    void steps(RenderParticles& particles, int count) const {
        for (int step = 0; step < count; ++step) {
            particles.after_step(*match);
        }
    }
};

std::size_t glowing(const std::vector<SceneParticle>& shown) {
    return static_cast<std::size_t>(std::ranges::count_if(shown, [](const SceneParticle& one) { return one.glows; }));
}

}  // namespace

TEST_CASE("an explosion throws embers and dust as many as its strength says, from where it went off",
          "[render-particles]") {
    const Fixture fixture;
    RenderParticles particles(7);
    CHECK(particles.particles(Fixed{}).empty());
    particles.on_event(blast(100, 200, 50));
    CHECK(particles.particles(Fixed{}).empty());  // thrown at the step's end
    fixture.steps(particles, 1);
    const std::vector<SceneParticle> shown = particles.particles(Fixed{});
    // 50 / 4 embers, 50 / 6 puffs of dust.
    REQUIRE(shown.size() == 20);
    CHECK(glowing(shown) == 12);

    for (const SceneParticle& ember : shown | std::views::take(12)) {
        CHECK(ember.glows);
        CHECK(ember.x == 1600);
        CHECK(ember.y == 3200);
        CHECK(ember.strength == 256);
        CHECK(ember.colour == wh::assets::Rgb{.red = 255, .green = 224, .blue = 128});
        CHECK((ember.radius == 1 || ember.radius == 2));
    }

    // The dust is over the crater, half its radius each way.
    for (const SceneParticle& dust : shown | std::views::drop(12)) {
        CHECK_FALSE(dust.glows);
        CHECK(std::abs(dust.x - 1600) <= 160);
        CHECK(std::abs(dust.y - 3200) <= 160);
        CHECK(dust.strength == 112);
        CHECK((dust.radius >= 2 && dust.radius <= 4));
    }

    // Weak or strong, never fewer or more than the limits; a crater of
    // nothing or too much still throws.
    RenderParticles weak(7);
    weak.on_event(blast(0, 0, -40, 0));
    fixture.steps(weak, 1);
    CHECK(weak.particles(Fixed{}).size() == 5);
    RenderParticles strong(7);
    strong.on_event(blast(0, 0, 1 << 30, 1 << 30));
    fixture.steps(strong, 1);
    CHECK(strong.particles(Fixed{}).size() == 30);
}

TEST_CASE("the particles move between the steps, age, and are gone by the end of their lives", "[render-particles]") {
    const Fixture fixture;
    RenderParticles particles(7);
    particles.on_event(blast(100, 200, 50));
    fixture.steps(particles, 2);
    const std::vector<SceneParticle> now = particles.particles(Fixed{});
    const std::vector<SceneParticle> half = particles.particles(Fixed::from_raw(0x8000));
    const std::vector<SceneParticle> next = particles.particles(Fixed::from_raw(0x10000));
    const std::vector<SceneParticle> past = particles.particles(Fixed::from_raw(0x30000));
    REQUIRE(now.size() == 20);
    CHECK(past == next);  // held to the next step
    for (std::size_t index = 0; index < now.size(); ++index) {
        CHECK(std::min(now[index].x, next[index].x) <= half[index].x);
        CHECK(half[index].x <= std::max(now[index].x, next[index].x));
    }

    // The embers have risen; they fade as they cool.
    CHECK(std::ranges::all_of(now | std::views::take(12), [](const SceneParticle& ember) { return ember.y < 3200; }));
    fixture.steps(particles, 15);
    const std::vector<SceneParticle> older = particles.particles(Fixed{});
    REQUIRE(glowing(older) > 0);
    CHECK(std::ranges::all_of(older, [](const SceneParticle& one) {
        return !one.glows || (one.colour.green < 224 && one.colour.blue < 128);
    }));
    // Nothing lives more than 80 steps.
    fixture.steps(particles, 64);
    CHECK(particles.particles(Fixed{}).empty());
}

TEST_CASE("a splash throws drops up from the water, which go when they fall back in", "[render-particles]") {
    const Fixture fixture;
    RenderParticles particles(7);
    particles.on_event(sim::MatchEvent{heard(EffectSample::SPLASH, sim::Heard::OBJECT, 100, 500)});
    // Heard from the screen, or another sound: none.
    particles.on_event(sim::MatchEvent{heard(EffectSample::SPLASH, sim::Heard::SCREEN, 100, 500)});
    particles.on_event(sim::MatchEvent{heard(EffectSample::SPLISH, sim::Heard::POINT, 100, 500)});
    particles.on_event(sim::MatchEvent{heard(SpeechLine{}, sim::Heard::POINT, 100, 500)});
    fixture.steps(particles, 1);
    const std::vector<SceneParticle> drops = particles.particles(Fixed{});
    REQUIRE((drops.size() >= 8 && drops.size() <= 14));

    for (const SceneParticle& drop : drops) {
        CHECK_FALSE(drop.glows);
        CHECK(drop.y == 4800);  // the water's surface, above where it was heard
        CHECK(std::abs(drop.x - 1600) <= 64);
        CHECK(drop.strength == 208);
    }

    // Above the water, from where it was heard.
    RenderParticles above(7);
    above.on_event(sim::MatchEvent{heard(EffectSample::SPLASH, sim::Heard::POINT, 100, 250)});
    fixture.steps(above, 1);
    REQUIRE_FALSE(above.particles(Fixed{}).empty());
    CHECK(above.particles(Fixed{}).front().y == 4000);
    // At step 25 the shortest rolled lifetime ends, but even the slowest
    // drop has yet to reach the water 50 pixels below its starting point.
    const std::size_t thrown = above.particles(Fixed{}).size();
    fixture.steps(above, 25);
    CHECK(above.particles(Fixed{}).size() == thrown);
    fixture.steps(above, 35);
    CHECK(above.particles(Fixed{}).empty());
    // The water risen over them all: each goes as it starts to fall, every
    // one by the 23rd step, before any life of 25 steps or more ends.
    fixture.match->data.frame.water_level = -1000;
    fixture.steps(particles, 23);
    CHECK(particles.particles(Fixed{}).empty());
}

TEST_CASE("a splash cue from something leaving the water throws no drops, and a fast drop lasts until it falls back",
          "[render-particles]") {
    const Fixture fixture;
    sim::OilDrum drum{};
    const sim::ObjectId object = fixture.match->objects.add(fixture.match->objects.root(), std::move(drum));
    const auto object_splash = [&] {
        auto cue = heard(EffectSample::SPLASH, sim::Heard::OBJECT, 100, 500);
        cue.source.object = object;
        return sim::MatchEvent{cue};
    };

    RenderParticles particles(7);
    particles.on_event(object_splash());
    fixture.steps(particles, 1);
    CHECK(particles.particles(Fixed{}).empty());  // leaving the water: drowned is 0

    fixture.match->objects.get<sim::OilDrum>(object).entity.block.drowned = 1;
    particles.on_event(object_splash());
    fixture.steps(particles, 1);
    CHECK(particles.particles(Fixed{}).size() == 11);  // the seed's count

    // Seed 7's seventh drop has a life of 26 steps but a flight of 33; it
    // must stay aloft until it falls back, not expire at 26.
    fixture.steps(particles, 30);
    CHECK(particles.particles(Fixed{}).size() == 6);
    fixture.steps(particles, 15);
    CHECK(particles.particles(Fixed{}).empty());
}

TEST_CASE("a splash from something gone from the match, or from what is never in the water, throws no drops",
          "[render-particles]") {
    const Fixture fixture;
    sim::OilDrum drum{};
    drum.entity.block.drowned = 1;
    const sim::ObjectId object = fixture.match->objects.add(fixture.match->objects.root(), std::move(drum));
    auto cue = heard(EffectSample::SPLASH, sim::Heard::OBJECT, 100, 500);
    cue.source.object = object;

    // Taken out of the match, and in its list until the list is swept.
    RenderParticles particles(7);
    particles.on_event(sim::MatchEvent{cue});
    fixture.match->objects.remove(object);
    fixture.steps(particles, 1);
    CHECK(particles.particles(Fixed{}).empty());

    // Swept from the list.
    fixture.match->objects.sweep();
    particles.on_event(sim::MatchEvent{cue});
    fixture.steps(particles, 1);
    CHECK(particles.particles(Fixed{}).empty());

    // The match's root is in the list and is no body that sinks.
    cue.source.object = fixture.match->objects.root();
    particles.on_event(sim::MatchEvent{cue});
    fixture.steps(particles, 1);
    CHECK(particles.particles(Fixed{}).empty());
}

TEST_CASE("a fire sends embers up now and then; a fire put out sends none", "[render-particles]") {
    Fixture fixture;
    static_cast<void>(fixture.fire(40, 60));
    RenderParticles particles(7);
    std::size_t most = 0;

    for (int step = 0; step < 100; ++step) {
        fixture.steps(particles, 1);
        const std::vector<SceneParticle> shown = particles.particles(Fixed{});
        most = std::max(most, shown.size());
        CHECK(glowing(shown) == shown.size());
    }

    CHECK(most > 0);

    for (auto& node : fixture.match->objects) {
        if (std::holds_alternative<sim::Fire>(node.kind)) {
            node.removed = true;
        }
    }

    fixture.steps(particles, 40);
    CHECK(particles.particles(Fixed{}).empty());
}

TEST_CASE("the particles' randomness is their own, the same for the same match seed", "[render-particles]") {
    const Fixture fixture;
    RenderParticles first(1234);
    RenderParticles again(1234);
    RenderParticles other(1235);
    for (RenderParticles* particles : {&first, &again, &other}) {
        particles->on_event(blast(100, 200, 80));
        fixture.steps(*particles, 3);
    }

    CHECK(first.particles(Fixed{}) == again.particles(Fixed{}));
    CHECK(first.particles(Fixed{}) != other.particles(Fixed{}));
}

TEST_CASE("at most most_scene_particles are kept, the oldest going first; a reload leaves none", "[render-particles]") {
    const Fixture fixture;
    RenderParticles particles(7);

    for (int blasts = 0; blasts < 30; ++blasts) {
        particles.on_event(blast(blasts, 0, 200));
    }

    fixture.steps(particles, 1);
    const std::vector<SceneParticle> shown = particles.particles(Fixed{});
    REQUIRE(shown.size() == MOST_SCENE_PARTICLES);
    // The last blast's dust is the newest.
    CHECK(std::abs(shown.back().x - (29 * 16)) <= 160);

    particles.on_event(blast(0, 0, 50));
    particles.on_event(sim::MatchEvent{heard(EffectSample::SPLASH, sim::Heard::POINT, 0, 0)});
    particles.clear();
    CHECK(particles.particles(Fixed{}).empty());
    fixture.steps(particles, 1);
    CHECK(particles.particles(Fixed{}).empty());

    // Clearing starts the generator over too: a cleared source throws the
    // same particles as a fresh one for the same seed.
    RenderParticles fresh(7);
    RenderParticles used(7);
    used.on_event(blast(100, 200, 50));
    fixture.steps(used, 37);
    used.clear();
    used.on_event(blast(100, 200, 50));
    fresh.on_event(blast(100, 200, 50));
    fixture.steps(used, 1);
    fixture.steps(fresh, 1);
    CHECK(used.particles(Fixed{}) == fresh.particles(Fixed{}));
}
