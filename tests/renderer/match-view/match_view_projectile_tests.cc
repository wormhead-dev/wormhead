// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::MatchView's projectiles: drawn ahead or where they
// are, their sprite's phase kept between frames and dropped with them, their
// pointer off the map.
#include <wh/renderer/match_view/match_view.hh>
#include <wh/renderer/match_view/weapons/projectile_binding.hh>

#include <support/match_view_fakes.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::MatchView;
using wh::renderer::match_view::ProjectileDrawError;

namespace {

namespace sim = wh::sim;
namespace fakes = wh::renderer::match_view::testing;

constexpr std::int32_t SHOT_SPRITE = 21;

sim::Projectile shot_at(std::int32_t x, std::int32_t y) {
    sim::Projectile shot{};
    shot.entity.block.x = Fixed::from_int(x);
    shot.entity.block.y = Fixed::from_int(y);
    shot.block.shot.sprite = SHOT_SPRITE;
    shot.block.shot.spin_mode = 1;  // with the entity's angle
    return shot;
}

std::vector<WorldSprite> sprites_of(const wh::renderer::DrawList& list) {
    std::vector<WorldSprite> sprites;

    for (const auto& record : list.records()) {
        if (const auto* sprite = std::get_if<WorldSprite>(&record)) {
            sprites.push_back(*sprite);
        }
    }

    return sprites;
}

}  // namespace

TEST_CASE("a projectile is drawn ahead when its handler advances it, else where it is", "[match-view][projectile]") {
    fakes::MatchFixture fixture;
    sim::Projectile moving = shot_at(100, 50);
    moving.entity.block.targetable = 1;
    moving.entity.block.speed_x = Fixed::from_int(4);
    static_cast<void>(fixture.match->objects.add(fixture.match->objects.root(), moving));
    sim::Projectile held = shot_at(200, 50);
    held.entity.block.speed_x = Fixed::from_int(4);  // not targetable: not advanced
    static_cast<void>(fixture.match->objects.add(fixture.match->objects.root(), held));
    MatchView view({.settings = *fixture.settings, .panel_wanted = true});
    fakes::Pictures pictures;
    wh::renderer::match_view::FrameInput input = fakes::input();
    input.look.between_steps = 0x8000;
    wh::renderer::DrawList list;
    CHECK(fakes::nothing_refused(view.frame(*fixture.match, input, pictures.match, list)));
    const std::vector<WorldSprite> sprites = sprites_of(list);
    REQUIRE(sprites.size() == 2);
    CHECK(sprites[0].x == Fixed::from_int(102));
    CHECK(sprites[1].x == Fixed::from_int(200));
}

TEST_CASE("a walking shot off its feet leans the frame by its distance from the view's centre",
          "[match-view][projectile]") {
    fakes::MatchFixture fixture;
    sim::Projectile landed = shot_at(90, 50);
    landed.block.phase = sim::WalkPhase::LANDED;
    static_cast<void>(fixture.match->objects.add(fixture.match->objects.root(), landed));
    // A shot on its feet leans nothing.
    static_cast<void>(fixture.match->objects.add(fixture.match->objects.root(), shot_at(500, 50)));
    MatchView view({.settings = *fixture.settings, .panel_wanted = true});
    fakes::Pictures pictures;
    wh::renderer::match_view::FrameInput input = fakes::input();
    input.camera.x = Fixed::from_int(200);
    wh::renderer::DrawList list;
    CHECK(fakes::nothing_refused(view.frame(*fixture.match, input, pictures.match, list)));
    CHECK(view.lean() == Fixed::from_int(110).raw());
}

