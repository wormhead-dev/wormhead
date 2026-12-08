// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's worm binding: the eased values the view keeps,
// message PRESENTATION's easing, where and whether message RENDER draws the worm, and what its
// drawings read from a wh-sim match.
#include <wh/math/fixed.hh>
#include <wh/renderer/match_view/worms/worm_binding.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

using wh::math::Fixed;
using wh::renderer::match_view::HudLook;
using wh::renderer::match_view::WormLook;

namespace {

namespace sim = wh::sim;

std::unique_ptr<sim::MatchState> match_with_team() {
    auto match = std::make_unique<sim::MatchState>();
    static_cast<void>(match->objects.add_root(sim::Manager{}));
    return match;
}

sim::Worm idle_worm() {
    sim::Worm worm{};
    worm.block.team = 1;
    worm.block.slot = 1;
    worm.block.has_turn = 1;
    worm.block.idle_ticks = 600;
    worm.shown = {};
    return worm;
}

HudLook look() {
    HudLook look{.between_steps = 0x4000, .frames_shown = 33};
    for (std::size_t entry = 0; entry < look.palette.size(); ++entry) {
        look.palette.at(entry) = static_cast<std::int32_t>(entry * 10);
    }

    return look;
}

}  // namespace

TEST_CASE("the view starts from the worm's values and takes what a step writes", "[worm-binding]") {
    sim::Worm worm = idle_worm();
    worm.shown.aim_grow = {.value = 5, .target = 6};
    worm.block.aim_ease_ramp = 7;
    worm.block.shown_aim_angle = 8;
    WormLook view = wh::renderer::match_view::start_worm_look(worm, 2);
    CHECK(view.shown.aim_grow.value == 5);
    CHECK(view.tags_seen == 2);
    CHECK(view.ramp_before == 7);
    // The view eases its own copy; a step that writes only the target keeps
    // the eased value.
    view.shown.aim_grow.value = 100;
    sim::write_target(worm.shown, sim::ShownValue::AIM_GROW, worm.shown.aim_grow, 60);
    worm.shown.icon_weapon = wh::ids::Weapon::MORTAR;
    wh::renderer::match_view::after_worm_step(view, worm);
    CHECK(view.shown.aim_grow.value == 100);
    CHECK(view.shown.aim_grow.target == 60);
    CHECK(view.shown.icon_weapon == wh::ids::Weapon::MORTAR);
    sim::write_value(worm.shown, sim::ShownValue::TAG_FADE, worm.shown.tag_fade, 9);
    wh::renderer::match_view::after_worm_step(view, worm);
    CHECK(view.shown.tag_fade.value == 9);
    CHECK(view.shown.aim_grow.value == 100);  // unwritten, kept
    // A value changed without a write is the view's to keep; a write of the
    // value the match had still lands on the view's eased copy.
    worm.shown.aim_grow.value = 77;
    wh::renderer::match_view::after_worm_step(view, worm);
    CHECK(view.shown.aim_grow.value == 100);
    sim::write_value(worm.shown, sim::ShownValue::AIM_GROW, worm.shown.aim_grow, 77);
    wh::renderer::match_view::after_worm_step(view, worm);
    CHECK(view.shown.aim_grow.value == 77);
    // Likewise a target: the view's own message PRESENTATION grew the name tag back, and
    // a key's write of the target the match already had fades it out again.
    view.shown.tag_grow.target = Fixed::ONE_RAW;
    worm.shown.tag_grow.target = 0;
    wh::renderer::match_view::after_worm_step(view, worm);
    CHECK(view.shown.tag_grow.target == Fixed::ONE_RAW);
    sim::tag_toward(worm.shown, 0);
    wh::renderer::match_view::after_worm_step(view, worm);
    CHECK(view.shown.tag_grow.target == 0);
}

