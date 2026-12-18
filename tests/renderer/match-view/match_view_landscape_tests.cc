// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::MatchView's landscape entity: its drawing state
// started with the entity, moved on by message PRESENTATION, pushed by the step's
// explosions, and drawn as the manager's child after the HUD.
#include <wh/renderer/match_view/match_view.hh>

#include <support/match_view_fakes.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::ScreenImage;
using wh::renderer::match_view::LandscapeViewError;
using wh::renderer::match_view::MatchView;

namespace {

namespace sim = wh::sim;
namespace fakes = wh::renderer::match_view::testing;

constexpr ImageId BAR_IMAGE{77};

struct Fixture {
    fakes::MatchFixture base;
    sim::ObjectId landscape_id{};
    std::array<std::uint8_t, 4> column{3, 3, 5, 6};
    wh::renderer::match_view::LandscapeLook look{.detail = 4, .sky_gradient = ImageId{9}};

    Fixture() {
        sim::LandscapeEntity landscape{};
        landscape.block.map_width = 2000;
        landscape.block.wind = Fixed::from_int(5);
        landscape_id = base.match->objects.add(base.match->objects.root(), landscape);
        base.match->setup.has_display = true;
        base.match->setup.map_left = Fixed::from_int(-100);
        base.match->setup.map_right = Fixed::from_int(1900);
        base.match->setup.map_top = Fixed::from_int(-500);
        base.match->setup.map_height = 696;
        base.match->data.frame.water_level = 1000;
        base.match->data.frame.lowest_spawn_y = 1100;
    }

    [[nodiscard]] MatchView view() const {
        return MatchView(
            {.settings = *base.settings, .panel_wanted = true, .landscape = look, .sky_gradient_column = column});
    }
};

bool has_image(const wh::renderer::DrawList& list, ImageId image) {
    return std::ranges::any_of(list.records(), [&](const auto& record) {
        const auto* screen = std::get_if<ScreenImage>(&record);
        return screen != nullptr && screen->image == image;
    });
}

}  // namespace

TEST_CASE("the landscape's drawing starts with its entity", "[match-view][landscape]") {
    Fixture fixture;
    MatchView view = fixture.view();
    CHECK_FALSE(view.landscape().has_value());
    view.presentation(sim::MatchState{});  // no entity yet
    CHECK_FALSE(view.landscape().has_value());
    view.presentation(*fixture.base.match);
    REQUIRE(view.landscape().has_value());
    CHECK(view.landscape().value().sky_band_count == 3);
    CHECK(view.landscape().value().debris_count == 200);
    CHECK(view.landscape().value().steps == 1);
}

TEST_CASE("message PRESENTATION moves the landscape on and asks for a bubble every eighth tick",
          "[match-view][landscape]") {
    Fixture fixture;
    MatchView view = fixture.view();

    for (int tick = 0; tick < 16; ++tick) {
        view.presentation(*fixture.base.match);
    }

    CHECK(view.landscape().value().steps == 16);
    // Both rise in the effects.
    CHECK(view.effects().bubbles() == 2);

    // Without its entity the landscape stands still.
    fixture.base.match->objects.remove(fixture.landscape_id);
    view.presentation(*fixture.base.match);
    CHECK(view.landscape().value().steps == 16);
}

TEST_CASE("a reload starts the landscape over and drops the manager's other children", "[match-view][landscape]") {
    Fixture fixture;
    MatchView view = fixture.view();

    for (int tick = 0; tick < 16; ++tick) {
        view.presentation(*fixture.base.match);
    }

    REQUIRE(view.effects().bubbles() == 2);
    const std::uint32_t generator = view.effects().random();
    view.reloaded();
    CHECK_FALSE(view.landscape().has_value());
    CHECK(view.effects().effects().empty());
    CHECK(view.effects().bubbles() == 0);
    CHECK(view.effects().embers() == 0);
    CHECK(view.effects().puffs() == 0);
    CHECK(view.effects().random() == generator);
    CHECK(view.sprites().sprites().empty());
    // The next tick builds it again, from its start.
    view.presentation(*fixture.base.match);
    REQUIRE(view.landscape().has_value());
    CHECK(view.landscape().value().steps == 1);
}

