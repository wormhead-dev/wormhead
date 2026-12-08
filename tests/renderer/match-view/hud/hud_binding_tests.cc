// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's HUD binding: what the turn clock, the team panel
// and the replay clock read from a wh-sim match, its settings block and the
// look.
#include <wh/renderer/match_view/hud/hud_binding.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>

using wh::renderer::ImageId;
using wh::renderer::match_view::HudColour;
using wh::renderer::match_view::HudLook;
using wh::renderer::match_view::HudSlides;

namespace {

namespace sim = wh::sim;

// A match with a manager and two teams, the fields the binding reads set
// apart from each other.
struct Fixture {
    std::unique_ptr<sim::MatchState> match = std::make_unique<sim::MatchState>();
    std::unique_ptr<sim::SettingsBlock> settings = std::make_unique<sim::SettingsBlock>();
    sim::ObjectId manager_id{};

    Fixture() {
        sim::Manager manager{};
        manager.frame.panel_shown = 0x8000;
        sim::ManagerTurnBlock& turn = manager.turn;
        turn.team = 2;
        turn.worm = 3;
        turn.last_team = 1;
        turn.turn_end_phase = 1;
        turn.worm_turn_ended = 0;
        turn.timer_frozen = 1;
        turn.retreat_active = 1;
        turn.retreat_time_ms = 1500;
        turn.round_time_left_ms = 60000;
        turn.smoothed_turn_time_ms = 45000;
        turn.timer_shown = 0x7000;
        turn.timer_target = 0x10000;
        turn.animated_value = 77;
        manager_id = match->objects.add_root(manager);

        match->data.frame.frame = 1234;
        match->data.teams.team_count = 2;
        sim::TeamRecord& first = match->data.teams.teams[0];
        first.name = {'R', 'e', 'd'};
        first.active_worm = 1;
        first.total_health = 400;
        sim::TeamRecord& second = match->data.teams.teams[1];
        second.name = {'B', 'l', 'u', 'e', 's', 'i', 'x', 't', 'e', 'e', 'n', 'c', 'h', 'a', 'r', 's'};
        second.worms[2].turn_running = 1;
        match->data.random.health_bar_shown = {0x4000, 0x8000, 0, 0, 0, 0};

        settings->roster[0].speech_bank = 2;
        settings->roster[0].passive = 1;
        settings->roster[1].speech_bank = 4;
        // The second team's bar burns.
        settings->roster[1].flames = 0x01020304;
        settings->plays_recording = 1;
        settings->hud_lowered = 1;
        settings->sudden_death_clock = 0;
        settings->timer_waits_for_worm = 1;
        settings->frame_time_scale = 0x18000;
        settings->turn_seconds = 45;
        settings->name_hiding = 1;
    }

    [[nodiscard]] const sim::Manager& manager() const { return match->objects.get<sim::Manager>(manager_id); }

    [[nodiscard]] sim::Manager& manager() { return match->objects.get<sim::Manager>(manager_id); }
};

HudLook look() {
    return {.palette = {100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110},
            .view_width = 640,
            .view_height = 400,
            .last_view_height = 380,
            .between_steps = 0x4000,
            .frames_shown = 26,
            .time_shown = 900,
            .replay_end = 1500,
            .precise = true,
            .clock_limit = 300,
            .step_divisor = 20};
}

}  // namespace

TEST_CASE("the manager is the tree's root, unless removed", "[hud-binding]") {
    const Fixture fixture;
    CHECK(wh::renderer::match_view::find_manager(*fixture.match) == &fixture.manager());
    static_cast<void>(fixture.match->objects.add(fixture.manager_id, sim::Team{}));  // not a manager
    fixture.match->objects.remove(fixture.manager_id);
    CHECK(wh::renderer::match_view::find_manager(*fixture.match) == nullptr);
    CHECK(wh::renderer::match_view::find_manager(sim::MatchState{}) == nullptr);
}

