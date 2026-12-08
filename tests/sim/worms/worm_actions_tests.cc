// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/send.hh>
#include <worms/worm.hh>
#include <worms/worm_actions.hh>

#include <wh/sim/messages/worm_message.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>

using namespace wh::sim;
using testing::TestMatch;

namespace {

void spend(TestMatch& match, std::int32_t amount, bool force = false, std::int32_t multiplier = 1) {
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1),
               [&](auto&, MatchDelivery& delivery) { spend_health(worm, amount, force, multiplier, delivery); });
}

// The text write_decimal leaves, up to its terminating zero; the bytes past
// it start as 0xFF, so a missing terminator shows.
template <std::size_t N>
std::string decimal(std::int32_t value, std::array<std::uint8_t, N>& text) {
    text.fill(0xFF);
    write_decimal(value, text);
    std::string written;

    for (const std::uint8_t byte : text) {
        if (byte == 0) {
            break;
        }

        written.push_back(static_cast<char>(byte));
    }

    return written;
}

}  // namespace

TEST_CASE("a worm's message reaches the manager with the words it gives", "[worm actions]") {
    TestMatch match({2});
    match.state.data.frame.worm_select = 1;
    match.call(match.worm_id(1, 2),
               [&](auto&, MatchDelivery& delivery) { send_manager(delivery, KeyPressed{.team = 1, .worm = 2}); });
    // Message KEY_PRESSED, a key pressed by worm 2 of team 1: the manager hides the
    // panel later and takes the worm select away ...
    CHECK(match.manager().frame.panel_hide_delay == 50);
    CHECK(match.state.data.frame.worm_select == 0u);
    // ... and passes it down to the team, whose worm it names starts its
    // crate scan.
    CHECK(match.worm(1, 2).block.pickup_scan_pending == 1u);
    CHECK(match.worm(1, 1).block.pickup_scan_pending == 0u);
}

TEST_CASE("a worm loses health and the manager hears how much", "[worm actions]") {
    TestMatch match({1, 1});
    // Worm 1 of team 2 played the turn.
    match.manager().turn.last_team = 2;
    match.manager().turn.last_worm = 1;
    spend(match, 30);
    CHECK(match.record(1, 1).health == 70);
    CHECK(match.record(1, 1).pending_damage == 30u);
    CHECK(match.worm(1, 1).block.damage_taken == 30);
    // Message HEALTH_LOST: 30 lost, knocked out of a state other than KAMIKAZE.
    CHECK(match.manager().turn.damage_dealt == 30u);
    CHECK(match.record(2, 1).damage_to_enemies == 30u);
    CHECK(match.record(1, 1).killer_team == 2u);
}

TEST_CASE("a hit larger than the health takes what is left", "[worm actions]") {
    TestMatch match({1, 1});
    match.manager().turn.last_team = 2;
    match.manager().turn.last_worm = 1;
    match.record(1, 1).health = 20;
    spend(match, 50);
    CHECK(match.record(1, 1).health == 0);
    CHECK(match.record(1, 1).pending_damage == 20u);
    CHECK(match.worm(1, 1).block.damage_taken == 20);
    CHECK(match.manager().turn.damage_dealt == 20u);
    CHECK(match.manager().turn.kills == 1u);
}

TEST_CASE("the multiplier scales the health lost", "[worm actions]") {
    TestMatch match({1});
    spend(match, 5, false, 3);
    CHECK(match.record(1, 1).health == 85);
    CHECK(match.worm(1, 1).block.damage_taken == 15);
}

TEST_CASE("the whole hit is shown when the scheme counts it whole", "[worm actions]") {
    TestMatch match({1});
    match.state.settings.fall_damage_shown_whole = true;
    match.record(1, 1).health = 20;
    spend(match, 50);
    CHECK(match.record(1, 1).health == 0);
    CHECK(match.record(1, 1).pending_damage == 20u);
    CHECK(match.worm(1, 1).block.damage_taken == 50);
    // Even a hit on a dead worm, or a negative one, adds to the figure.
    spend(match, 10);
    CHECK(match.worm(1, 1).block.damage_taken == 60);
    spend(match, -5);
    CHECK(match.worm(1, 1).block.damage_taken == 55);
    CHECK(match.record(1, 1).pending_damage == 20u);
}

TEST_CASE("held-back damage is spent only when forced", "[worm actions]") {
    TestMatch match({1});
    match.state.data.random.score_spending_blocked = 1;
    spend(match, 30);
    CHECK(match.record(1, 1).health == 100);
    CHECK(match.worm(1, 1).block.damage_taken == 0);
    spend(match, 30, true);
    CHECK(match.record(1, 1).health == 70);
}

