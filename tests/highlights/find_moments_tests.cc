// SPDX-License-Identifier: GPL-3.0-or-later
// wh::highlights::find_moments on facts built by hand: what makes a moment,
// whose it is, and how it scores.
#include <wh/highlights/facts.hh>
#include <wh/highlights/find_moments.hh>
#include <wh/highlights/moment.hh>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace highlights = wh::highlights;
using Catch::Approx;
using highlights::Death;
using highlights::Facts;
using highlights::Flight;
using highlights::Hit;
using highlights::WeaponUse;
using wh::ids::Weapon;

namespace {

// Two teams in two alliances, team 1's turn from step 0 and team 2's from
// step 1000, 60 seconds long.
Facts two_teams() {
    Facts facts;
    facts.steps = 3000;
    facts.team_count = 2;
    facts.alliances = {0, 1, 0, 0, 0, 0};
    facts.turns = {{.step = 0, .team = 1}, {.step = 1000, .team = 2}};
    facts.seconds.resize(60);
    return facts;
}

WeaponUse use(std::size_t step, Weapon weapon, std::int32_t team = 1, std::int32_t worm = 1) {
    return {
        .step = step, .last = step, .team = team, .worm = worm, .weapon = weapon, .since_rope = {}, .since_air = {}};
}

Hit hit(std::size_t step, std::int32_t amount, std::int32_t team = 2, std::int32_t worm = 1) {
    return {.step = step, .team = team, .worm = worm, .amount = amount, .counts = true, .after_turn = false};
}

Death death(std::size_t step, std::int32_t team, std::int32_t worm, bool drowned = false, std::int32_t killer_team = 1,
            std::int32_t killer_worm = 1) {
    return {.step = step,
            .team = team,
            .worm = worm,
            .killer_team = killer_team,
            .killer_worm = killer_worm,
            .drowned = drowned};
}

}  // namespace

TEST_CASE("a shot that hurts enemies is a moment, scored by its damage", "[find_moments]") {
    Facts facts = two_teams();
    facts.uses = {use(10, Weapon::BAZOOKA)};
    facts.hits = {hit(20, 40), hit(25, 30, 1, 2)};

    const auto shots = highlights::find_moments(facts).shots;

    REQUIRE(shots.size() == 1);
    const highlights::Moment<highlights::Shot>& moment = shots.front();
    const auto& shot = moment.what;
    CHECK(moment.from == 10);
    CHECK(moment.to == 20);  // its last hit on an enemy
    CHECK(moment.turn == 1);
    CHECK(moment.team == 1);
    CHECK(moment.worm == 1);
    CHECK(moment.score == Approx(40.0));
    CHECK(shot.weapon == Weapon::BAZOOKA);
    CHECK(shot.damage == 40);
    CHECK(shot.enemies_hurt == 1);
    CHECK(shot.kills == 0);
    CHECK_FALSE(shot.from_rope);
    CHECK_FALSE(shot.in_air);
}

TEST_CASE("a shot that hurts only its own alliance, or nobody, is no moment", "[find_moments]") {
    Facts facts = two_teams();
    facts.alliances = {0, 0, 0, 0, 0, 0};
    facts.uses = {use(10, Weapon::BAZOOKA), use(1100, Weapon::GRENADE, 2)};
    facts.hits = {hit(20, 40)};

    CHECK(highlights::find_moments(facts).shots.empty());
}

TEST_CASE("poison, the water and a hit before any use count for nobody", "[find_moments]") {
    Facts facts = two_teams();
    facts.turns.front().step = 5;
    facts.uses = {use(10, Weapon::BAZOOKA)};
    Hit poison = hit(20, 5);
    poison.counts = false;
    facts.hits = {hit(2, 50), poison, hit(31, 10)};
    facts.drownings = {{.step = 30, .team = 2, .worm = 1}};

    CHECK(highlights::find_moments(facts).shots.empty());

    facts.hits.push_back(hit(40, 7));
    facts.drownings.push_back({.step = 50, .team = 2, .worm = 1});
    // Another team's worm or another worm of the team drowning then is not
    // the hit worm's loss.
    facts.drownings.push_back({.step = 40, .team = 1, .worm = 1});
    facts.drownings.push_back({.step = 40, .team = 2, .worm = 2});
    const auto shots = highlights::find_moments(facts).shots;

    REQUIRE(shots.size() == 1);
    CHECK(shots.front().what.damage == 7);
}