TEST_CASE("a hidden replay's rewind drops the preview's children and shake", "[match-view][landscape]") {
    Fixture fixture;
    MatchView view = fixture.view();

    for (int tick = 0; tick < 16; ++tick) {
        view.presentation(*fixture.base.match);
    }

    auto& manager = std::get<sim::Manager>(fixture.base.match->objects.at(fixture.base.match->objects.root()).kind);
    manager.frame.quake_target = Fixed::from_raw(0x4000);
    manager.frame.quake = Fixed::from_raw(0x2000);
    view.after_step(*fixture.base.match);
    REQUIRE(view.effects().bubbles() == 2);
    REQUIRE(view.shake().amount() != 0);

    sim::Crate crate{};
    crate.entity.block.x = Fixed::from_int(40);
    crate.entity.block.y = Fixed::from_int(50);
    crate.entity.block.state = 101;
    crate.block.contents.kind = sim::CrateKind::HEALTH;
    crate.block.contents.health = 25;
    const sim::ObjectId crate_id = fixture.base.match->objects.add(fixture.base.match->objects.root(), crate);
    sim::EventListener effects{};
    effects.keys = {.first = 0, .second = 0x18};
    static_cast<void>(fixture.base.match->objects.add(fixture.base.match->objects.root(), effects));
    fixture.base.match->data.frame.water_level = 100;
    view.on_event(
        sim::DamageFigureRises{
            .x = Fixed::from_int(50), .y = Fixed::from_int(300), .text = {'4', '2'}, .colour = 3, .handle = 2},
        fixture.base.texts);
    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    static_cast<void>(view.frame(*fixture.base.match, fakes::input(), pictures.match, list));
    REQUIRE(pictures.store.forgotten.empty());
    REQUIRE(pictures.popups.forgotten.empty());
    REQUIRE_FALSE(pictures.popups.pictures.empty());
    view.rewound(pictures.match);
    CHECK(pictures.popups.forgotten == std::vector<std::uint32_t>{0});
    CHECK(pictures.store.forgotten == std::vector<sim::ObjectId>{crate_id});
    CHECK(pictures.popups.pictures.empty());
    CHECK_FALSE(view.landscape().has_value());
    CHECK(view.effects().effects().empty());
    CHECK(view.effects().bubbles() == 0);
    CHECK(view.sprites().sprites().empty());
    CHECK(view.shake().amount() == 0);
    view.on_event(
        sim::DamageFigureRises{
            .x = Fixed::from_int(50), .y = Fixed::from_int(300), .text = {'9'}, .colour = 2, .handle = 3},
        fixture.base.texts);
    wh::renderer::DrawList reused;
    static_cast<void>(view.frame(*fixture.base.match, fakes::input(), pictures.match, reused));
    REQUIRE(pictures.popups.pictures.contains(0));
    CHECK(pictures.popups.pictures.at(0).texts == std::vector<std::string>{"9"});
    view.presentation(*fixture.base.match);
    REQUIRE(view.landscape().has_value());
    CHECK(view.landscape().value().steps == 1);
}

