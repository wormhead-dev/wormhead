// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's objects binding: what the drum's, gravestone's and
// mine's drawings read from a wh-sim match, the place they are drawn at and the
// labels' switches.
#include <wh/renderer/match_view/objects/objects_binding.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

using wh::math::Fixed;
using wh::renderer::match_view::HudLook;

namespace {

namespace sim = wh::sim;

HudLook look() {
    HudLook look{.between_steps = 0x4000, .frames_shown = 77, .precise = true};
    look.palette[7] = 70;
    look.palette[8] = 80;
    look.palette[9] = 90;
    return look;
}

sim::EntityBlock drawn_at(std::int32_t x, std::int32_t y) {
    sim::EntityBlock block{};
    block.x = Fixed::from_int(x);
    block.y = Fixed::from_int(y);
    return block;
}

}  // namespace

TEST_CASE("an object's handle is its registry slot's, else the registry's cap or next handle", "[objects-binding]") {
    const auto match = std::make_unique<sim::MatchState>();
    match->data.handles.handle_to_slot[3] = 9;
    match->data.handles.capacity = 0x400;
    match->data.handles.next_handle = 12;
    CHECK(wh::renderer::match_view::object_handle(*match, 3) == 9);
    CHECK(wh::renderer::match_view::object_handle(*match, -1) == 0x400);
}

TEST_CASE("the labels read the switches, the compact tags and the precise readouts", "[objects-binding]") {
    const auto match = std::make_unique<sim::MatchState>();
    const auto settings = std::make_unique<sim::SettingsBlock>();
    match->data.random.score_spending_blocked = 1;
    settings->plays_recording = 1;
    const wh::renderer::match_view::ObjectLabels labels = wh::renderer::match_view::object_labels(
        *match, *settings, look(), {.tags_left_off = 2, .tags_see_through = true, .contents_shown = true});
    CHECK(labels.tags_left_off == 2);
    CHECK(labels.compact_tags);
    CHECK(labels.tags_see_through);
    CHECK(labels.precise);
    CHECK(labels.contents_shown);
    CHECK(labels.frame_count == 77);
    CHECK(labels.background == 80);
    CHECK(labels.border == 70);
    CHECK(labels.highlight == 90);
    settings->plays_recording = 0;
    CHECK_FALSE(wh::renderer::match_view::object_labels(*match, *settings, look(), {}).precise);
}

TEST_CASE("a drum and a gravestone are drawn where the look-ahead puts them", "[objects-binding]") {
    const auto match = std::make_unique<sim::MatchState>();
    const auto settings = std::make_unique<sim::SettingsBlock>();
    sim::OilDrum drum{};
    drum.block.push_damage = 25;
    drum.block.push_damage_limit = 50;
    sim::EntityBlock drawn = drawn_at(5, 6);
    drawn.drowned = 1;
    const wh::renderer::match_view::OilDrumScene drum_scene =
        wh::renderer::match_view::oil_drum_scene(*match, drum, drawn, look());
    CHECK(drum_scene.x == Fixed::from_int(5));
    CHECK(drum_scene.y == Fixed::from_int(6));
    CHECK(drum_scene.push_damage == 25);
    CHECK(drum_scene.push_damage_limit == 50);
    CHECK(drum_scene.drowned);
    CHECK(drum_scene.frame_count == 77);

    sim::Gravestone grave{};
    grave.block.team = 2;
    grave.block.spin = -3;
    grave.block.has_drowned = 1;
    grave.block.sprite_spin = 1310;
    settings->roster[1].grave = 0x104;
    const wh::renderer::match_view::GravestoneScene grave_scene = wh::renderer::match_view::gravestone_scene(
        *match, grave, drawn_at(7, 8), *settings,
        {wh::renderer::match_view::GravePicture{.width = 3}, wh::renderer::match_view::GravePicture{}});
    CHECK(grave_scene.x == Fixed::from_int(7));
    CHECK(grave_scene.team_sprite == 0x104);
    CHECK(grave_scene.spin == -3);
    CHECK(grave_scene.has_drowned);
    CHECK(grave_scene.sprite_spin == 1310);
    CHECK(grave_scene.pictures[0].width == 3);
}

TEST_CASE("a mine reads its fuse, its launch's last word and, unset, the registry's fuse", "[objects-binding]") {
    const auto match = std::make_unique<sim::MatchState>();
    const auto settings = std::make_unique<sim::SettingsBlock>();
    settings->placed_mine_fuse = -1;
    sim::Mine mine{};
    mine.block.set_off = 1;
    mine.block.dud = 1;
    mine.block.fuse_ms = 1500;
    mine.block.launch.shot.back() = 4;
    sim::EntityBlock drawn = drawn_at(1, 2);
    drawn.angle = 0x4000;
    drawn.spin = 100;
    drawn.halve_impulse = 1;
    const wh::renderer::match_view::ObjectLabels labels{.tags_left_off = 1};
    wh::renderer::match_view::MineScene scene =
        wh::renderer::match_view::mine_scene(*match, mine, drawn, *settings, look(), labels, 2000);
    CHECK(scene.angle == 0x4000);
    CHECK(scene.spin == 100);
    CHECK_FALSE(scene.drowned);
    CHECK(scene.halve_impulse);
    CHECK(scene.set_off);
    CHECK(scene.dud);
    CHECK(scene.fuse_ms == 1500);
    CHECK(scene.launch_last == 4);
    CHECK(scene.placed_mine_fuse == -1);
    CHECK_FALSE(scene.registry_fuse.has_value());  // only a negative fuse reads it
    CHECK(scene.between_frames == 0x4000);
    CHECK(scene.labels.tags_left_off == 1);
    mine.block.fuse_ms = -1;
    scene = wh::renderer::match_view::mine_scene(*match, mine, drawn, *settings, look(), labels, 2000);
    CHECK(scene.registry_fuse == 2000);
}