TEST_CASE("a move after the shot does not take its damage away, and a utility is no shot", "[find_moments]") {
    Facts facts = two_teams();
    facts.uses = {use(5, Weapon::TELEPORT), use(100, Weapon::DYNAMITE), use(150, Weapon::PARACHUTE)};
    facts.hits = {hit(50, 20), hit(350, 75)};
    facts.deaths = {death(350, 2, 1)};

    const auto shots = highlights::find_moments(facts).shots;

    // The hit before the dynamite is nobody's; the blast is the dynamite's.
    REQUIRE(shots.size() == 1);
    CHECK(shots.front().what.weapon == Weapon::DYNAMITE);
    CHECK(shots.front().what.damage == 75);
    CHECK(shots.front().what.kills == 1);
    CHECK(shots.front().from == 100);
    CHECK(shots.front().to == 350);
    CHECK(shots.front().score == Approx(75.0 + 45.0));
}

TEST_CASE("what worms lose once the turn is over is no shot's damage", "[find_moments]") {
    Facts facts = two_teams();
    facts.uses = {use(100, Weapon::BAZOOKA)};
    // Poison's toll or sudden death's, on two enemies, before the next turn.
    Hit toll = hit(900, 5);
    toll.after_turn = true;
    Hit other = hit(900, 5, 2, 2);
    other.after_turn = true;
    facts.hits = {toll, other};

    CHECK(highlights::find_moments(facts).shots.empty());

    facts.hits.push_back(hit(150, 30));
    const auto shots = highlights::find_moments(facts).shots;

    REQUIRE(shots.size() == 1);
    CHECK(shots.front().what.damage == 30);
    CHECK(shots.front().what.enemies_hurt == 1);
    CHECK(shots.front().to == 150);
}

TEST_CASE("a burst is one shot: its bullets' damage together, from its first to its last", "[find_moments]") {
    Facts facts = two_teams();
    WeaponUse burst = use(100, Weapon::UZI);
    burst.last = 145;
    facts.uses = {burst};

    for (std::size_t bullet = 0; bullet < 10; ++bullet) {
        facts.hits.push_back(hit(102 + 5 * bullet, 5));
    }

    facts.deaths = {death(147, 2, 1)};
    // A projectile launched by a later shot of the burst is the burst's.
    facts.flights = {Flight{.first = 147, .last = 160, .team = 1, .worm = 1, .end_x = 100.0},
                     Flight{.first = 149, .last = 190, .team = 1, .worm = 1, .end_x = 900.0}};

    const auto shots = highlights::find_moments(facts).shots;

    REQUIRE(shots.size() == 1);
    CHECK(shots.front().what.damage == 50);
    CHECK(shots.front().what.enemies_hurt == 1);
    CHECK(shots.front().what.kills == 1);
    CHECK(shots.front().what.distance == Approx(100.0));
    CHECK(shots.front().from == 100);
    CHECK(shots.front().to == 160);
    CHECK(shots.front().score == Approx(50.0 + 45.0 + 4.0));

    // Without a kill or a flight it still lasts until its last bullet.
    facts.deaths.clear();
    facts.flights.clear();
    facts.hits = {hit(102, 5)};
    const auto short_hit = highlights::find_moments(facts).shots;

    REQUIRE(short_hit.size() == 1);
    CHECK(short_hit.front().to == 145);
}

TEST_CASE("a kill goes to the killer's last shot, and drownings and more kills score more", "[find_moments]") {
    Facts facts = two_teams();
    facts.team_count = 3;
    facts.alliances = {0, 1, 2, 0, 0, 0};
    facts.uses = {use(5, Weapon::GIRDER), use(10, Weapon::SHOTGUN), use(20, Weapon::BAZOOKA)};
    facts.hits = {hit(30, 60), hit(31, 60, 3, 1)};
    facts.deaths = {death(40, 2, 1), death(90, 3, 1, true)};

    const auto shots = highlights::find_moments(facts).shots;

    REQUIRE(shots.size() == 1);
    const auto& shot = shots.front().what;
    CHECK(shot.weapon == Weapon::BAZOOKA);
    CHECK(shot.kills == 2);
    CHECK(shot.drowned == 1);
    CHECK(shot.enemies_hurt == 2);
    CHECK_FALSE(shot.chain);
    CHECK(shots.front().to == 90);
    // 120 damage, 2 kills, 1 drowned, 1 kill past the first.
    CHECK(shots.front().score == Approx(120.0 + 2 * 45.0 + 15.0 + 30.0));
}

