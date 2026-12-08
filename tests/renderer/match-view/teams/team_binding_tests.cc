// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's team binding: the cursor's state as the match's
// events and the team's messages move it, the strip's slide, and the scenes of
// its message RENDER read from a wh-sim match.
#include <wh/math/fixed.hh>
#include <wh/renderer/match_view/teams/team_binding.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <span>

using wh::math::Fixed;
using wh::renderer::match_view::TeamLook;

namespace {

namespace sim = wh::sim;

std::unique_ptr<sim::MatchState> match_state() {
    auto match = std::make_unique<sim::MatchState>();
    match->setup.map_right = Fixed::from_int(1000);
    match->settings.local_player = 1;
    match->settings.logic_version = 300;
    return match;
}

sim::Team team() {
    sim::Team made{};
    made.block.team = 1;
    made.block.player = 1;
    made.block.has_turn = 1;
    made.block.speech_bank = 2;
    return made;
}

}  // namespace

TEST_CASE("a weapon with a direction points the arrow its way; another starts it at 0", "[team-binding]") {
    const auto match = match_state();
    sim::Team aimed = team();
    TeamLook look;
    aimed.transient.weapon_traits.aims_with_direction = 1;
    aimed.unhashed.cursor_way = -1;
    wh::renderer::match_view::cursor_taken(look, aimed, *match);
    CHECK(look.aiming);
    CHECK_FALSE(look.placing);
    CHECK(look.angle == -0x2000);
    CHECK(look.angle_target == -0x2000);
    // A weapon with a direction keeps its way wherever the cursor goes.
    wh::renderer::match_view::cursor_placed(look, aimed, *match, {.x = Fixed::from_int(999).raw(), .from_aim = true});
    CHECK(look.angle_target == -0x2000);
    wh::renderer::match_view::cursor_released(look);
    CHECK_FALSE(look.aiming);
    // Another machine's player's team, with a weapon at a point: the arrow
    // turns from the map's right edge past 4 pixels from it.
    aimed.transient.weapon_traits.aims_with_direction = 0;
    aimed.block.player = 2;
    wh::renderer::match_view::cursor_taken(look, aimed, *match);
    CHECK(look.placing);
    CHECK_FALSE(look.aiming);
    CHECK(look.angle == 0);
    CHECK(look.angle_target == 0x9FFB);
    wh::renderer::match_view::cursor_placed(look, aimed, *match, {.x = Fixed::from_int(997).raw(), .from_aim = true});
    CHECK(look.angle_target == 0x6800);
    wh::renderer::match_view::cursor_placed(look, aimed, *match, {.x = Fixed::from_int(996).raw(), .from_aim = true});
    CHECK(look.angle_target == 0x9FFB);
    // Message SET_TARGET's placing (the Teleport's) leaves the arrow.
    wh::renderer::match_view::cursor_placed(look, aimed, *match, {.x = Fixed::from_int(997).raw(), .from_aim = false});
    CHECK(look.angle_target == 0x9FFB);
    wh::renderer::match_view::cursor_released(look);
    CHECK_FALSE(look.placing);
}

TEST_CASE("message POINTER_MOVED's cursor move turns the arrow as message AIM_POSITION's does", "[team-binding]") {
    const auto match = match_state();
    sim::Team placing = team();
    TeamLook look;
    wh::renderer::match_view::cursor_moved(look, placing, *match, Fixed::from_int(997).raw());
    CHECK(look.angle_target == 0x6800);
    wh::renderer::match_view::cursor_moved(look, placing, *match, Fixed::from_int(996).raw());
    CHECK(look.angle_target == 0x9FFB);
    // A weapon with a direction keeps its way.
    placing.transient.weapon_traits.aims_with_direction = 1;
    wh::renderer::match_view::cursor_moved(look, placing, *match, Fixed::from_int(997).raw());
    CHECK(look.angle_target == 0x9FFB);
}

