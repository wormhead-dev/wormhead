// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's crosshair: eased toward the aim between steps, the
// power trail while charging, and the laser sight's dots for the weapons that
// have one.
#include <wh/renderer/match_view/worms/crosshair.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <variant>

using wh::math::Fixed;
using wh::renderer::OutlinedDot;
using wh::renderer::SortKey;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::CrosshairLook;
using wh::renderer::match_view::CrosshairScene;

namespace {

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

// Land at and right of x = `wall`.
class Wall final : public wh::renderer::match_view::LandProbe {
public:
    explicit Wall(std::int32_t at) : wall_(at) {}

    [[nodiscard]] std::int32_t solid_at(std::int32_t x, std::int32_t /*y*/) const override {
        return x >= wall_ ? 1 : 0;
    }

private:
    std::int32_t wall_;
};

// Aiming straight up (a quarter of the aim's half turn), fully out.
CrosshairScene aiming_up() {
    return {.x = px(100),
            .y = px(100),
            .holds_weapon = true,
            .aiming = true,
            .state = wh::sim::WormState::AIMING,
            .ramp = 0x10000,
            .shown_angle = 0x10000,
            .aim_angle = 0x10000,
            .facing = 1,
            .facing_right = 1,
            .colour = 3,
            .between_frames = 0x8000,
            .logic_version = 500,
            .water_level = 1000,
            .dot_fill = 7,
            .dot_outline = 8};
}

const WorldSprite& sprite_at(const wh::renderer::DrawList& list, std::size_t index) {
    return std::get<WorldSprite>(list.records()[index]);
}

const OutlinedDot& dot_at(const wh::renderer::DrawList& list, std::size_t index) {
    return std::get<OutlinedDot>(list.records()[index]);
}

}  // namespace

TEST_CASE("the crosshair is drawn 94 pixels out along the aim", "[worms][crosshair]") {
    const Wall open(10000);
    CrosshairLook look;
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_crosshair(aiming_up(), look, open, list);
    REQUIRE(list.records().size() == 1);
    CHECK(list.readable()[0] == 1);
    CHECK(sprite_at(list, 0) ==
          WorldSprite{.key = SortKey{0x10000}, .x = px(100), .y = px(6), .sprite = 0x2040005, .phase = 0});
    CHECK(look.eased_from == 0x8000);

    CrosshairScene worm = aiming_up();
    worm.facing = -1;
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    CHECK(sprite_at(list, 1).sprite == 0x2000005);
    worm.ramp = 0;
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    CHECK(list.records().size() == 2);
}

TEST_CASE("only a held weapon in an aiming worm has a crosshair", "[worms][crosshair]") {
    const Wall open(10000);
    CrosshairLook look;
    wh::renderer::DrawList list;
    CrosshairScene worm = aiming_up();
    worm.holds_weapon = false;
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    worm = aiming_up();
    worm.aiming = false;
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    worm = aiming_up();
    worm.state = wh::sim::WormState::FIRING;
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    CHECK(list.records().empty());
    worm.turn_active = true;
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    CHECK(list.records().size() == 1);
}

TEST_CASE("the crosshair eases from the last step's aim, mirrored on a turn", "[worms][crosshair]") {
    const Wall open(10000);
    CrosshairLook look{.eased_from = 0x8000, .last_ramp = 0x8000, .last_angle = 0x4000, .last_facing = -1};
    CrosshairScene worm = aiming_up();
    worm.between_frames = 0x4000;  // before it started: the last step's aim, a quarter step on
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    REQUIRE(list.records().size() == 1);
    // Mirrored, so drawn the other way round.
    CHECK(sprite_at(list, 0).sprite == 0x2000005);

    look = {.eased_from = 0x8000, .last_ramp = 0x8000, .last_angle = 0, .last_facing = -1};  // a turn round
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    look = {.eased_from = 0x8000, .last_ramp = 0x8000, .last_angle = 0x4000, .last_facing = 1};
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    look = {.eased_from = 0x8000, .last_ramp = 0x8000, .last_angle = 0x4000, .last_facing = -1, .last_facing_right = 1};
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    CHECK(list.records().size() == 4);
    CHECK(sprite_at(list, 2).sprite == 0x2040005);
}

TEST_CASE("the step keeps the crosshair's look", "[worms][crosshair]") {
    CrosshairLook look{.eased_from = 0x1234};
    wh::renderer::match_view::keep_crosshair_look(look, 0x8000, 0x4000, -1, 0);
    CHECK(look.eased_from == 0x1234);
    CHECK(look.last_ramp == 0x8000);
    CHECK(look.last_angle == 0x4000);
    CHECK(look.last_facing == -1);
    CHECK(look.last_facing_right == 0);
    wh::renderer::match_view::keep_crosshair_look(look, 0, 0, 1, 1);
    CHECK(look.eased_from == 0x10000);
    CHECK(look.last_facing_right == 1);
}

TEST_CASE("charging draws the power trail along the aim", "[worms][crosshair]") {
    const Wall open(10000);
    CrosshairLook look;
    CrosshairScene worm = aiming_up();
    worm.state = wh::sim::WormState::CHARGING;
    worm.turn_active = true;
    worm.power = 0x3800;  // three sprites, from 0x800
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    REQUIRE(list.records().size() == 4);
    for (const std::uint8_t readable : list.readable()) {
        CHECK(readable == 1);
    }
    CHECK(sprite_at(list, 0).key == SortKey{0xC0001});
    CHECK(sprite_at(list, 2).key == SortKey{0xC0003});
    CHECK(sprite_at(list, 0).sprite == 619);
    CHECK(sprite_at(list, 1).phase == 0x1000);
    CHECK(sprite_at(list, 0).x == px(100));
    CHECK(sprite_at(list, 2).y.raw() < sprite_at(list, 0).y.raw());
}