TEST_CASE("a kill by nobody, an ally, or long after the shot is nobody's", "[find_moments]") {
    Facts facts = two_teams();
    facts.team_count = 3;
    facts.alliances = {0, 1, 1, 0, 0, 0};
    facts.uses = {use(10, Weapon::BAZOOKA), use(1100, Weapon::GRENADE, 2)};
    facts.hits = {hit(20, 10)};
    facts.deaths = {death(30, 2, 1, false, 0, 0), death(1200, 3, 1, false, 2, 1), death(1700, 2, 2), death(1300, 2, 3)};

    const auto shots = highlights::find_moments(facts).shots;

    REQUIRE(shots.size() == 1);
    CHECK(shots.front().what.kills == 0);

    // In time for the shot, but too long into the next turn.
    facts.turns[1].step = 20;
    facts.hits = {hit(15, 10)};
    facts.deaths = {death(400, 2, 1)};
    const auto late = highlights::find_moments(facts).shots;

    REQUIRE(late.size() == 1);
    CHECK(late.front().what.kills == 0);
}

TEST_CASE("three kills long after the shot are a chain", "[find_moments]") {
    Facts facts = two_teams();
    facts.uses = {use(10, Weapon::LONGBOW)};
    facts.deaths = {death(20, 2, 1), death(300, 2, 2), death(700, 2, 3)};

    const auto shots = highlights::find_moments(facts).shots;

    REQUIRE(shots.size() == 1);
    CHECK(shots.front().what.chain);
    CHECK(shots.front().to == 700);

    facts.deaths = {death(20, 2, 1), death(30, 2, 2), death(40, 2, 3)};
    const auto quick = highlights::find_moments(facts).shots;

    REQUIRE(quick.size() == 1);
    CHECK_FALSE(quick.front().what.chain);
}

TEST_CASE("a kill goes to the shot before it, not to one after", "[find_moments]") {
    Facts facts = two_teams();
    facts.uses = {use(10, Weapon::BAZOOKA), use(50, Weapon::SHOTGUN)};
    facts.deaths = {death(40, 2, 1)};

    const auto shots = highlights::find_moments(facts).shots;

    REQUIRE(shots.size() == 1);
    CHECK(shots.front().what.weapon == Weapon::BAZOOKA);
    CHECK(shots.front().what.kills == 1);
}

TEST_CASE("a team the match does not have is no one's ally", "[find_moments]") {
    Facts facts = two_teams();
    facts.uses = {use(10, Weapon::BAZOOKA)};
    facts.hits = {hit(20, 40, 9), hit(25, 10, 0)};

    const auto shots = highlights::find_moments(facts).shots;

    REQUIRE(shots.size() == 1);
    CHECK(shots.front().what.damage == 50);
}

TEST_CASE("from the rope or in mid-air scores more", "[find_moments]") {
    Facts facts = two_teams();
    WeaponUse roped = use(10, Weapon::DYNAMITE);
    roped.since_rope = 12U;
    roped.since_air = 0U;
    WeaponUse flying = use(20, Weapon::SHEEP, 1, 2);
    flying.since_rope = 13U;
    flying.since_air = 12U;
    WeaponUse late = use(30, Weapon::MINE, 1, 3);
    late.since_air = 13U;
    facts.uses = {roped, flying, late};
    facts.hits = {hit(15, 10), hit(25, 10), hit(35, 10)};

    const auto shots = highlights::find_moments(facts).shots;

    REQUIRE(shots.size() == 3);
    CHECK(shots[0].what.from_rope);
    CHECK(shots[0].score == Approx(55.0));
    CHECK(shots[1].what.in_air);
    CHECK(shots[1].score == Approx(35.0));
    CHECK(shots[2].score == Approx(10.0));
}