TEST_CASE("message SET_CURSOR_WAY's way turns the arrow, even to the way it had", "[team-binding]") {
    TeamLook look;
    wh::renderer::match_view::cursor_turned(look, 1);
    CHECK(look.angle_target == 0x2000);
    look.angle_target = 0;
    wh::renderer::match_view::cursor_turned(look, 1);
    CHECK(look.angle_target == 0x2000);
    wh::renderer::match_view::cursor_turned(look, -1);
    CHECK(look.angle_target == -0x2000);
}

TEST_CASE("message PRESENTATION moves the mark on and turns the arrow a fifth of the way, at least 0x400",
          "[team-binding]") {
    TeamLook look{.angle = 0, .angle_target = 0x9FFB};
    wh::renderer::match_view::ease_team(look);
    CHECK(look.mark_phase == 0xCCC);
    CHECK(look.angle == 0x1FFE);
    // A short way: 0x400 a tick either way, then the target.
    look = {.angle = 0, .angle_target = 0x1000};
    wh::renderer::match_view::ease_team(look);
    CHECK(look.angle == 0x400);
    look = {.angle = 0, .angle_target = -0x1000};
    wh::renderer::match_view::ease_team(look);
    CHECK(look.angle == -0x400);
    look = {.angle = 0, .angle_target = 0x100};
    wh::renderer::match_view::ease_team(look);
    CHECK(look.angle == 0x100);
    // There: only the mark moves.
    wh::renderer::match_view::ease_team(look);
    CHECK(look.angle == 0x100);
    CHECK(look.mark_phase == 2 * 0xCCC);
}

TEST_CASE("the strip slides in by the speed while it should show, and out otherwise", "[team-binding]") {
    auto match = match_state();
    match->data.teams.teams[0].flags = 0x04;
    sim::Team shown = team();
    TeamLook look;
    const std::array<bool, 7> seen{false, true};
    wh::renderer::match_view::slide_team_strip(look, shown, *match, seen, 0, 0x4000);
    CHECK(look.strip_slide == 0x4000);
    wh::renderer::match_view::slide_team_strip(look, shown, *match, seen, 0, Fixed::ONE_RAW);
    CHECK(look.strip_slide == Fixed::ONE_RAW);
    const auto slides_out = [&](const sim::Team& which, std::span<const bool> seen_here, std::int32_t panel) {
        look.strip_slide = Fixed::ONE_RAW;
        wh::renderer::match_view::slide_team_strip(look, which, *match, seen_here, panel, 0x4000);
        return look.strip_slide == Fixed::ONE_RAW - 0x4000;
    };
    sim::Team waiting = shown;
    waiting.block.has_turn = 0;
    CHECK(slides_out(waiting, seen, 0));
    CHECK(slides_out(shown, seen, Fixed::ONE_RAW));  // the weapon panel opening
    const std::array<bool, 7> unseen{};
    CHECK(slides_out(shown, unseen, 0));
    match->transient.sync.replaying = 1;
    CHECK(slides_out(shown, seen, 0));
    match->transient.sync.replaying = 0;
    match->data.teams.teams[0].flags = 0x100;  // past the utilities' byte
    CHECK(slides_out(shown, seen, 0));
}

