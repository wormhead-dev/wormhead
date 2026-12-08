// SPDX-License-Identifier: GPL-3.0-or-later
// wh::highlights::Recorder on a small match a test sets step by step (no
// step() played): what it makes of worms on and off the rope, projectiles,
// fires and worms that die or drown, and of turns, bursts, uses, explosions
// and tolls told to it.
#include <wh/highlights/recorder.hh>
#include <wh/ids/weapon.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/events/explosion_effects.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/state/fire.hh>
#include <wh/sim/state/projectile.hh>

#include <support/test_match.hh>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

namespace highlights = wh::highlights;
using Catch::Approx;
using wh::ids::Weapon;
using wh::math::Fixed;
using wh::sim::WormState;

namespace {

// Team `team`'s first worm, in `state`, at (x, y) moving `speed_x` a step.
void place_of(wh::sim::testing::TestMatch& match, std::uint32_t team, WormState state, std::int32_t x, std::int32_t y,
              std::int32_t speed_x = 0) {
    wh::sim::EntityBlock& block = match.worm(team, 1).entity.block;
    block.state = static_cast<std::int32_t>(state);
    block.x = Fixed::from_int(x);
    block.y = Fixed::from_int(y);
    block.speed_x = Fixed::from_int(speed_x);
}

// The first team's.
void place(wh::sim::testing::TestMatch& match, WormState state, std::int32_t x, std::int32_t y,
           std::int32_t speed_x = 0) {
    place_of(match, 1, state, x, y, speed_x);
}

}  // namespace

TEST_CASE("a rope run: its attachments, its travel, and its end long off the rope", "[recorder]") {
    const auto match = std::make_unique<wh::sim::testing::TestMatch>(std::initializer_list<int>{1, 1});
    highlights::Recorder recorder;

    place(*match, WormState::SHOOTING_ROPE, 100, 100);
    recorder.after_step(match->state);
    place(*match, WormState::NINJA_ROPE, 110, 100, 10);
    recorder.after_step(match->state);
    // Too far in one step: a teleport, no travel and no speed.
    place(*match, WormState::NINJA_ROPE, 200, 100, 70);
    recorder.after_step(match->state);

    for (std::size_t step = 0; step < 151; ++step) {
        place(*match, WormState::FALLING, 200, 100);
        recorder.after_step(match->state);
    }

    // A rope shot that never takes hold is no run.
    place(*match, WormState::SHOOTING_ROPE, 200, 100);
    recorder.after_step(match->state);
    place(*match, WormState::IDLE, 200, 100);
    recorder.after_step(match->state);

    const highlights::Facts facts = std::move(recorder).finish();

    REQUIRE(facts.rope_runs.size() == 1);
    const highlights::RopeRun& run = facts.rope_runs.front();
    CHECK(run.start == 0);
    CHECK(run.end == 153);
    CHECK(run.team == 1);
    CHECK(run.worm == 1);
    CHECK(run.attachments == 1);
    CHECK(run.rope_steps == 2);
    CHECK(run.path == Approx(10.0));
    CHECK(run.top_speed == Approx(10.0));
    CHECK(facts.seconds.front().most_worms_moving == 1);
    CHECK(facts.team_count == 2);
    CHECK(facts.alliances.at(0) == 0);
    CHECK(facts.alliances.at(1) == 1);
}