TEST_CASE("aiming with a weapon, the crosshair keeps the last step's ramp and angle", "[worm-binding]") {
    sim::Worm worm = idle_worm();
    WormLook view = wh::renderer::match_view::start_worm_look(worm, 1);
    view.crosshair.eased_from = 0x8000;
    worm.block.aim_ease_ramp = 0x4000;
    worm.block.shown_aim_angle = 0x2000;
    // Not aiming, or aiming with no weapon: nothing kept.
    wh::renderer::match_view::after_worm_step(view, worm);
    CHECK(view.crosshair.eased_from == 0x8000);
    worm.block.aim_shown = 1;
    wh::renderer::match_view::after_worm_step(view, worm);
    CHECK(view.crosshair.last_ramp == 0);
    worm.block.weapon = 1;
    worm.block.facing = -1;
    worm.block.facing_right = 0;
    worm.block.aim_ease_ramp = 0x6000;
    wh::renderer::match_view::after_worm_step(view, worm);
    CHECK(view.crosshair.last_ramp == 0x4000);
    CHECK(view.crosshair.last_angle == 0x2000);
    CHECK(view.crosshair.last_facing == -1);
    CHECK(view.crosshair.eased_from == 0x8000);
    // A ramp that was 0 starts the easing over.
    view.ramp_before = 0;
    wh::renderer::match_view::after_worm_step(view, worm);
    CHECK(view.crosshair.eased_from == Fixed::ONE_RAW);
}

TEST_CASE("message PRESENTATION eases each value by a twentieth, at least 524, and snaps at the end",
          "[worm-binding]") {
    const auto match = match_with_team();
    sim::Worm worm = idle_worm();
    worm.block.has_turn = 0;
    WormLook view = wh::renderer::match_view::start_worm_look(worm, 1);
    view.shown.aim_fade = {.value = 0, .target = Fixed::ONE_RAW};
    view.shown.aim_grow = {.value = 0, .target = 1000};
    view.shown.tag_fade = {.value = Fixed::ONE_RAW, .target = 300};
    view.shown.tag_grow = {.value = 0, .target = -Fixed::ONE_RAW};
    view.shown.icon_pop = {.value = 0, .target = Fixed::ONE_RAW};
    wh::renderer::match_view::ease_worm(view, worm, *match, 1);
    CHECK(view.shown.aim_fade.value == 3276);
    CHECK(view.shown.aim_grow.value == 524);
    CHECK(view.shown.tag_fade.value == Fixed::ONE_RAW - 3262);  // the shift floors
    CHECK(view.shown.tag_grow.value == -3276);
    CHECK(view.shown.icon_pop.value == 6553);
    // A short way down moves by the floor too.
    view.shown.aim_grow = {.value = 2000, .target = 1000};
    wh::renderer::match_view::ease_worm(view, worm, *match, 1);
    CHECK(view.shown.aim_grow.value == 2000 - 524);
    view.shown.aim_grow = {.value = 0, .target = 1000};
    view.shown.aim_grow.value = 900;
    view.shown.icon_pop.value = Fixed::ONE_RAW - 100;
    wh::renderer::match_view::ease_worm(view, worm, *match, 1);
    CHECK(view.shown.aim_grow.value == 1000);
    CHECK(view.shown.icon_pop.value == Fixed::ONE_RAW);
    // Approached from above.
    view.shown.icon_pop = {.value = Fixed::ONE_RAW, .target = 0};
    wh::renderer::match_view::ease_worm(view, worm, *match, 1);
    CHECK(view.shown.icon_pop.value == Fixed::ONE_RAW - 6553);
    // The icon up with the worm's turn puts its tags away.
    worm.block.has_turn = 1;
    worm.block.turn_ending = 1;
    view.shown.tag_fade.target = Fixed::ONE_RAW;
    wh::renderer::match_view::ease_worm(view, worm, *match, 1);
    CHECK(view.shown.tag_fade.target == 0);
    CHECK(view.shown.tag_grow.target == 0);
}