TEST_CASE("a gun's laser sight dots the aim to the water", "[worms][crosshair]") {
    const Wall open(10000);
    CrosshairLook look;
    CrosshairScene worm = aiming_up();
    worm.shown_angle = 0;  // straight down
    worm.laser_sight = true;
    worm.team_shown = true;
    worm.weapon = {.aim_style = wh::sim::AimStyle::AIMED, .type = 4, .options = 2};
    worm.water_level = 200;
    worm.frame = 45;  // from 5 pixels
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    // 5, 25 .. 85 pixels below 100: past 200 the water.
    REQUIRE(list.records().size() == 5);
    for (const std::uint8_t readable : list.readable()) {
        CHECK(readable == 0);
    }
    CHECK(dot_at(list, 0) ==
          OutlinedDot{.key = SortKey{0x160000}, .fill_colour = 7, .outline_colour = 8, .x = px(100), .y = px(105)});
    CHECK(dot_at(list, 4).y == px(185));

    worm.water_level = 2000;
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    CHECK(list.records().size() == 5 + 20);
}

TEST_CASE("the laser sight starts where the weapon's shot leaves", "[worms][crosshair]") {
    CrosshairLook look;
    CrosshairScene worm = aiming_up();
    worm.aim_angle = 0;  // straight down
    worm.laser_sight = true;
    worm.team_shown = true;
    worm.water_level = 1000;
    const auto first_dot = [&](std::int32_t type, std::int32_t version,
                               const wh::renderer::match_view::LandProbe& land) {
        worm.weapon = {.aim_style = wh::sim::AimStyle::AIMED, .type = type, .options = 4};
        worm.logic_version = version;
        wh::renderer::DrawList list;
        wh::renderer::match_view::draw_crosshair(worm, look, land, list);
        REQUIRE_FALSE(list.records().empty());
        return dot_at(list, 0).y;
    };
    const Wall open(10000);
    CHECK(first_dot(3, 500, open) == px(114));
    CHECK(first_dot(7, 500, open) == px(114));
    CHECK(first_dot(10, 500, open) == px(106));
    CHECK(first_dot(11, 500, open) == px(114));
    CHECK(first_dot(12, 33, open) == px(100));
    CHECK(first_dot(13, 500, open) == px(100));
    worm.aim_angle = 0x10000;  // up; the flame thrower steps out of the land
    worm.weapon = {.aim_style = wh::sim::AimStyle::AIMED, .type = 9, .options = 4};
    wh::renderer::DrawList list;
    const Wall solid(0);
    wh::renderer::match_view::draw_crosshair(worm, look, solid, list);
    CHECK(dot_at(list, 0).x == px(103));
    CHECK(dot_at(list, 0).y == px(100));
    const Wall open_air(10000);
    list.clear();
    wh::renderer::match_view::draw_crosshair(worm, look, open_air, list);
    CHECK(dot_at(list, 0).y == px(92));
}

TEST_CASE("the laser sight needs its weapon, the team shown and the current rules", "[worms][crosshair]") {
    const Wall open(10000);
    CrosshairLook look;
    CrosshairScene worm = aiming_up();
    worm.laser_sight = true;
    worm.weapon = {.aim_style = wh::sim::AimStyle::IN_PLACE, .type = 4};
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);  // the team hidden: the crosshair
    CHECK(std::holds_alternative<WorldSprite>(list.records().back()));
    worm.team_shown = true;
    list.clear();
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    CHECK(std::holds_alternative<OutlinedDot>(list.records().front()));

    for (const auto& weapon :
         {wh::renderer::match_view::CrosshairWeapon{.aim_style = wh::sim::AimStyle::AIMED, .options = 3},
          wh::renderer::match_view::CrosshairWeapon{.aim_style = wh::sim::AimStyle::IN_PLACE, .type = 3},
          wh::renderer::match_view::CrosshairWeapon{.aim_style = wh::sim::AimStyle::PLACED}}) {
        worm.weapon = weapon;
        list.clear();
        wh::renderer::match_view::draw_crosshair(worm, look, open, list);
        CHECK(list.records().size() == 1);
        CHECK(std::holds_alternative<WorldSprite>(list.records().front()));
    }

    // Before 484: none while the turn runs; held back as the turn ends, the
    // crosshair moves to the sight's start.
    worm.weapon = {.aim_style = wh::sim::AimStyle::AIMED, .options = 2};
    worm.logic_version = 483;
    worm.turn_active = true;
    list.clear();
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    CHECK(sprite_at(list, 0).y == px(6));
    worm.turn_active = false;
    worm.laser_sight_held_off = true;
    list.clear();
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    CHECK(sprite_at(list, 0).y == px(20));
    worm.weapon = {.aim_style = wh::sim::AimStyle::PLACED};
    list.clear();
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    CHECK(sprite_at(list, 0).y == px(6));
    worm.ramp = 0;
    worm.weapon = {.aim_style = wh::sim::AimStyle::AIMED, .options = 2};
    worm.laser_sight_held_off = false;
    list.clear();
    wh::renderer::match_view::draw_crosshair(worm, look, open, list);
    CHECK(std::holds_alternative<OutlinedDot>(list.records().front()));
}