TEST_CASE("a rope run ends with its turn, and a worm left hanging ropes on in its next", "[recorder]") {
    const auto match = std::make_unique<wh::sim::testing::TestMatch>(std::initializer_list<int>{1, 1});
    highlights::Recorder recorder;
    const auto step = [&](WormState state, std::int32_t x, std::int32_t speed_x = 0) {
        place(*match, state, x, 100, speed_x);
        recorder.after_step(match->state);
    };

    // Team 1's turn: steps 0 to 3 on the rope, and its end with the worm
    // still hanging.
    recorder.on_event(wh::sim::TurnStarts{.team = 1});
    step(WormState::SHOOTING_ROPE, 100);
    step(WormState::NINJA_ROPE, 110, 10);
    step(WormState::NINJA_ROPE, 120, 10);
    step(WormState::NINJA_ROPE, 130, 10);
    recorder.on_event(wh::sim::TurnEnds{.team = 1});
    step(WormState::NINJA_ROPE, 130);
    step(WormState::NINJA_ROPE, 130);

    // Team 2's turn, steps 6 to 9: team 1's worm hangs on, which is no
    // roping; team 2's worm ropes, and its turn starts the next with no end
    // told.
    recorder.on_event(wh::sim::TurnStarts{.team = 2});
    step(WormState::NINJA_ROPE, 130);
    place_of(*match, 2, WormState::SHOOTING_ROPE, 500, 100);
    step(WormState::NINJA_ROPE, 130);
    place_of(*match, 2, WormState::NINJA_ROPE, 520, 100, 20);
    step(WormState::NINJA_ROPE, 130);
    step(WormState::NINJA_ROPE, 130);

    // Team 1's next turn, from step 10: its worm, still hanging, swings on
    // and lands.
    recorder.on_event(wh::sim::TurnStarts{.team = 1});
    step(WormState::NINJA_ROPE, 130);
    step(WormState::NINJA_ROPE, 142, 12);
    step(WormState::FALLING, 150, 8);
    step(WormState::NINJA_ROPE, 160, 10);
    step(WormState::IDLE, 160);

    const highlights::Facts facts = std::move(recorder).finish();

    REQUIRE(facts.rope_runs.size() == 3);
    const highlights::RopeRun& first = facts.rope_runs[0];
    CHECK(first.start == 0);
    CHECK(first.end == 3);
    CHECK(first.team == 1);
    CHECK(first.attachments == 1);
    CHECK(first.rope_steps == 3);
    CHECK(first.path == Approx(30.0));
    const highlights::RopeRun& other = facts.rope_runs[1];
    CHECK(other.start == 7);
    CHECK(other.end == 9);
    CHECK(other.team == 2);
    CHECK(other.attachments == 1);
    // The hang it began with counts as taking hold.
    const highlights::RopeRun& second = facts.rope_runs[2];
    CHECK(second.start == 10);
    CHECK(second.end == 13);
    CHECK(second.team == 1);
    CHECK(second.attachments == 2);
    CHECK(second.rope_steps == 3);
    CHECK(second.path == Approx(30.0));
    CHECK(second.top_speed == Approx(12.0));
}

TEST_CASE("a burst is one use, from its first shot to its last", "[recorder]") {
    const auto match = std::make_unique<wh::sim::testing::TestMatch>(std::initializer_list<int>{2, 1});
    highlights::Recorder recorder;
    const auto shot = [&](std::int32_t team, std::int32_t worm, Weapon weapon, std::int32_t burst_shots) {
        recorder.on_event(wh::sim::WeaponUsed{
            .team = team, .worm = worm, .burst_shots = burst_shots, .burst_length = 3, .weapon = weapon});
        recorder.after_step(match->state);
    };

    // A later shot of a burst with no use before it is a use.
    shot(1, 1, Weapon::UZI, 2);
    recorder.on_event(wh::sim::TurnStarts{.team = 1});
    // One before this turn does not take it either.
    shot(1, 1, Weapon::UZI, 3);
    shot(1, 1, Weapon::UZI, 1);
    shot(1, 1, Weapon::UZI, 2);
    shot(1, 1, Weapon::UZI, 3);
    // Another weapon, another worm and another team each begin their own.
    shot(1, 1, Weapon::MINIGUN, 2);
    shot(1, 2, Weapon::MINIGUN, 2);
    shot(2, 2, Weapon::MINIGUN, 2);
    // A burst's first shot begins a new use, of the same weapon too.
    shot(2, 2, Weapon::MINIGUN, 1);

    const highlights::Facts facts = std::move(recorder).finish();
    const auto use = [](std::size_t step, std::size_t last, std::int32_t team, std::int32_t worm, Weapon weapon) {
        return highlights::WeaponUse{.step = step,
                                     .last = last,
                                     .team = team,
                                     .worm = worm,
                                     .weapon = weapon,
                                     .since_rope = {},
                                     .since_air = {}};
    };

    CHECK(facts.uses == std::vector{use(0, 0, 1, 1, Weapon::UZI), use(1, 1, 1, 1, Weapon::UZI),
                                    use(2, 4, 1, 1, Weapon::UZI), use(5, 5, 1, 1, Weapon::MINIGUN),
                                    use(6, 6, 1, 2, Weapon::MINIGUN), use(7, 7, 2, 2, Weapon::MINIGUN),
                                    use(8, 8, 2, 2, Weapon::MINIGUN)});
}