TEST_CASE("an idle worm says hello or come on then, by the match's frame / 31", "[worm-binding]") {
    using wh::ids::SpeechCategory;

    struct Case {
        std::uint32_t frame = 0;
        std::optional<SpeechCategory> said;
    };

    for (const Case& test :
         {Case{.frame = 0, .said = SpeechCategory::HELLO}, Case{.frame = 30, .said = SpeechCategory::HELLO},
          Case{.frame = 31, .said = SpeechCategory::COME_ON_THEN},
          Case{.frame = 61, .said = SpeechCategory::COME_ON_THEN}, Case{.frame = 62, .said = SpeechCategory::HELLO}}) {
        CAPTURE(test.frame);
        auto match = match_with_team();
        match->data.frame.frame = test.frame;
        const sim::Worm worm = idle_worm();
        WormLook view = wh::renderer::match_view::start_worm_look(worm, 1);
        CHECK(wh::renderer::match_view::ease_worm(view, worm, *match, 1) == test.said);
        // Once: the next 500 frames count from here.
        CHECK(wh::renderer::match_view::ease_worm(view, worm, *match, 1) == std::nullopt);
    }
}

TEST_CASE("an idle worm holding its charge, or not idle, says nothing", "[worm-binding]") {
    const auto match = match_with_team();
    sim::Worm worm = idle_worm();
    worm.block.charge_suspended = 1;
    WormLook held = wh::renderer::match_view::start_worm_look(worm, 1);
    CHECK(wh::renderer::match_view::ease_worm(held, worm, *match, 1) == std::nullopt);
    CHECK(held.shown.aim_grow.target == Fixed::ONE_RAW);  // re-armed all the same
    worm.block.charge_suspended = 0;
    worm.block.idle_ticks = 499;
    WormLook early = wh::renderer::match_view::start_worm_look(worm, 1);
    CHECK(wh::renderer::match_view::ease_worm(early, worm, *match, 1) == std::nullopt);
}

TEST_CASE("after 500 idle frames message PRESENTATION shows the worm's tags and aim again", "[worm-binding]") {
    auto match = match_with_team();
    sim::Worm worm = idle_worm();
    WormLook view = wh::renderer::match_view::start_worm_look(worm, 1);
    wh::renderer::match_view::ease_worm(view, worm, *match, 1);
    CHECK(view.shown.tag_fade.target == Fixed::ONE_RAW);
    CHECK(view.shown.aim_grow.target == Fixed::ONE_RAW);
    CHECK(view.idle_from == 600);
    // Counted from there, not again until 500 more.
    view.shown.aim_grow.target = 0;
    wh::renderer::match_view::ease_worm(view, worm, *match, 1);
    CHECK(view.shown.aim_grow.target == 0);
    // The match's count going back starts it over; a held charge re-arms
    // without starting the count over.
    worm.block.idle_ticks = 550;
    worm.block.charge_suspended = 1;
    view.shown.aim_fade = {};
    wh::renderer::match_view::ease_worm(view, worm, *match, 1);
    CHECK(view.shown.aim_grow.target == Fixed::ONE_RAW);
    CHECK(view.idle_from == 0);
    // Not idle: its record's turn still running, or the worm moving, or no
    // turn, or a worm past its team's records.
    view.shown.aim_grow.target = 0;
    match->data.teams.teams[0].worms[0].turn_running = 1;
    wh::renderer::match_view::ease_worm(view, worm, *match, 1);
    match->data.teams.teams[0].worms[0].turn_running = 0;

    for (std::size_t moving = 0; moving < 5; ++moving) {
        sim::Worm moved = worm;
        sim::EntityBlock& block = moved.entity.block;

        switch (moving) {
        case 0:
            block.speed_x = Fixed::from_int(1);
            break;
        case 1:
            block.speed_y = Fixed::from_int(1);
            break;
        case 2:
            block.drowned = 1;
            break;
        case 3:
            block.active_this_tick = 1;
            break;
        default:
            block.accelerated = 1;
            break;
        }

        wh::renderer::match_view::ease_worm(view, moved, *match, 1);
    }

    worm.block.has_turn = 0;
    wh::renderer::match_view::ease_worm(view, worm, *match, 1);
    CHECK(view.shown.aim_grow.target == 0);
    worm.block.has_turn = 1;
    worm.block.team = 9;
    view.shown.aim_fade = {};
    wh::renderer::match_view::ease_worm(view, worm, *match, 1);
    CHECK(view.shown.aim_grow.target == Fixed::ONE_RAW);
    // One fade down is enough.
    worm.block.team = 1;
    view.idle_from = 0;
    view.shown.aim_grow.target = 0;
    view.shown.aim_fade = {.value = Fixed::ONE_RAW, .target = Fixed::ONE_RAW};
    view.shown.tag_fade = {};
    wh::renderer::match_view::ease_worm(view, worm, *match, 1);
    CHECK(view.shown.aim_grow.target == Fixed::ONE_RAW);
    // Both fades up: no re-arm.
    view.idle_from = 0;
    view.shown.aim_grow.target = 0;
    view.shown.aim_fade.value = Fixed::ONE_RAW;
    view.shown.tag_fade.value = Fixed::ONE_RAW;
    view.shown.aim_fade.target = Fixed::ONE_RAW;
    view.shown.tag_fade.target = Fixed::ONE_RAW;
    wh::renderer::match_view::ease_worm(view, worm, *match, 1);
    CHECK(view.shown.aim_grow.target == 0);
}