TEST_CASE("the step's explosions push the debris from detail 3", "[match-view][landscape]") {
    Fixture fixture;
    MatchView view = fixture.view();
    view.after_step(*fixture.base.match);
    const wh::renderer::match_view::LandscapeView before = view.landscape().value();
    sim::ExplosionEffects effects{};
    effects.blast.x = Fixed::from_int(900);
    effects.blast.y = Fixed::from_int(400);
    effects.blast.strength = 100;
    view.on_event(effects, fixture.base.texts);
    view.after_step(*fixture.base.match);
    CHECK(view.landscape().value() != before);
    // Through the step's camera: on a layer that moves at half the
    // camera's pace, the same blast looked at from elsewhere lands
    // elsewhere.
    fixture.look.debris_parallax = Fixed::from_raw(0x1000000);
    const auto pushed = [&](const wh::renderer::Camera& camera) {
        MatchView seen = fixture.view();
        seen.after_step(*fixture.base.match);
        seen.step_camera(camera);
        seen.on_event(effects, fixture.base.texts);
        seen.after_step(*fixture.base.match);
        return seen.landscape().value();
    };
    CHECK(pushed({.x = Fixed::from_int(300), .y = Fixed::from_int(50)}) != pushed({}));

    // Below detail 3 the debris takes no push, from the setup's level or
    // from one Insert set.
    fixture.look.detail = 2;
    MatchView flat = fixture.view();
    flat.after_step(*fixture.base.match);
    fixture.look.detail = 4;
    MatchView stepped = fixture.view();
    stepped.set_detail(2);
    CHECK(stepped.landscape_look().detail == 2);
    stepped.after_step(*fixture.base.match);
    const wh::renderer::match_view::LandscapeView stepped_before = stepped.landscape().value();
    stepped.on_event(effects, fixture.base.texts);
    stepped.after_step(*fixture.base.match);
    CHECK(stepped.landscape().value() == stepped_before);
    const wh::renderer::match_view::LandscapeView flat_before = flat.landscape().value();
    flat.on_event(effects, fixture.base.texts);
    flat.after_step(*fixture.base.match);
    CHECK(flat.landscape().value() == flat_before);
}

TEST_CASE("the landscape draws after the HUD, with its wind bar framed once", "[match-view][landscape]") {
    Fixture fixture;
    // A team before it draws nothing yet.
    static_cast<void>(fixture.base.match->objects.add(fixture.base.match->objects.root(), sim::Team{}));
    MatchView view = fixture.view();
    fakes::Pictures pictures;
    pictures.match.wind_bar_image = BAR_IMAGE;

    for (int frame = 0; frame < 2; ++frame) {
        wh::renderer::DrawList list;
        CHECK(fakes::nothing_refused(view.frame(*fixture.base.match, fakes::input(), pictures.match, list)));
        CHECK(has_image(list, BAR_IMAGE));
        CHECK(pictures.bar.pixels()[0] == 0);  // the frame's corner cut
    }

    CHECK(view.hud_scenes().wind == Fixed::from_int(5));

    // A front end's own HUD shows the wind: the bar is left out.
    wh::renderer::match_view::FrameInput own_hud = fakes::input();
    own_hud.wa_hud_hidden = true;
    wh::renderer::DrawList hud_hidden;
    CHECK(fakes::nothing_refused(view.frame(*fixture.base.match, own_hud, pictures.match, hud_hidden)));
    CHECK_FALSE(has_image(hud_hidden, BAR_IMAGE));
    CHECK(view.hud_scenes().wind == Fixed::from_int(5));

    // A removed entity draws nothing; the HUD still does.
    fixture.base.match->objects.remove(fixture.landscape_id);
    wh::renderer::DrawList without;
    CHECK(fakes::nothing_refused(view.frame(*fixture.base.match, fakes::input(), pictures.match, without)));
    CHECK_FALSE(has_image(without, BAR_IMAGE));
    CHECK_FALSE(without.records().empty());
}

