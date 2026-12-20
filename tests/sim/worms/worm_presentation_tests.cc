// SPDX-License-Identifier: GPL-3.0-or-later
// A worm's presentation tick (worm_presentation.cc): the
// display's message PRESENTATION between steps (LocalInput::display_ticks).
#include <weapons/weapon_settings.hh>
#include <worms/worm.hh>
#include <worms/worm_presentation.hh>

#include <wh/sim/match.hh>
#include <wh/sim/state/realtime.hh>
#include <wh/sim/state/weapon_def.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <utility>

using namespace wh::sim;
using testing::TestMatch;

namespace {

// Team 1's worm with its turn, idle for `ticks` frames, at rest.
void idle_for(TestMatch& match, std::int32_t ticks) {
    Worm& worm = match.worm(1, 1);
    worm.block.has_turn = 1;
    worm.block.idle_ticks = ticks;
}

void tick(TestMatch& match) {
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { present_worm(match.worm(1, 1), delivery); });
}

void call_out(TestMatch& match) {
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { idle_call_out(match.worm(1, 1), delivery); });
}

}  // namespace

TEST_CASE("a worm idle with its turn for 500 frames calls out and counts again", "[presentation]") {
    for (const auto& [ticks, calls] : {std::pair{500, true}, std::pair{499, false}}) {
        CAPTURE(ticks);
        TestMatch match({1});
        idle_for(match, ticks);
        tick(match);
        const Worm& worm = match.worm(1, 1);
        CHECK((worm.block.idle_ticks == 0) == calls);
        CHECK((worm.shown.aim_fade.target == 0x10000) == calls);
    }
}

TEST_CASE("an idle worm with no weapon aiming at a point or with a direction asks the camera to look",
          "[presentation]") {
    struct Case {
        std::uint32_t weapon;
        AimStyle style;
        std::uint8_t direction;
        bool looks;
    };

    // No weapon, a placed one, one aimed at a point and one with a direction.
    for (const Case& entry : {Case{0, AimStyle::PLACED, 0, true}, Case{5, AimStyle::PLACED, 0, true},
                              Case{5, AimStyle::TARGETED, 0, false}, Case{5, AimStyle::TARGETED, 1, false}}) {
        TestMatch match({1});
        idle_for(match, 500);
        WeaponDef& weapon = match.state.setup.weapons[5];
        weapon.aim_style = entry.style;
        change_strike_settings(weapon, [&](AirStrikeWeapon& strike) { strike.drop_speed = entry.direction; });
        match.worm(1, 1).block.weapon = entry.weapon;
        tick(match);
        CAPTURE(entry.weapon, entry.direction);
        CHECK((match.worm(1, 1).look_requested == 1) == entry.looks);
    }

    // A worm not idle long enough asks nothing.
    TestMatch match({1});
    idle_for(match, 499);
    tick(match);
    CHECK(match.worm(1, 1).look_requested == 0);
}

TEST_CASE("an idle worm whose tags and aim display both show does not call out", "[presentation]") {
    TestMatch match({1});
    idle_for(match, 600);
    WormShown& shown = match.worm(1, 1).shown;
    shown.aim_fade = {.value = 0x10000, .target = 0x10000};
    shown.tag_fade = {.value = 0x10000, .target = 0x10000};
    tick(match);
    CHECK(match.worm(1, 1).block.idle_ticks == 600);
}

TEST_CASE("an idle worm whose turn is ending or whose charge is held shows its tags but keeps counting",
          "[presentation]") {
    TestMatch charged({1});
    idle_for(charged, 600);
    charged.worm(1, 1).block.charge_suspended = 1;
    tick(charged);
    CHECK(charged.worm(1, 1).block.idle_ticks == 600);
    CHECK(charged.worm(1, 1).shown.tag_fade.target == 0x10000);
    // A worm without its turn is not idle.
    TestMatch waiting({1});
    idle_for(waiting, 600);
    waiting.worm(1, 1).block.has_turn = 0;
    tick(waiting);
    CHECK(waiting.worm(1, 1).block.idle_ticks == 600);
}