TEST_CASE("message PRESENTATION shows the tags again when the tags' switch changes in the worm's turn",
          "[worm-binding]") {
    const auto match = match_with_team();
    sim::Worm worm = idle_worm();
    worm.block.idle_ticks = 0;
    WormLook view = wh::renderer::match_view::start_worm_look(worm, 1);
    wh::renderer::match_view::ease_worm(view, worm, *match, 2);
    CHECK(view.tags_seen == 2);
    CHECK(view.shown.tag_grow.target == Fixed::ONE_RAW);
    CHECK(view.shown.aim_fade.target == Fixed::ONE_RAW);
    worm.block.has_turn = 0;
    wh::renderer::match_view::ease_worm(view, worm, *match, 3);
    CHECK(view.tags_seen == 2);
}

TEST_CASE("message RENDER skips a worm in state AWAITING_SPAWN and an invisible team's", "[worm-binding]") {
    auto match = match_with_team();
    sim::Worm worm = idle_worm();
    const std::array<bool, 7> seen{};
    std::array<bool, 7> seen_here{};
    seen_here.at(1) = true;
    CHECK(wh::renderer::match_view::worm_drawn(*match, worm, seen));
    worm.entity.block.state = 100;
    CHECK_FALSE(wh::renderer::match_view::worm_drawn(*match, worm, seen));
    worm.entity.block.state = 101;
    match->data.teams.teams[0].flags = 8;
    CHECK_FALSE(wh::renderer::match_view::worm_drawn(*match, worm, seen));
    CHECK(wh::renderer::match_view::worm_drawn(*match, worm, seen_here));
    match->data.teams.teams[0].eliminated = 1;
    CHECK(wh::renderer::match_view::worm_drawn(*match, worm, seen));
    match->data.teams.teams[0].eliminated = 0;
    worm.block.lost_control = 1;
    CHECK(wh::renderer::match_view::worm_drawn(*match, worm, seen));
    worm.block.lost_control = 0;
    worm.block.team = 9;
    CHECK(wh::renderer::match_view::worm_drawn(*match, worm, seen));
}

TEST_CASE("a drawn worm leans the frame toward its side of the view's centre, 100 with its turn", "[worm-binding]") {
    sim::Worm worm = idle_worm();
    worm.entity.block.x = Fixed::from_raw(0x10000);
    worm.block.has_turn = 0;
    CHECK(wh::renderer::match_view::worm_lean(worm, Fixed::from_raw(0x10001)) == 1);
    CHECK(wh::renderer::match_view::worm_lean(worm, Fixed::from_raw(0x10000)) == -1);
    worm.block.has_turn = 1;
    CHECK(wh::renderer::match_view::worm_lean(worm, Fixed::from_raw(0x10001)) == 100);
    CHECK(wh::renderer::match_view::worm_lean(worm, Fixed::from_raw(-0x10000)) == -100);
}