TEST_CASE("the precise clock shows 2 digits for a divisor of 100, 3 of 1000, else 4", "[hud-binding]") {
    CHECK(wh::renderer::match_view::timer_resolution(1) == 2);
    CHECK(wh::renderer::match_view::timer_resolution(20) == 2);
    CHECK(wh::renderer::match_view::timer_resolution(100) == 2);
    CHECK(wh::renderer::match_view::timer_resolution(8) == 3);
    CHECK(wh::renderer::match_view::timer_resolution(1000) == 3);
    CHECK(wh::renderer::match_view::timer_resolution(7) == 4);
    CHECK(wh::renderer::match_view::timer_resolution(2000) == 4);  // larger than 1000
    CHECK(wh::renderer::match_view::timer_resolution(0) == 4);     // 0 - 1 is past every limit unsigned
    CHECK(wh::renderer::match_view::timer_resolution(-10) == 4);
}

TEST_CASE("the palette's named entries and a team's colour", "[hud-binding]") {
    const Fixture fixture;
    CHECK(wh::renderer::match_view::hud_colour(look(), HudColour::BACKGROUND) == 108);
    CHECK(wh::renderer::match_view::hud_colour(look(), HudColour::FIRST_TEAM) == 101);
    CHECK(wh::renderer::match_view::team_colour(*fixture.settings, 2) == 4);
}

TEST_CASE("the turn clock reads the manager's turn, the scheme and the look", "[hud-binding]") {
    const Fixture fixture;
    const wh::renderer::match_view::TurnTimerScene scene =
        wh::renderer::match_view::turn_timer_scene(*fixture.match, fixture.manager(), *fixture.settings, look());
    CHECK(scene.screen_width == 640);
    CHECK(scene.screen_height == 380);
    CHECK(scene.precise);
    CHECK(scene.lowered);
    CHECK_FALSE(scene.sudden_death_clock);
    CHECK(scene.blink_held_turn);
    CHECK(scene.clock_limit == 300);
    CHECK(scene.clock_limit_off == 20);
    CHECK(scene.speed == 0x18000);
    CHECK(scene.turn_time == 45);
    CHECK(scene.background == 108);
    CHECK(scene.limit_border == 101);
    CHECK(scene.speed_border == 102);
    CHECK(scene.clock_border == 107);
    CHECK(scene.team_border == 103);  // team 1's colour 2: entry 3
    CHECK(scene.match_frames == 1234);
    CHECK(scene.between_frames == 0x4000);
    CHECK(scene.resolution == 2);
    CHECK(scene.shown_team == 1);
    CHECK(scene.slide == 0x7000);
    CHECK(scene.slide_target == 0x10000);
    CHECK(scene.phase_value == 77);
    CHECK(scene.sudden_death_ms == 60000);
    CHECK(scene.turn_ms == 45000);
    CHECK(scene.retreating);
    CHECK(scene.retreat_ms == 1500);
    CHECK(scene.current_team == 2);
    CHECK(scene.turn_ending);
    CHECK_FALSE(scene.turn_ended);
    CHECK(scene.held);
    CHECK(scene.worm_turn_active);  // team 2's worm 3
}

TEST_CASE("the turn clock's other cases", "[hud-binding]") {
    Fixture fixture;
    HudLook other = look();
    other.precise = false;
    sim::ManagerTurnBlock& turn = fixture.manager().turn;
    turn.last_team = 0;
    turn.team = 0;
    auto scene =
        wh::renderer::match_view::turn_timer_scene(*fixture.match, fixture.manager(), *fixture.settings, other);
    CHECK_FALSE(scene.precise);
    CHECK(scene.team_border == 0);
    CHECK_FALSE(scene.worm_turn_active);

    // The precise clocks need the recording as well as the option.
    fixture.settings->plays_recording = 0;
    CHECK_FALSE(wh::renderer::match_view::turn_timer_scene(*fixture.match, fixture.manager(), *fixture.settings, look())
                    .precise);

    // Worm 0 reads the four bytes before the team's worms: its total health.
    turn.team = 1;
    turn.worm = 0;
    CHECK(wh::renderer::match_view::turn_timer_scene(*fixture.match, fixture.manager(), *fixture.settings, look())
              .worm_turn_active);
    fixture.match->data.teams.teams[0].total_health = 0;
    CHECK_FALSE(wh::renderer::match_view::turn_timer_scene(*fixture.match, fixture.manager(), *fixture.settings, look())
                    .worm_turn_active);
    turn.worm = 3;  // team 1's worm 3 has no turn running
    CHECK_FALSE(wh::renderer::match_view::turn_timer_scene(*fixture.match, fixture.manager(), *fixture.settings, look())
                    .worm_turn_active);

    // A colour past the palette has no entry.
    turn.last_team = 2;
    fixture.settings->roster[1].speech_bank = 10;
    CHECK(wh::renderer::match_view::turn_timer_scene(*fixture.match, fixture.manager(), *fixture.settings, look())
              .team_border == 0);
}

