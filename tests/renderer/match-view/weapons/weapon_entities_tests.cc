// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's weapon entities of one sprite: the arrow, the prop
// a dropped weapon leaves and the creature a cluster drop lets fall.
#include <wh/renderer/match_view/objects/object_view.hh>
#include <wh/renderer/match_view/weapons/weapon_entities.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::SortKey;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::ArrowScene;
using wh::renderer::match_view::ClusterDropScene;
using wh::renderer::match_view::CreatureScene;
using wh::renderer::match_view::DroppedPropScene;
using wh::renderer::match_view::LevelFlyerScene;
using wh::renderer::match_view::WeaponEntityError;

namespace {

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

WorldSprite only_sprite(const wh::renderer::DrawList& list) {
    REQUIRE(list.records().size() == 1);
    return std::get<WorldSprite>(list.records().front());
}

WorldSprite creature(CreatureScene scene) {
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_creature(scene, list);
    return only_sprite(list);
}

}  // namespace

TEST_CASE("an arrow is arrow.spr turned to its flight", "[weapons][entities]") {
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_arrow(ArrowScene{.x = px(10), .y = px(20), .handle = 3, .angle = 0x2000}, list);
    CHECK(only_sprite(list) ==
          WorldSprite{.key = SortKey{0x50007}, .x = px(10), .y = px(20), .sprite = 46, .phase = 0x2000});

    wh::renderer::DrawList wet;
    wh::renderer::match_view::draw_arrow(ArrowScene{.under_water = true}, wet);
    CHECK(only_sprite(wet).sprite == wh::renderer::match_view::underwater_sprite(46));
}

TEST_CASE("a dropped prop spins while it settles, then turns with its life gone", "[weapons][entities]") {
    DroppedPropScene prop{.x = px(1),
                          .y = px(2),
                          .handle = 5,
                          .settling = 40,
                          .spin = 0x1234,
                          .settling_sprite = 70,
                          .lifetime = 100,
                          .lifetime_left = 25,
                          .sprite = 71};
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_dropped_prop(prop, list));
    CHECK(only_sprite(list) ==
          WorldSprite{.key = SortKey{0x4000A}, .x = px(1), .y = px(2), .sprite = 70, .phase = 0x1234});

    prop.settling = 0;
    prop.under_water = true;
    wh::renderer::DrawList burnt;
    REQUIRE(wh::renderer::match_view::draw_dropped_prop(prop, burnt));
    CHECK(only_sprite(burnt).phase == 0xC000);
    CHECK(only_sprite(burnt).sprite == wh::renderer::match_view::underwater_sprite(71));
}

TEST_CASE("a dropped prop with no lifetime faults as WA.exe's integer division does", "[weapons][entities]") {
    wh::renderer::DrawList list;
    CHECK(wh::renderer::match_view::draw_dropped_prop(DroppedPropScene{.lifetime = 0}, list) ==
          std::unexpected(WeaponEntityError::LIFETIME_DIVIDE_FAULT));
    CHECK(list.records().empty());
    // The most negative share over -1 does not fit either.
    CHECK(
        wh::renderer::match_view::draw_dropped_prop(DroppedPropScene{.lifetime = -1, .lifetime_left = 0x7FFF}, list) ==
        std::unexpected(WeaponEntityError::LIFETIME_DIVIDE_FAULT));
}

TEST_CASE("the creature wears the worm's sprites, leaning with the slope", "[weapons][entities]") {
    const CreatureScene walking{.x = px(3), .y = px(4), .handle = 2, .sprite = 0x89, .phase = 9};
    CHECK(creature(walking) ==
          WorldSprite{.key = SortKey{0xD0008}, .x = px(3), .y = px(4), .sprite = 0x89, .phase = 9});
    auto up = walking;
    up.slope = -1;
    CHECK(creature(up).sprite == 0x8A);
    auto down = walking;
    down.slope = 1;
    CHECK(creature(down).sprite == 0x8B);
    auto flagged = walking;
    flagged.sprite = 0x80012D;
    flagged.slope = 1;
    CHECK(creature(flagged).sprite == 0x80012F);
    // A sprite the worm leans but the creature does not.
    auto kept = walking;
    kept.sprite = 0xF5;
    kept.slope = 1;
    CHECK(creature(kept).sprite == 0xF5);
}

TEST_CASE("the creature flies through wfly1 to wfly3 by where it is, and mirrors as it faces", "[weapons][entities]") {
    CreatureScene flying{.x = px(0), .y = px(0), .sprite = 0x95};
    CHECK(creature(flying).sprite == 0x95);
    flying.x = px(20);
    CHECK(creature(flying).sprite == 0x96);
    flying.y = px(20);
    CHECK(creature(flying).sprite == 0x97);
    flying.y = px(40);
    CHECK(creature(flying).sprite == 0x96);  // the fourth frame is the second
    flying.facing = 1;
    CHECK(creature(flying).sprite == (0x96 ^ 0x40000U));
}

TEST_CASE("the cluster drop's carrier is drawn ahead by the share of a step gone", "[weapons][entities]") {
    ClusterDropScene carrier{.x = px(100),
                             .y = px(50),
                             .time = 5,
                             .sprite = 200,
                             .spacing = px(2).raw(),
                             .heading = 1,
                             .between_frames = 0x8000};
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_cluster_drop(carrier, list);
    CHECK(
        only_sprite(list) ==
        WorldSprite{.key = SortKey{0x40000}, .x = px(101), .y = px(50), .sprite = 200 | 0x40000U, .phase = 5 + 0x2000});
    carrier.heading = -1;
    wh::renderer::DrawList back;
    wh::renderer::match_view::draw_cluster_drop(carrier, back);
    CHECK(only_sprite(back).x == px(99));
    CHECK(only_sprite(back).sprite == 200);
}

TEST_CASE("a level flyer moves six times its speed a step, spinning, mirrored going left", "[weapons][entities]") {
    LevelFlyerScene flyer{
        .x = px(10), .y = px(20), .spin = 7, .sprite = 300, .speed = px(1).raw(), .between_frames = 0x8000};
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_level_flyer(flyer, list);
    CHECK(only_sprite(list) ==
          WorldSprite{.key = SortKey{0x40000}, .x = px(13), .y = px(20), .sprite = 300, .phase = 7 + 0xCCC});
    flyer.speed = -px(1).raw();
    wh::renderer::DrawList back;
    wh::renderer::match_view::draw_level_flyer(flyer, back);
    CHECK(only_sprite(back).x == px(7));
    CHECK(only_sprite(back).sprite == (300 | 0x40000U));
}