TEST_CASE("a projectile's refusals are told once; one off the map is pointed at", "[match-view][projectile]") {
    fakes::MatchFixture fixture;
    sim::Projectile fused = shot_at(100, 50);
    fused.block.shot.spin_mode = 0;  // turned by its fuse, which is 0: WA.exe's division faults
    const sim::ObjectId first = fixture.match->objects.add(fixture.match->objects.root(), fused);
    static_cast<void>(fixture.match->objects.add(fixture.match->objects.root(), fused));
    fixture.match->setup.map_right = Fixed::from_int(50);  // both are past the map's right
    MatchView view({.settings = *fixture.settings, .panel_wanted = true});
    fakes::Pictures pictures;
    pictures.store.shot_texts.fail = true;
    wh::renderer::DrawList list;
    CHECK(view.frame(*fixture.match, fakes::input(), pictures.match, list).projectiles ==
          ProjectileDrawError::FUSE_DIVIDE_FAULT);
    CHECK_FALSE(pictures.store.shot_texts.texts.empty());  // the pointers' distances were asked for

    // The pointer's own refusal, and none once the drowning is handled.
    fixture.match->objects.get<sim::Projectile>(first).block.shot.spin_mode = 1;
    const sim::ObjectId second = fixture.match->objects.at(fixture.match->objects.root()).children.slots().back();
    fixture.match->objects.remove(second);
    fixture.match->objects.sweep();
    wh::renderer::DrawList pointed;
    CHECK(view.frame(*fixture.match, fakes::input(), pictures.match, pointed).projectiles ==
          ProjectileDrawError::TEXT_NO_FONT);
    CHECK(pictures.store.forgotten == std::vector<sim::ObjectId>{second});  // its pictures go with it
    fixture.match->objects.get<sim::Projectile>(first).block.drowned_handled = 1;
    wh::renderer::DrawList drowned;
    CHECK(fakes::nothing_refused(view.frame(*fixture.match, fakes::input(), pictures.match, drowned)));
}

TEST_CASE("a shot's sprite turns after the step as the match told, and rolls with message PRESENTATION",
          "[match-view][projectile]") {
    fakes::MatchFixture fixture;
    auto& objects = fixture.match->objects;
    sim::Projectile spun = shot_at(100, 50);
    spun.block.shot.spin_mode = 6;  // drawn at the phase kept
    const sim::ObjectId spun_id = objects.add(objects.root(), spun);
    sim::Projectile rolling = shot_at(200, 50);
    rolling.block.shot.spin_mode = 3;
    rolling.entity.block.speed_x = Fixed::from_int(2);
    static_cast<void>(objects.add(objects.root(), rolling));
    const sim::ObjectId gone = objects.add(objects.root(), spun);
    objects.remove(gone);
    objects.sweep();
    MatchView view({.settings = *fixture.settings, .panel_wanted = true});
    const auto phases = [&] {
        fakes::Pictures pictures;
        wh::renderer::DrawList list;
        static_cast<void>(view.frame(*fixture.match, fakes::input(), pictures.match, list));
        std::vector<std::int32_t> drawn;

        for (const WorldSprite& sprite : sprites_of(list)) {
            drawn.push_back(sprite.phase);
        }

        return drawn;
    };
    const std::int32_t first = wh::renderer::match_view::first_projectile_phase(spun);
    const std::int32_t first_rolled = wh::renderer::match_view::first_projectile_phase(rolling);
    // Told during the step, turned after it; a gone shot's turn and one
    // told of the manager are passed over.
    view.on_event(sim::ShotSpun{.shot = spun_id, .turn = 0x100}, fixture.texts);
    view.on_event(sim::ShotSpun{.shot = gone, .turn = 5}, fixture.texts);
    view.on_event(sim::ShotSpun{.shot = objects.root(), .turn = 5}, fixture.texts);
    CHECK(phases() == std::vector{first, first_rolled});
    view.after_step(*fixture.match);
    CHECK(phases() == std::vector{first + 0x100, first_rolled});
    // One removed during the step, not yet swept, takes no message PRESENTATION.
    const sim::ObjectId removed = objects.add(objects.root(), rolling);
    objects.remove(removed);
    view.presentation(*fixture.match);
    CHECK(phases() == std::vector{first + 0x100, (first_rolled + (0x20000 / 100) + 0xCCC) & 0xFFFF});
    // Built again by a reload, each starts as it was launched.
    view.reloaded();
    CHECK(phases() == std::vector{first, first_rolled});
}