TEST_CASE("each landscape refusal is told once", "[match-view][landscape]") {
    SECTION("a start that faults is not tried again") {
        Fixture fixture;
        fixture.base.match->data.frame.water_level = -256;
        MatchView view = fixture.view();
        fakes::Pictures pictures;
        wh::renderer::DrawList list;
        CHECK(view.frame(*fixture.base.match, fakes::input(), pictures.match, list).landscape_view ==
              LandscapeViewError::WATER_LINE_DIVIDE_FAULT);
        CHECK_FALSE(view.landscape().has_value());
        view.presentation(*fixture.base.match);
        CHECK(fakes::nothing_refused(view.frame(*fixture.base.match, fakes::input(), pictures.match, list)));
    }

    SECTION("a tick that faults") {
        Fixture fixture;
        fixture.base.match->objects.get<sim::LandscapeEntity>(fixture.landscape_id).block.map_width =
            static_cast<std::uint32_t>(-512);
        MatchView view = fixture.view();

        for (int tick = 0; tick < 16; ++tick) {
            view.presentation(*fixture.base.match);
        }

        fakes::Pictures pictures;
        wh::renderer::DrawList list;
        CHECK(view.frame(*fixture.base.match, fakes::input(), pictures.match, list).landscape_view ==
              LandscapeViewError::MAP_WIDTH_DIVIDE_FAULT);
    }

    SECTION("a push that faults") {
        Fixture fixture;
        fixture.look.debris_parallax = Fixed::from_raw(-0x1000000 + 0x200);
        MatchView view = fixture.view();
        sim::ExplosionEffects effects{};
        effects.blast.y = Fixed::from_int(40);
        effects.blast.strength = 1000;
        view.on_event(effects, fixture.base.texts);
        view.on_event(effects, fixture.base.texts);
        view.after_step(*fixture.base.match);
        fakes::Pictures pictures;
        wh::renderer::DrawList list;
        CHECK(view.frame(*fixture.base.match, fakes::input(), pictures.match, list).landscape_view ==
              LandscapeViewError::PARALLAX_DIVIDE_FAULT);
    }

    SECTION("the banded sky without bands") {
        Fixture fixture;
        fixture.base.match->setup.has_display = false;
        fixture.look.sky_in_bands = true;
        MatchView view = fixture.view();
        fakes::Pictures pictures;
        pictures.match.wind_bar_image = BAR_IMAGE;
        wh::renderer::DrawList list;
        CHECK(view.frame(*fixture.base.match, fakes::input(), pictures.match, list).landscape ==
              wh::renderer::match_view::LandscapeDrawError::NO_SKY_BANDS);
        CHECK_FALSE(has_image(list, BAR_IMAGE));
    }

    SECTION("arrow strips too small") {
        Fixture fixture;
        fixture.look.detail = 2;  // no debris drawn
        MatchView view = fixture.view();
        fakes::Pictures pictures;
        pictures.match.right_arrows = {};
        wh::renderer::DrawList list;
        CHECK(view.frame(*fixture.base.match, fakes::input(), pictures.match, list).wind_bar ==
              wh::renderer::match_view::WindBarDrawError::ARROWS_TOO_SMALL);
    }
}

TEST_CASE("an explosion lights a flash and throws particles at any detail, and the reload puts both out",
          "[match-view][landscape]") {
    Fixture fixture;
    fixture.look.detail = 0;
    MatchView view = fixture.view();
    view.after_step(*fixture.base.match);
    CHECK(view.lights(*fixture.base.match).empty());
    CHECK(view.particles(Fixed{}).empty());
    sim::ExplosionEffects effects{};
    effects.blast.x = Fixed::from_int(900);
    effects.blast.y = Fixed::from_int(400);
    effects.blast.strength = 100;
    view.on_event(effects, fixture.base.texts);
    view.after_step(*fixture.base.match);
    const auto lights = view.lights(*fixture.base.match);
    REQUIRE(lights.size() == 1);
    CHECK(lights.front().x == 900);
    CHECK(lights.front().y == 400);
    CHECK(lights.front().radius == 300);
    CHECK_FALSE(view.particles(Fixed{}).empty());
    view.reloaded();
    CHECK(view.lights(*fixture.base.match).empty());
    CHECK(view.particles(Fixed{}).empty());
}