TEST_CASE("the team panel reads the teams' records, the roster and the slides", "[hud-binding]") {
    const Fixture fixture;
    const HudSlides slides{.panel = 0x3000, .panel_wanted = true, .panel_out = 0x9000, .replay = 0};
    const std::array<std::optional<ImageId>, 6> flags{ImageId{7}, std::nullopt};
    const wh::renderer::match_view::TeamPanelScene scene = wh::renderer::match_view::team_panel_scene(
        *fixture.match, fixture.manager(), *fixture.settings, look(), slides, flags, 11);
    const wh::renderer::match_view::TeamBarLook& red = scene.teams[0];
    CHECK(red.name == "Red");
    CHECK(red.name_hidden);
    CHECK(red.colour_slot == 2);
    CHECK(red.fill == 103);
    CHECK(red.active);
    CHECK(red.health == 0x4000);
    CHECK(red.flame == 0);
    CHECK(red.flag == ImageId{7});
    const wh::renderer::match_view::TeamBarLook& blue = scene.teams[1];
    CHECK(blue.name == "Bluesixteenchars");  // all 16 bytes, no terminator
    CHECK_FALSE(blue.name_hidden);
    CHECK(blue.colour_slot == 4);
    CHECK(blue.fill == 105);
    CHECK_FALSE(blue.active);
    CHECK(blue.health == 0x8000);
    CHECK(blue.flame == 0x01020304);
    CHECK_FALSE(blue.flag.has_value());
    CHECK(scene.teams[2].name.empty());  // past the match's teams
    CHECK(scene.line_height == 11);
    CHECK(scene.frame == 26);
    CHECK(scene.names_shown);
    CHECK(scene.outer == 108);
    CHECK(scene.border == 107);
    CHECK(scene.highlight == 109);
    CHECK(scene.screen_height == 380);
    CHECK(scene.slide == 0x8000);
    CHECK(scene.slide_low == 0x3000);
    CHECK(scene.slide_high == 0x9000);
}

TEST_CASE("the team panel hides the names from the scheme's 2, and keeps to six teams", "[hud-binding]") {
    Fixture fixture;
    fixture.settings->name_hiding = 2;
    fixture.match->data.teams.team_count = 9;
    fixture.settings->roster[1].speech_bank = 10;  // past the palette: no fill
    const wh::renderer::match_view::TeamPanelScene scene = wh::renderer::match_view::team_panel_scene(
        *fixture.match, fixture.manager(), *fixture.settings, look(), {}, {}, 0);
    CHECK_FALSE(scene.names_shown);
    CHECK(scene.teams[1].fill == 0);
    fixture.settings->name_hiding = -1;  // signed: below 2
    CHECK(wh::renderer::match_view::team_panel_scene(*fixture.match, fixture.manager(), *fixture.settings, look(), {},
                                                     {}, 0)
              .names_shown);
}

TEST_CASE("the replay clock reads the slides, the look and the match's frame", "[hud-binding]") {
    const Fixture fixture;
    const HudSlides slides{.replay = 0x6000};
    const wh::renderer::match_view::ReplayClockScene scene =
        wh::renderer::match_view::replay_clock_scene(*fixture.match, look(), slides);
    CHECK(scene.replay_slide == 0x6000);
    CHECK(scene.screen_width == 640);
    CHECK(scene.screen_height == 400);
    CHECK(scene.blink == 900);
    CHECK(scene.match_frames == 1234);
    CHECK(scene.replay_end == 1500);
    CHECK(scene.background == 108);
    CHECK(scene.border == 101);
}