TEST_CASE("the strip's, cursor's and ready prompt's scenes read the team, its look and the match", "[team-binding]") {
    auto match = match_state();
    match->data.teams.teams[0].flags = 8 | 4;
    sim::Team drawn = team();
    drawn.block.weapon = wh::ids::Weapon::GIRDER;
    drawn.block.ready_countdown_ms = 2500;
    drawn.unhashed.target_handle = 1;
    drawn.unhashed.marked = 1;
    drawn.unhashed.mark_x = Fixed::from_int(5).raw();
    drawn.unhashed.mark_y = Fixed::from_int(6).raw();
    const TeamLook look{.aiming = true, .angle = 0x1234, .mark_phase = 7, .strip_slide = 0x8000};
    wh::renderer::match_view::HudLook hud{
        .view_width = 640, .view_height = 400, .last_view_height = 380, .frames_shown = 33};
    for (std::size_t entry = 0; entry < hud.palette.size(); ++entry) {
        hud.palette.at(entry) = static_cast<std::int32_t>(entry * 10);
    }

    const wh::renderer::match_view::TeamStripScene strip =
        wh::renderer::match_view::team_strip_scene(*match, drawn, look, hud, wh::renderer::ImageId{9});
    CHECK(strip.slide == 0x8000);
    CHECK(strip.flags == 12);
    CHECK(strip.screen_width == 640);
    CHECK(strip.screen_height == 380);
    CHECK(strip.image == wh::renderer::ImageId{9});

    const std::array<bool, 7> seen{false, true};
    const std::array<bool, 7> unseen{};
    const std::array<wh::renderer::match_view::TargetPicture, 2> targets{
        wh::renderer::match_view::TargetPicture{},
        wh::renderer::match_view::TargetPicture{.image = wh::renderer::ImageId{4}, .width = 7, .height = 8}};
    const wh::renderer::match_view::CursorInput cursor{
        .x = Fixed::from_int(10), .y = Fixed::from_int(11), .faded = true};
    const wh::renderer::match_view::TeamCursorScene aimed =
        wh::renderer::match_view::team_cursor_scene(*match, drawn, look, seen, cursor, Fixed::from_int(20), targets);
    CHECK_FALSE(aimed.hidden);
    CHECK(aimed.marked);
    CHECK(aimed.mark_x == Fixed::from_int(5));
    CHECK(aimed.mark_y == Fixed::from_int(6));
    CHECK(aimed.mark_phase == 7);
    CHECK(aimed.colour == 2);
    CHECK(aimed.aiming);
    CHECK(aimed.sound_held);
    CHECK(aimed.cursor_x == Fixed::from_int(10));
    CHECK(aimed.view_x == Fixed::from_int(20));
    CHECK(aimed.weapon == wh::ids::Weapon::GIRDER);
    CHECK_FALSE(aimed.worm_awaiting_spawn);
    CHECK(aimed.logic_version == 300);
    CHECK(aimed.preview == 1);
    CHECK(aimed.picture.width == 7);
    CHECK(aimed.angle == 0x1234);
    // An invisible team this machine does not see draws no cursor.
    CHECK(wh::renderer::match_view::team_cursor_scene(*match, drawn, look, unseen, cursor, {}, targets).hidden);
    // A handle past the pictures has none.
    drawn.unhashed.target_handle = 2;
    CHECK(wh::renderer::match_view::team_cursor_scene(*match, drawn, look, seen, cursor, {}, targets).picture.width ==
          0);
    // A worm still to place, unless the team is out; none for a team past
    // the records.
    sim::TeamRecord& record = match->data.teams.teams[0];
    record.worm_count = 2;
    record.worms[1].control_state = sim::WormState::AWAITING_SPAWN;
    CHECK(wh::renderer::match_view::team_cursor_scene(*match, drawn, look, seen, cursor, {}, targets)
              .worm_awaiting_spawn);
    record.eliminated = 1;
    CHECK_FALSE(wh::renderer::match_view::team_cursor_scene(*match, drawn, look, seen, cursor, {}, targets)
                    .worm_awaiting_spawn);
    drawn.block.team = 9;
    const wh::renderer::match_view::TeamCursorScene past =
        wh::renderer::match_view::team_cursor_scene(*match, drawn, look, seen, cursor, {}, targets);
    CHECK_FALSE(past.worm_awaiting_spawn);
    CHECK_FALSE(past.hidden);

    auto settings = std::make_unique<sim::SettingsBlock>();
    settings->roster[0].name = {'R', 'e', 'd'};
    CHECK(wh::renderer::match_view::team_name(*settings, 1) == "Red");
    CHECK(wh::renderer::match_view::team_name(*settings, 0).empty());
    const wh::renderer::match_view::ReadyPromptScene ready =
        wh::renderer::match_view::ready_prompt_scene(drawn, hud, "Red", "Ready");
    CHECK(ready.countdown_ms == 2500);
    CHECK(ready.frame_count == 33);
    CHECK(ready.colour == 2);
    CHECK(ready.team_name == "Red");
    CHECK(ready.ready_label == "Ready");
    CHECK(ready.background == 80);
    CHECK(ready.border == 70);
    CHECK(ready.screen_height == 400);
}