TEST_CASE("the farthest projectile's distance scores, and a grenade's bounces", "[find_moments]") {
    Facts facts = two_teams();
    facts.uses = {use(10, Weapon::GRENADE), use(500, Weapon::BAZOOKA, 1, 2)};
    facts.hits = {hit(200, 10), hit(600, 10)};
    facts.flights = {
        Flight{.first = 8, .last = 20, .team = 1, .worm = 1, .end_x = 3000.0},  // before the throw
        Flight{.first = 12, .last = 150, .team = 1, .worm = 1, .end_x = 300.0, .end_y = 400.0, .bounces = 6},
        Flight{.first = 13, .last = 160, .team = 1, .worm = 1, .end_x = 30.0, .bounces = 1},
        Flight{.first = 14, .last = 20, .team = 1, .worm = 1, .end_x = 3000.0},  // launched too late
        Flight{.first = 12, .last = 20, .team = 2, .worm = 1, .end_x = 3000.0},  // someone else's
        Flight{.first = 501, .last = 560, .team = 1, .worm = 2, .end_x = 2000.0, .bounces = 3},
        Flight{.first = 1001, .last = 1100, .team = 1, .worm = 1, .end_x = 3000.0},  // in the next turn
    };

    const auto shots = highlights::find_moments(facts).shots;

    REQUIRE(shots.size() == 2);
    const auto& grenade = shots[0].what;
    CHECK(grenade.weapon == Weapon::GRENADE);
    CHECK(grenade.distance == Approx(500.0));
    CHECK(grenade.bounces == 6);
    CHECK(grenade.flight_steps == 138);
    CHECK(shots[0].to == 200);  // its hit comes after its landing
    CHECK(shots[0].score == Approx(10.0 + 20.0 + 4 * 8.0));  // at most 4 bounces count
    const auto& bazooka = shots[1].what;
    CHECK(bazooka.weapon == Weapon::BAZOOKA);
    CHECK(bazooka.distance == Approx(2000.0));
    CHECK(shots[1].score == Approx(10.0 + 40.0));  // the distance's part is at most 40
}

TEST_CASE("a turn with two kills or more for the team whose turn it is", "[find_moments]") {
    Facts facts = two_teams();
    facts.uses = {use(10, Weapon::MINIGUN), use(20, Weapon::FASTWALK), use(30, Weapon::MINIGUN),
                  use(500, Weapon::BAZOOKA, 2), use(1100, Weapon::BAZOOKA, 2)};
    facts.deaths = {death(40, 2, 1, true), death(50, 2, 2, true), death(1200, 1, 1, false, 2, 1)};

    auto turns = highlights::find_moments(facts).turns;

    REQUIRE(turns.size() == 1);
    const auto& kills = turns.front().what;
    CHECK(turns.front().from == 0);
    CHECK(turns.front().to == 1000);
    CHECK(turns.front().turn == 1);
    CHECK(turns.front().team == 1);
    CHECK(turns.front().worm == 1);
    CHECK(kills.kills == 2);
    CHECK(kills.drowned == 2);
    CHECK(kills.weapons == std::vector{Weapon::MINIGUN});
    CHECK(turns.front().score == Approx(2 * 60.0 + 2 * 10.0));
    CHECK(highlights::find_moments(facts) == highlights::find_moments(facts));

    // Two shooters: no one worm's; the last turn runs to the end.
    facts.uses = {use(1100, Weapon::BAZOOKA, 2, 1), use(1150, Weapon::UZI, 2, 2)};
    facts.deaths = {death(1120, 1, 1, false, 2, 1), death(1160, 1, 2, false, 2, 2)};
    turns = highlights::find_moments(facts).turns;

    REQUIRE(turns.size() == 1);
    CHECK(turns.front().worm == 0);
    CHECK(turns.front().to == 3000);
    CHECK(turns.front().what.weapons == std::vector{Weapon::BAZOOKA, Weapon::UZI});
}