TEST_CASE("under WORMHEAD's realtime rule a worm idle with its turn calls out in its frame", "[presentation]") {
    // The frame's presentation tick leaves the call to the frame's own.
    TestMatch match_tick({1});
    enable_realtime(match_tick.state, RealtimeRule{});
    idle_for(match_tick, 500);
    tick(match_tick);
    CHECK(match_tick.worm(1, 1).block.idle_ticks == 500);

    for (const auto& [ticks, calls] : {std::pair{500, true}, std::pair{499, false}}) {
        CAPTURE(ticks);
        TestMatch match({1});
        enable_realtime(match.state, RealtimeRule{});
        idle_for(match, ticks);
        call_out(match);
        CHECK((match.worm(1, 1).block.idle_ticks == 0) == calls);
    }

    TestMatch waiting({1});
    enable_realtime(waiting.state, RealtimeRule{});
    idle_for(waiting, 500);
    waiting.worm(1, 1).block.has_turn = 0;
    call_out(waiting);
    CHECK(waiting.worm(1, 1).block.idle_ticks == 500);
}

TEST_CASE("the tags and the aim display ease a twentieth of the way, at least 524", "[presentation]") {
    TestMatch match({1});
    idle_for(match, 0);
    WormShown& shown = match.worm(1, 1).shown;
    shown.tag_fade = {.value = 0, .target = 0x10000};
    shown.tag_grow = {.value = 0x10000, .target = 0x10000 - 300};
    shown.aim_fade = {.value = 0x10000, .target = 0};
    shown.aim_grow = {.value = 0, .target = 6000};
    tick(match);
    CHECK(shown.tag_fade.value == 3276);       // 0x10000 * 3276 >> 16
    CHECK(shown.tag_grow.value == 0x10000 - 300);  // within 524: there
    CHECK(shown.aim_fade.value == 0x10000 - 3276);
    CHECK(shown.aim_grow.value == 524);       // 6000 * 3276 >> 16 is 299: at least 524
}

TEST_CASE("the weapon icon's pop eases a tenth of the way and drops the turn's worm's tags", "[presentation]") {
    TestMatch match({1});
    idle_for(match, 0);
    WormShown& shown = match.worm(1, 1).shown;
    shown.icon_pop = {.value = 0, .target = 0x10000};
    tick(match);
    CHECK(shown.icon_pop.value == 6553);
    CHECK(shown.tag_fade.target == 0);
    // Within its least step it arrives; away from it, nothing drops.
    shown.icon_pop = {.value = 0x10000 - 100, .target = 0x10000};
    shown.tag_fade.target = 0x10000;
    match.worm(1, 1).block.has_turn = 0;
    tick(match);
    CHECK(shown.icon_pop.value == 0x10000);
    CHECK(shown.tag_fade.target == 0x10000);
    shown.icon_pop = {.value = 0x10000, .target = 0};
    tick(match);
    CHECK(shown.icon_pop.value == 0x10000 - 6553);
}

TEST_CASE("a step takes the display's ticks before its commands", "[presentation]") {
    for (const auto& [ticks, calls] : {std::pair{1, true}, std::pair{0, false}}) {
        CAPTURE(ticks);
        TestMatch match({1});
        idle_for(match, 500);
        step(match.state, {}, LocalInput{.display_ticks = ticks});
        // The tick resets the count before the frame counts it again.
        CHECK((match.worm(1, 1).block.idle_ticks <= 1) == calls);
    }
}

TEST_CASE("an idle worm whose aim display shows but whose tags have faded calls out", "[presentation]") {
    TestMatch match({1});
    idle_for(match, 600);
    WormShown& shown = match.worm(1, 1).shown;
    shown.aim_fade = {.value = 0x10000, .target = 0x10000};
    shown.tag_fade = {.value = 0, .target = 0};
    tick(match);
    CHECK(match.worm(1, 1).block.idle_ticks == 0);
}

TEST_CASE("a value easing down a short way steps down by 524", "[presentation]") {
    TestMatch match({1});
    idle_for(match, 0);
    WormShown& shown = match.worm(1, 1).shown;
    shown.aim_grow = {.value = 6000, .target = 0};
    tick(match);
    CHECK(shown.aim_grow.value == 6000 - 524);  // -6000 * 3276 >> 16 is -300: at least 524 down
}

TEST_CASE("the weapon icon's pop eases a tenth of a long way", "[presentation]") {
    TestMatch match({1});
    idle_for(match, 0);
    WormShown& shown = match.worm(1, 1).shown;
    shown.icon_pop = {.value = 0, .target = 0x20000};
    tick(match);
    CHECK(shown.icon_pop.value == 13106);  // 0x20000 * 6553 >> 16, more than the least step
}

TEST_CASE("a worm idle in an odd 31-frame half says the other line", "[presentation]") {
    TestMatch match({1});
    idle_for(match, 500);
    match.state.data.frame.frame = 31;
    tick(match);
    CHECK(match.worm(1, 1).block.idle_ticks == 0);
}