TEST_CASE("message RENDER draws a held worm in state KAMIKAZE nudged, a free one ahead", "[worm-binding]") {
    auto match = match_with_team();
    sim::Worm worm = idle_worm();
    worm.entity.block.x = Fixed::from_int(10);
    worm.entity.block.y = Fixed::from_int(20);
    worm.entity.block.speed_x = Fixed::from_raw(0x9000);
    worm.entity.block.speed_y = Fixed::from_raw(-0x9000);
    worm.entity.block.settle_hold = 1;
    worm.entity.block.state = 109;
    const sim::ObjectId id = match->objects.add(match->objects.root(), worm);
    sim::LookAhead ahead(*match);
    // Both ways at once: 3/5 of a pixel a sixteenth of a step, a step's part
    // of 0x1000 (a sixteenth) giving 3/5 of a pixel.
    const sim::EntityBase nudged = wh::renderer::match_view::worm_drawn_at(worm, id, ahead, 0x1000);
    CHECK(nudged.block.x == Fixed::from_raw(Fixed::from_int(10).raw() + (3 * Fixed::ONE_RAW / 5)));
    CHECK(nudged.block.y == Fixed::from_raw(Fixed::from_int(20).raw() - (3 * Fixed::ONE_RAW / 5)));
    // One way only, and a speed under half a pixel left out.
    worm.entity.block.speed_y = Fixed::from_raw(0x4000);
    CHECK(wh::renderer::match_view::worm_drawn_at(worm, id, ahead, 0x1000).block.x == Fixed::from_int(11));
    worm.entity.block.speed_x = Fixed::from_raw(-0x4000);
    CHECK(wh::renderer::match_view::worm_drawn_at(worm, id, ahead, 0x1000).block.x == Fixed::from_int(10));
    // Held in another state, targetable or not: where it is.
    worm.entity.block.state = 103;
    CHECK(wh::renderer::match_view::worm_drawn_at(worm, id, ahead, 0x1000).block.x == Fixed::from_int(10));
    worm.entity.block.targetable = 1;
    CHECK(wh::renderer::match_view::worm_drawn_at(worm, id, ahead, 0x1000).block.x == Fixed::from_int(10));
    // Free and targetable: the look-ahead's.
    worm.entity.block.settle_hold = 0;
    worm.entity.block.targetable = 1;
    CHECK(wh::renderer::match_view::worm_drawn_at(worm, id, ahead, 0).block.x == Fixed::from_int(10));
}