TEST_CASE("a rope run of some length is a stunt, scored by its roping", "[find_moments]") {
    Facts facts = two_teams();
    facts.rope_runs = {
        {.start = 100,
         .end = 400,
         .team = 1,
         .worm = 1,
         .attachments = 40,
         .rope_steps = 250,
         .path = 9000.0,
         .top_speed = 20.0},
        // One swing and down: no stunt.
        {.start = 500,
         .end = 560,
         .team = 1,
         .worm = 1,
         .attachments = 4,
         .rope_steps = 50,
         .path = 600.0,
         .top_speed = 12.0},
        {.start = 1100,
         .end = 1300,
         .team = 2,
         .worm = 1,
         .attachments = 5,
         .rope_steps = 150,
         .path = 1500.0,
         .top_speed = 10.0},
        {.start = 1400,
         .end = 2400,
         .team = 2,
         .worm = 1,
         .attachments = 60,
         .rope_steps = 900,
         .path = 30000.0,
         .top_speed = 22.0},
    };

    const auto ropes = highlights::find_moments(facts).rope_stunts;

    // Best first: no cap on how long a run may score.
    REQUIRE(ropes.size() == 3);
    CHECK(ropes[0].from == 1400);
    CHECK(ropes[0].score == Approx(60 * 3.0 + 30000.0 / 150.0 + 22.0));
    CHECK(ropes[1].from == 100);
    CHECK(ropes[1].to == 400);
    CHECK(ropes[1].turn == 1);
    CHECK(ropes[1].team == 1);
    CHECK(ropes[1].worm == 1);
    CHECK(ropes[1].score == Approx(40 * 3.0 + 9000.0 / 150.0 + 20.0));
    CHECK(ropes[1].what.attachments == 40);
    CHECK(ropes[1].what.path == Approx(9000.0));
    CHECK(ropes[1].what.top_speed == Approx(20.0));
    CHECK(ropes[1].what.fired.empty());
    CHECK(ropes[2].from == 1100);
    CHECK(ropes[2].turn == 2);
    CHECK(ropes[2].score == Approx(5 * 3.0 + 1500.0 / 150.0 + 10.0));
}

TEST_CASE("what a worm fires from the rope is its run's, and makes a short run a stunt when it hurts",
          "[find_moments]") {
    Facts facts = two_teams();
    facts.rope_runs = {{.start = 100,
                        .end = 400,
                        .team = 1,
                        .worm = 1,
                        .attachments = 2,
                        .rope_steps = 250,
                        .path = 900.0,
                        .top_speed = 20.0}};
    WeaponUse fired = use(410, Weapon::DYNAMITE);
    fired.since_rope = 5U;
    WeaponUse rope = use(200, Weapon::NINJA_ROPE);
    rope.since_rope = 0U;
    WeaponUse walking = use(90, Weapon::BAZOOKA);
    WeaponUse after = use(411, Weapon::MINE);
    after.since_rope = 6U;
    WeaponUse other_worm = use(300, Weapon::SHEEP, 1, 2);
    other_worm.since_rope = 1U;
    WeaponUse other_team = use(300, Weapon::SHEEP, 2, 1);
    other_team.since_rope = 1U;
    WeaponUse before = use(95, Weapon::SHEEP);
    before.since_rope = 1U;
    WeaponUse chute = use(350, Weapon::PARACHUTE);
    chute.since_rope = 2U;
    WeaponUse on_foot = use(380, Weapon::SHOTGUN);
    on_foot.since_rope = 100U;
    facts.uses = {walking, before, rope, other_worm, other_team, chute, on_foot, fired, after};

    // Fired, but nobody hurt: still no stunt.
    CHECK(highlights::find_moments(facts).rope_stunts.empty());

    facts.hits = {hit(410, 1), hit(411, 1), hit(420, 100)};
    auto ropes = highlights::find_moments(facts).rope_stunts;

    REQUIRE(ropes.size() == 1);
    CHECK(ropes.front().what.attachments == 2);
    CHECK(ropes.front().what.fired == std::vector{Weapon::DYNAMITE});
    CHECK(ropes.front().what.fired_damage == 1);
    CHECK(ropes.front().what.fired_kills == 0);
    CHECK(ropes.front().score == Approx(2 * 3.0 + 900.0 / 150.0 + 20.0 + 1.0));

    // A kill alone does it too.
    facts.hits.clear();
    facts.uses = {fired};
    facts.deaths = {death(430, 2, 1)};
    ropes = highlights::find_moments(facts).rope_stunts;

    REQUIRE(ropes.size() == 1);
    CHECK(ropes.front().what.fired_damage == 0);
    CHECK(ropes.front().what.fired_kills == 1);
    CHECK(ropes.front().score == Approx(2 * 3.0 + 900.0 / 150.0 + 20.0 + 45.0));
}