TEST_CASE("a dead worm loses nothing more and nobody hears of it", "[worm actions]") {
    TestMatch match({1, 1});
    match.manager().turn.last_team = 2;
    match.manager().turn.last_worm = 1;
    match.record(1, 1).health = 0;
    spend(match, 10);
    CHECK(match.record(1, 1).health == 0);
    CHECK(match.record(1, 1).pending_damage == 0u);
    CHECK(match.worm(1, 1).block.damage_taken == 0);
    CHECK(match.manager().turn.damage_dealt == 0u);
}

TEST_CASE("a loss of nothing or less changes nothing", "[worm actions]") {
    TestMatch match({1, 1});
    match.manager().turn.last_team = 2;
    match.manager().turn.last_worm = 1;
    spend(match, 0);
    spend(match, -10);
    CHECK(match.record(1, 1).health == 100);
    CHECK(match.worm(1, 1).block.damage_taken == 0);
    CHECK(match.manager().turn.damage_dealt == 0u);
}

TEST_CASE("a damage figure on show starts over", "[worm actions]") {
    TestMatch match({1});
    WormBlock& block = match.worm(1, 1).block;
    block.health_popup_progress = 0x8000;
    spend(match, 10);
    CHECK(block.health_popup_progress == 0x8000);
    block.health_popup_active = 1;
    spend(match, 10);
    CHECK(block.health_popup_progress == 0);
}

TEST_CASE("a worm in state KAMIKAZE reports its loss as no knock-out", "[worm actions]") {
    TestMatch match({1, 1});
    match.manager().turn.last_team = 2;
    match.manager().turn.last_worm = 1;
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::KAMIKAZE);
    spend(match, 10);
    CHECK(match.record(1, 1).health == 90);
    // The manager counts only knock-outs in the turn's damage.
    CHECK(match.manager().turn.damage_dealt == 0u);
    CHECK(match.record(1, 1).damage_received == 0u);
}

TEST_CASE("putting the weapon away clears it and its shots and tells the manager", "[worm actions]") {
    TestMatch match({1});
    match.state.setup.weapons[5].starts_retreat = 1;
    Worm& worm = match.worm(1, 1);
    worm.block.weapon = 5;
    worm.block.shots = 2;
    worm.block.shot_limit = 3;
    worm.block.repeat_count = 1;
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { weapon_put_away(worm, delivery); });
    CHECK(worm.block.weapon == 0u);
    CHECK(worm.block.shots == 0);
    CHECK(worm.block.shot_limit == 0);
    CHECK(worm.block.repeat_count == 0u);
    // Message WEAPON_PUT_AWAY with weapon 5, which starts the retreat.
    CHECK(match.manager().turn.retreat_active == 1u);
}

TEST_CASE("a worm without a pending cooldown puts its weapon away the same way", "[worm actions]") {
    TestMatch match({1});
    match.state.setup.weapons[6].starts_retreat = 1;
    Worm& worm = match.worm(1, 1);
    worm.block.weapon = 6;
    worm.block.shots = 1;
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { weapon_put_away(worm, delivery); });
    CHECK(worm.block.weapon == 0u);
    CHECK(worm.block.shots == 0);
    CHECK(worm.block.repeat_count == 0u);
    CHECK(match.manager().turn.retreat_active == 1u);
}

TEST_CASE("a figure is written in decimal with a terminating zero", "[worm actions]") {
    std::array<std::uint8_t, 12> text{};
    CHECK(decimal(0, text) == "0");
    CHECK(text[1] == 0);
    CHECK(decimal(1234, text) == "1234");
    CHECK(decimal(-56, text) == "-56");
    CHECK(decimal(std::numeric_limits<std::int32_t>::max(), text) == "2147483647");
}

TEST_CASE("the most negative figure keeps its sign through the negation", "[worm actions]") {
    // Each digit d of 2147483648 comes out as '0' - d, as in WA.exe.
    std::array<std::uint8_t, 12> text{};
    CHECK(decimal(std::numeric_limits<std::int32_t>::min(), text) == "-./,),(-*,(");
}

TEST_CASE("a figure longer than its text is cut short", "[worm actions]") {
    std::array<std::uint8_t, 4> text{};
    CHECK(decimal(12345, text) == "123");
    CHECK(text[3] == 0);
}