TEST_CASE("a worm's scenes read its block, its eased values and its team", "[worm-binding]") {
    auto match = match_with_team();
    auto settings = std::make_unique<sim::SettingsBlock>();
    settings->roster[0].passive = 1;
    settings->name_hiding = 1;
    match->data.teams.teams[0].eliminated = 1;
    match->data.teams.teams[0].flags = 8 | 4;
    match->data.frame.worm_select = 1;
    match->data.frame.frame = 77;
    match->setup.weapons[1].aim_style = sim::AimStyle::AIMED;
    match->setup.weapons[1].type = 5;
    match->setup.weapons[1].options = 6;
    sim::Worm worm = idle_worm();
    worm.block.weapon = 1;
    worm.block.speech_bank = 2;
    worm.block.poison = 5;
    worm.block.name_text = {'B', 'o', 'b'};
    worm.block.team_name_text = {'R', 'e', 'd'};
    worm.block.health_text = {'1', '0', '0', 0, 0, 0, 0, 0, 0, '2', '5'};
    worm.block.weapon_power = Fixed::from_raw(0x8000);
    worm.block.rope_flying = 1;
    worm.block.rope_angle = 0x4000;
    worm.block.rope_reach_fixed = 0x20000;
    WormLook view = wh::renderer::match_view::start_worm_look(worm, 1);
    view.shown.aim_grow = {.value = 11, .target = 12};
    view.shown.tag_grow = {.value = 13, .target = 14};
    const wh::renderer::match_view::WormStrings strings = wh::renderer::match_view::worm_strings(worm);
    CHECK(strings.name == "Bob");
    CHECK(strings.damage == "25");
    sim::EntityBlock drawn{};
    drawn.x = Fixed::from_int(3);
    drawn.state = 104;
    const HudLook hud = look();
    const wh::renderer::match_view::LabelSwitches switches{.tags_left_off = 2, .tags_see_through = true};
    const wh::renderer::match_view::WormScene scene = wh::renderer::match_view::worm_scene(
        *match, worm, drawn, view, strings,
        {.settings = *settings, .look = hud, .switches = switches, .drawn_part = 9});
    CHECK(scene.state == sim::WormState::CHARGING);
    CHECK(scene.x == Fixed::from_int(3));
    CHECK(scene.poisoned);
    CHECK(scene.arrow_factor == 11);
    CHECK(scene.tag_target == 14);
    CHECK(scene.name == "Bob");
    CHECK(scene.team_name == "Red");
    CHECK(scene.health == "100");
    CHECK(scene.sick_border == 30);
    CHECK(scene.tag_background == 80);
    CHECK(scene.tags_left_off == 2);
    CHECK(scene.team_names_hidden);
    CHECK(scene.team_passive);
    CHECK(scene.names_hidden == 1);
    CHECK(scene.invisible);
    CHECK(scene.shadowed_arrows);
    CHECK(scene.between_steps == 9);
    CHECK(scene.step_fraction == 0x4000);
    const std::array<bool, 7> seen{false, true};
    const wh::renderer::match_view::CrosshairScene aim =
        wh::renderer::match_view::crosshair_scene(*match, worm, drawn, hud, seen);
    CHECK(aim.holds_weapon);
    CHECK(aim.laser_sight);
    CHECK(aim.weapon.type == 5);
    CHECK(aim.weapon.options == 6);
    CHECK(aim.power == 0x8000);
    CHECK(aim.team_shown);
    CHECK(aim.frame == 77);
    CHECK(aim.dot_fill == 90);
    CHECK_FALSE(aim.turn_active);
    match->data.teams.teams[0].worms[0].turn_running = 1;
    CHECK(wh::renderer::match_view::crosshair_scene(*match, worm, drawn, hud, seen).turn_active);
    // Slot 0 has no record.
    worm.block.slot = 0;
    CHECK_FALSE(wh::renderer::match_view::crosshair_scene(*match, worm, drawn, hud, seen).turn_active);
    worm.block.slot = 1;
    // A weapon past the table is not read.
    worm.block.weapon = 500;
    CHECK(wh::renderer::match_view::crosshair_scene(*match, worm, drawn, hud, seen).weapon.type == 0);
    worm.block.weapon = 1;
    worm.block.team = 9;
    CHECK_FALSE(wh::renderer::match_view::crosshair_scene(*match, worm, drawn, hud, seen).laser_sight);
    const wh::renderer::match_view::RopeShotScene shot =
        wh::renderer::match_view::rope_shot_scene(*match, worm, drawn, hud);
    CHECK(shot.flying);
    CHECK(shot.angle == 0x4000);
    CHECK(shot.length == 0x20000);
    CHECK(shot.colour_a == 90);
    // A worm past the settings' roster is not passive.
    worm.block.team = 9;
    CHECK_FALSE(wh::renderer::match_view::worm_scene(
                    *match, worm, drawn, view, strings,
                    {.settings = *settings, .look = hud, .switches = switches, .drawn_part = 9})
                    .team_passive);
}