TEST_CASE("health lost once the turn is over is marked, and is no damage of its second", "[recorder]") {
    highlights::Recorder recorder;
    recorder.on_event(wh::sim::TurnStarts{.team = 1});
    recorder.on_event(wh::sim::HealthLost{.team = 2, .worm = 1, .amount = 30, .counts = 1});
    recorder.on_event(wh::sim::TurnEnds{.team = 1});
    recorder.on_event(wh::sim::HealthLost{.team = 2, .worm = 2, .amount = 20, .counts = 1});
    recorder.on_event(wh::sim::TurnOver{});
    recorder.on_event(wh::sim::HealthLost{.team = 2, .worm = 1, .amount = 5, .counts = 1});
    recorder.on_event(wh::sim::TurnStarts{.team = 2});
    recorder.on_event(wh::sim::HealthLost{.team = 1, .worm = 1, .amount = 7, .counts = 1});

    const highlights::Facts facts = std::move(recorder).finish();
    const auto hit = [](std::int32_t team, std::int32_t worm, std::int32_t amount, bool after_turn) {
        return highlights::Hit{
            .step = 0, .team = team, .worm = worm, .amount = amount, .counts = true, .after_turn = after_turn};
    };

    CHECK(facts.hits ==
          std::vector{hit(2, 1, 30, false), hit(2, 2, 20, false), hit(2, 1, 5, true), hit(1, 1, 7, false)});
    REQUIRE(facts.seconds.size() == 1);
    CHECK(facts.seconds.front().damage == 30 + 20 + 7);
}

TEST_CASE("a projectile's flight, its bounce, and one still flying at the end", "[recorder]") {
    const auto match = std::make_unique<wh::sim::testing::TestMatch>(std::initializer_list<int>{1});
    highlights::Recorder recorder;
    wh::sim::Projectile shell{};
    shell.block.launch.team = 1;
    shell.block.launch.worm = 1;
    shell.entity.block.x = Fixed::from_int(10);
    shell.entity.block.y = Fixed::from_int(20);
    shell.entity.block.speed_x = Fixed::from_int(3);
    const wh::sim::ObjectId id = match->state.objects.add(match->root, shell);
    match->state.objects.add(match->root, wh::sim::Fire{});

    recorder.after_step(match->state);
    wh::sim::EntityBlock& block = match->state.objects.get<wh::sim::Projectile>(id).entity.block;
    block.x = Fixed::from_int(13);
    block.y = Fixed::from_int(24);
    block.speed_x = Fixed::from_int(-3);  // turned back: a bounce
    recorder.after_step(match->state);

    const highlights::Facts facts = std::move(recorder).finish();

    REQUIRE(facts.flights.size() == 1);
    const highlights::Flight& flight = facts.flights.front();
    CHECK(flight.first == 0);
    CHECK(flight.last == 1);
    CHECK(flight.team == 1);
    CHECK(flight.worm == 1);
    CHECK(flight.start_x == Approx(10.0));
    CHECK(flight.end_y == Approx(24.0));
    CHECK(flight.bounces == 1);
    CHECK(facts.seconds.front().most_projectiles == 1);
    CHECK(facts.seconds.front().most_fires == 1);
    CHECK(facts.seconds.front().most_moving == 1);
}

TEST_CASE("a worm that starts drowning with health left dies, its killer its record's", "[recorder]") {
    const auto match = std::make_unique<wh::sim::testing::TestMatch>(std::initializer_list<int>{1, 1});
    highlights::Recorder recorder;
    recorder.after_step(match->state);
    match->record(1, 1).killer_team = 2;
    match->record(1, 1).killer_slot = 1;
    place(*match, WormState::DROWNING, 100, 900);
    recorder.after_step(match->state);
    recorder.after_step(match->state);

    const highlights::Facts facts = std::move(recorder).finish();

    CHECK(facts.drownings == std::vector<highlights::Drowning>{{.step = 1, .team = 1, .worm = 1}});
    CHECK(facts.deaths == std::vector<highlights::Death>{
                              {.step = 1, .team = 1, .worm = 1, .killer_team = 2, .killer_worm = 1, .drowned = true}});
    CHECK(facts.seconds.front().deaths == 1);
}