TEST_CASE("the busiest stretches, best first and apart", "[find_moments]") {
    Facts facts = two_teams();
    highlights::Second busy{.explosions = 12,
                            .damage = 100,
                            .deaths = 1,
                            .most_moving = 40,
                            .most_projectiles = 25,
                            .most_worms_moving = 2,
                            .most_fires = 30};
    // 3 * 10 + 10 + 8 + 10 + 30 + 6 + 5
    constexpr double BUSY = 99.0;
    facts.seconds.at(30) = busy;
    facts.seconds.at(31) = busy;
    facts.seconds.at(45) = busy;
    facts.seconds.at(5) = {.explosions = 5};

    const auto stretches = highlights::find_moments(facts).busy_stretches;

    REQUIRE(stretches.size() == 3);
    CHECK(stretches[0].score == Approx(2 * BUSY));
    CHECK(stretches[0].from == 24 * highlights::STEPS_PER_SECOND);
    CHECK(stretches[0].to == 32 * highlights::STEPS_PER_SECOND);
    CHECK(stretches[0].turn == 2);
    CHECK(stretches[0].team == 0);
    const auto& stretch = stretches[0].what;
    CHECK(stretch.explosions == 24);
    CHECK(stretch.damage == 200);
    CHECK(stretch.deaths == 2);
    CHECK(stretch.most_moving == 40);
    CHECK(stretch.most_projectiles == 25);
    CHECK(stretch.most_worms_moving == 2);
    CHECK(stretches[1].score == Approx(BUSY));
    CHECK(stretches[1].from == 38 * highlights::STEPS_PER_SECOND);  // 31 alone is too near the first
    CHECK(stretches[2].score == Approx(15.0));

    // Fewer seconds than a stretch's give none.
    facts.seconds.assign(7, busy);
    CHECK(highlights::find_moments(facts).busy_stretches.empty());
}

TEST_CASE("a stretch with only things moving, or one bang, is not busy", "[find_moments]") {
    Facts facts = two_teams();
    CHECK(highlights::find_moments(facts).busy_stretches.empty());

    // A worm roping all the time, and one shot that missed.
    facts.seconds.assign(60, {.most_moving = 1, .most_worms_moving = 1});
    facts.seconds.at(20).explosions = 1;
    facts.seconds.at(20).most_projectiles = 1;
    CHECK(highlights::find_moments(facts).busy_stretches.empty());

    // Explosions, damage and deaths together reach the least.
    facts.seconds.at(21) = {.explosions = 1, .damage = 10, .deaths = 1};
    const auto stretches = highlights::find_moments(facts).busy_stretches;

    REQUIRE(stretches.size() == 1);
    CHECK(stretches.front().what.explosions == 2);
    CHECK(stretches.front().what.damage == 10);
    CHECK(stretches.front().what.deaths == 1);
}

TEST_CASE("each kind comes best first, and the moments are values", "[find_moments]") {
    Facts facts = two_teams();
    facts.uses = {use(10, Weapon::BAZOOKA), use(1100, Weapon::GRENADE, 2), use(1200, Weapon::SHOTGUN, 2)};
    facts.hits = {hit(20, 5), hit(1150, 50, 1, 1)};
    facts.deaths = {death(1210, 1, 1, false, 2, 1), death(1220, 1, 2, false, 2, 1)};
    facts.rope_runs = {{.start = 100,
                        .end = 400,
                        .team = 1,
                        .worm = 1,
                        .attachments = 8,
                        .rope_steps = 250,
                        .path = 900.0,
                        .top_speed = 20.0}};
    facts.seconds.at(22) = {.explosions = 6};

    const highlights::Moments moments = highlights::find_moments(facts);

    REQUIRE(moments.shots.size() == 3);
    CHECK(moments.shots[0].what.weapon == Weapon::SHOTGUN);
    CHECK(moments.shots[1].what.weapon == Weapon::GRENADE);
    CHECK(moments.shots[2].what.weapon == Weapon::BAZOOKA);
    CHECK(std::ranges::is_sorted(moments.shots, std::ranges::greater{}, &highlights::Moment<highlights::Shot>::score));
    CHECK(moments.turns.size() == 1);
    CHECK(moments.rope_stunts.size() == 1);
    CHECK(moments.busy_stretches.size() == 1);

    highlights::Moments copy = moments;
    CHECK(copy == moments);
    copy.turns.front().what.kills += 1;
    CHECK_FALSE(copy == moments);
    copy = moments;
    copy.rope_stunts.front().what.attachments += 1;
    CHECK_FALSE(copy == moments);
    copy = moments;
    copy.busy_stretches.front().what.explosions += 1;
    CHECK_FALSE(copy == moments);
    copy = moments;
    copy.shots.front().score += 1.0;
    CHECK_FALSE(copy == moments);
}