TEST_CASE("the weapon's icon pops up while it shows, the worm is active and the icon is there", "[worm-binding]") {
    const auto match = match_with_team();
    sim::Worm worm = idle_worm();
    worm.block.active = 1;
    worm.block.smoothed_facing = 0x10000;
    WormLook view = wh::renderer::match_view::start_worm_look(worm, 1);
    view.shown.icon_weapon = wh::ids::Weapon::BAZOOKA;
    view.shown.icon_pop = {.value = 0x8000, .target = Fixed::ONE_RAW};
    const std::array<std::uint8_t, 4> pixels{1, 2, 3, 4};
    const std::vector<std::optional<wh::renderer::ImageView>> icons{
        std::nullopt, wh::renderer::ImageView{.width = 2, .height = 2, .stride = 2, .pixels = pixels}, std::nullopt};
    const sim::EntityBlock drawn{};
    const HudLook hud = look();
    const auto scene =
        wh::renderer::match_view::weapon_icon_scene(*match, worm, drawn, view, icons, hud, 5, wh::renderer::ImageId{8});
    REQUIRE(scene.has_value());
    CHECK(scene.value().popped == 0x8000);
    CHECK(scene.value().sway == 0x10000);
    CHECK(scene.value().between_steps == 5);
    CHECK(scene.value().box_image == wh::renderer::ImageId{8});
    const auto none = [&] {
        return !wh::renderer::match_view::weapon_icon_scene(*match, worm, drawn, view, icons, hud, 5,
                                                            wh::renderer::ImageId{8});
    };
    view.shown.icon_weapon = wh::ids::Weapon::HOMING_MISSILE;  // no icon
    CHECK(none());
    view.shown.icon_weapon = wh::ids::Weapon::MORTAR;  // past the icons
    CHECK(none());
    view.shown.icon_weapon = wh::ids::Weapon::NONE;
    CHECK(none());
    view.shown.icon_weapon = wh::ids::Weapon::BAZOOKA;
    view.shown.icon_pop.value = 0;
    CHECK(none());
    view.shown.icon_pop.value = 1;
    worm.block.active = 0;
    CHECK(none());
}

TEST_CASE("a worm on a rope draws its links' turns from its anchor", "[worm-binding]") {
    sim::EntityBase drawn{};
    const HudLook hud = look();
    std::vector<std::int32_t> turns;
    CHECK_FALSE(wh::renderer::match_view::rope_scene(drawn, hud, turns).has_value());
    drawn.block.projectile_physics = 1;
    drawn.block.arc_a = Fixed::from_int(5);
    const auto bare = wh::renderer::match_view::rope_scene(drawn, hud, turns);
    REQUIRE(bare.has_value());
    CHECK(turns.size() == 1);
    CHECK(bare.value().anchor_x == Fixed::from_int(5));
    drawn.arc = {{.flag = 1, .angle_change = 7}, {.flag = 1, .angle_change = -3}};
    drawn.block.arc_steps = 2;
    const auto linked = wh::renderer::match_view::rope_scene(drawn, hud, turns);
    REQUIRE(linked.has_value());
    CHECK(turns == std::vector<std::int32_t>{7, -3});
    CHECK(linked.value().links == 2);
}

TEST_CASE("the land the crosshair's laser stops at is the match's collision mask", "[worm-binding]") {
    auto match = match_with_team();
    match->landscape.mask = {.width = 16, .height = 2, .stride = 4, .rows = {0x01, 0, 0, 0, 0, 0x80, 0, 0}};
    const wh::renderer::match_view::MatchLand land(*match);
    CHECK(land.solid_at(0, 0) == 1);
    CHECK(land.solid_at(1, 0) == 0);
    CHECK(land.solid_at(15, 1) == 1);
    CHECK(land.solid_at(-1, 0) == 0);
    CHECK(land.solid_at(16, 0) == 0);
    CHECK(land.solid_at(0, 2) == 0);
    CHECK(land.solid_at(0, -1) == 0);
    match->landscape.mask.rows.resize(4);
    CHECK(land.solid_at(15, 1) == 0);
}