TEST_CASE("a projectile no longer there has landed, and one too slow or keeping its way has not bounced",
          "[recorder]") {
    const auto match = std::make_unique<wh::sim::testing::TestMatch>(std::initializer_list<int>{1});
    highlights::Recorder recorder;
    wh::sim::Projectile shell{};
    shell.block.launch.team = 1;
    shell.block.launch.worm = 1;
    shell.entity.block.x = Fixed::from_int(10);
    shell.entity.block.y = Fixed::from_int(20);
    shell.entity.block.speed_x = Fixed::from_int(3);
    const wh::sim::ObjectId id = match->state.objects.add(match->root, shell);
    wh::sim::EntityBlock& block = match->state.objects.get<wh::sim::Projectile>(id).entity.block;
    const auto step = [&](std::int32_t x, Fixed speed_x) {
        block.x = Fixed::from_int(x);
        block.speed_x = speed_x;
        recorder.after_step(match->state);
    };

    step(10, Fixed::from_int(3));
    // On its way.
    step(13, Fixed::from_int(3));
    // Slowed to a quarter of a pixel a step, then turned back from it.
    step(14, Fixed::from_raw(0x4000));
    step(11, Fixed::from_int(-3));
    match->state.objects.remove(id);
    match->state.objects.sweep();
    recorder.after_step(match->state);
    recorder.after_step(match->state);

    const highlights::Facts facts = std::move(recorder).finish();

    CHECK(facts.flights == std::vector<highlights::Flight>{{.first = 0,
                                                            .last = 3,
                                                            .team = 1,
                                                            .worm = 1,
                                                            .start_x = 10.0,
                                                            .start_y = 20.0,
                                                            .end_x = 11.0,
                                                            .end_y = 20.0,
                                                            .bounces = 0}});
}

TEST_CASE("a use counts the steps since its worm was last on the rope and in the air", "[recorder]") {
    const auto match = std::make_unique<wh::sim::testing::TestMatch>(std::initializer_list<int>{1});
    highlights::Recorder recorder;
    place(*match, WormState::NINJA_ROPE, 100, 100);
    recorder.after_step(match->state);
    place(*match, WormState::FALLING, 100, 100);
    recorder.after_step(match->state);
    place(*match, WormState::IDLE, 100, 100);
    recorder.after_step(match->state);
    recorder.on_event(wh::sim::WeaponUsed{.team = 1, .worm = 1, .weapon = Weapon::BAZOOKA});

    const highlights::Facts facts = std::move(recorder).finish();

    CHECK(facts.uses == std::vector<highlights::WeaponUse>{{.step = 3,
                                                            .last = 3,
                                                            .team = 1,
                                                            .worm = 1,
                                                            .weapon = Weapon::BAZOOKA,
                                                            .since_rope = 3U,
                                                            .since_air = 2U}});
    CHECK(facts.rope_runs == std::vector<highlights::RopeRun>{{.start = 0,
                                                               .end = 1,
                                                               .team = 1,
                                                               .worm = 1,
                                                               .attachments = 1,
                                                               .rope_steps = 1,
                                                               .path = 0.0,
                                                               .top_speed = 0.0}});
}

TEST_CASE("an explosion is counted in its second", "[recorder]") {
    highlights::Recorder recorder;
    recorder.on_event(wh::sim::ExplosionEffects{});
    recorder.on_event(wh::sim::ExplosionEffects{});

    const highlights::Facts facts = std::move(recorder).finish();

    REQUIRE(facts.seconds.size() == 1);
    CHECK(facts.seconds.front().explosions == 2);
}

TEST_CASE("a worm whose health reaches 0 on land dies, not drowned", "[recorder]") {
    const auto match = std::make_unique<wh::sim::testing::TestMatch>(std::initializer_list<int>{1});
    highlights::Recorder recorder;
    recorder.after_step(match->state);
    match->record(1, 1).health = 0;
    recorder.after_step(match->state);
    recorder.after_step(match->state);

    const highlights::Facts facts = std::move(recorder).finish();

    CHECK(facts.deaths == std::vector<highlights::Death>{
                              {.step = 1, .team = 1, .worm = 1, .killer_team = 0, .killer_worm = 0, .drowned = false}});
    CHECK(facts.drownings.empty());
}