TEST_CASE("a crate sways by its state and starts again entering the floating ones", "[objects-binding]") {
    sim::Crate crate{};
    const auto step_in = [&](std::int32_t state) {
        crate.entity.block.state = state;
        return wh::renderer::match_view::crate_sway_step(crate);
    };
    CHECK(step_in(100) == 0);
    CHECK(step_in(101) == 0x51E);
    CHECK(step_in(102) == 0x51E);
    CHECK(step_in(103) == 0);
    CHECK(step_in(104) == 0xA3D);
    crate.block.contents.kind = sim::CrateKind::WEAPONS;
    CHECK(step_in(104) == 0x28F);
    CHECK_FALSE(wh::renderer::match_view::crate_sway_restarts(sim::CrateState::DROPPING));
    CHECK(wh::renderer::match_view::crate_sway_restarts(sim::CrateState::PARACHUTE));
    CHECK(wh::renderer::match_view::crate_sway_restarts(sim::CrateState::FALLING));
    CHECK_FALSE(wh::renderer::match_view::crate_sway_restarts(static_cast<sim::CrateState>(105)));
}

TEST_CASE("a crate reads its contents, its weapon's name and its fuse", "[objects-binding]") {
    const auto match = std::make_unique<sim::MatchState>();
    match->setup.select_worm_super = 1;
    sim::Crate crate{};
    crate.entity.block.state = 101;
    crate.block.contents.kind = sim::CrateKind::UTILITY;
    crate.block.contents.weapon = wh::ids::Weapon::HOMING_MISSILE;
    crate.block.contents.ends_match = 1;
    crate.block.contents.target = 1;
    crate.block.fuse_ms = 1500;
    crate.block.parachute_wait = 300;
    constexpr std::array<std::string_view, 3> NAMES{"", "Bazooka", "Homing Missile"};
    sim::EntityBlock block = drawn_at(5, 6);
    block.state = 101;  // the place drawn at holds the state
    block.drowned = 1;
    const wh::renderer::match_view::CrateScene scene =
        wh::renderer::match_view::crate_scene(*match, crate, block, {}, NAMES, 77);
    CHECK(scene.x == Fixed::from_int(5));
    CHECK(scene.look == sim::CrateKind::UTILITY);
    CHECK(scene.state == sim::CrateState::PARACHUTE);
    CHECK(scene.target == wh::renderer::match_view::CrateTarget::WORM);
    CHECK(scene.ends_match);
    CHECK(scene.weapon == wh::ids::Weapon::HOMING_MISSILE);
    CHECK(scene.weapon_name == "Homing Missile");
    CHECK(scene.select_worm_flashes);
    CHECK(scene.sway == 77);
    CHECK(scene.parachute_wait == 300);
    CHECK(scene.fuse_ms == 1500);
    CHECK(scene.drowned);
    // A weapon past the names has none; a hidden one is unknown.
    crate.block.contents.weapon = wh::ids::Weapon::AXE;
    CHECK(wh::renderer::match_view::crate_scene(*match, crate, block, {}, NAMES, 0).weapon_name.empty());
    crate.block.contents.hidden = sim::CrateReveal::FROM_CHOICES;
    CHECK(wh::renderer::match_view::crate_scene(*match, crate, block, {}, NAMES, 0).weapon == wh::ids::Weapon::NONE);
    // Its pointer measures from the camera and the display's size.
    crate.block.contents.counted = 1;
    HudLook pointer_look = look();
    pointer_look.screen_width = 640;
    pointer_look.screen_height = 480;
    const wh::renderer::match_view::CratePointerScene pointer = wh::renderer::match_view::crate_pointer_scene(
        *match, crate, block, pointer_look, {.x = Fixed::from_int(320), .y = Fixed::from_int(240)});
    CHECK(pointer.counted);
    CHECK(pointer.view_x == Fixed::from_int(320));
    CHECK(pointer.view_width == 640);
    CHECK(pointer.background == 80);
    CHECK(pointer.border == 70);
}

TEST_CASE("a fire reads its block, its key and the world's wind and gravity", "[objects-binding]") {
    const auto match = std::make_unique<sim::MatchState>();
    match->world.water.wind = 0x1234;
    match->world.water.gravity = 0x5678;
    sim::Fire fire{};
    fire.block.x = Fixed::from_int(3);
    fire.block.heat = 0x8000;
    fire.block.flicker = 7;
    fire.block.jitter_x = 0x10000;
    fire.block.blown = 1;
    fire.sprite_key = 4;
    const wh::renderer::match_view::FireScene scene = wh::renderer::match_view::fire_scene(*match, fire, look());
    CHECK(scene.x == Fixed::from_int(3));
    CHECK(scene.heat == 0x8000);
    CHECK(scene.flicker == 7);
    CHECK(scene.jitter_x == Fixed::from_int(1));
    CHECK(scene.blown);
    CHECK(scene.key == 4);
    CHECK(scene.wind == Fixed::from_raw(0x1234));
    CHECK(scene.gravity == Fixed::from_raw(0x5678));
    CHECK(scene.between_frames == 0x4000);
}
