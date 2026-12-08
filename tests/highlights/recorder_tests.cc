// SPDX-License-Identifier: GPL-3.0-or-later
// wh::highlights::Recorder on the matches recorded inside WA.exe
// (WH_RECORDINGS_DIR), stepped from their recorded start, and on events
// told to it by hand.
#include <recorded_match.hh>

#include <wh/highlights/find_moments.hh>
#include <wh/highlights/recorder.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/recording/recording.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

namespace highlights = wh::highlights;
namespace recording = wh::sim::recording;
using Catch::Approx;
using wh::ids::Weapon;

namespace {

recording::Recording recorded(std::string_view name) {
    auto match = recording::decode(wh::sim::testing::file_bytes(wh::testing::recordings() / name));
    REQUIRE(match.has_value());
    return std::move(match).value();
}

}  // namespace

TEST_CASE("a bazooka shot: its use, its flight, the hit and the turns", "[recorder]") {
    const highlights::Facts facts = highlights::testing::facts_of(recorded("bazooka-hit.wasim"));

    CHECK(facts.steps == 1300);
    CHECK(facts.seconds.size() == 26);
    CHECK(facts.team_count == 2);
    CHECK(facts.alliances.at(0) != facts.alliances.at(1));
    CHECK(facts.turns == std::vector<highlights::TurnStart>{{.step = 0, .team = 1}, {.step = 1250, .team = 2}});
    CHECK(facts.uses == std::vector<highlights::WeaponUse>{{.step = 676,
                                                            .last = 676,
                                                            .team = 1,
                                                            .worm = 1,
                                                            .weapon = Weapon::BAZOOKA,
                                                            .since_rope = {},
                                                            .since_air = {}}});
    CHECK(facts.hits == std::vector<highlights::Hit>{
                            {.step = 731, .team = 2, .worm = 1, .amount = 44, .counts = true, .after_turn = false}});
    CHECK(facts.deaths.empty());
    CHECK(facts.drownings.empty());
    CHECK(facts.rope_runs.empty());

    REQUIRE(facts.flights.size() == 1);
    const highlights::Flight& flight = facts.flights.front();
    CHECK(flight.first == 676);
    CHECK(flight.last == 730);
    CHECK(flight.team == 1);
    CHECK(flight.worm == 1);
    CHECK(flight.bounces == 0);

    // The second the shot lands in.
    const highlights::Second& landing = facts.seconds.at(731U / highlights::STEPS_PER_SECOND);
    CHECK(landing.explosions >= 1);
    CHECK(landing.damage == 44);
    CHECK(facts.seconds.at(700U / highlights::STEPS_PER_SECOND).most_projectiles == 1);
    CHECK(std::ranges::any_of(facts.seconds, [](const highlights::Second& second) { return second.most_moving > 0; }));
    CHECK(std::ranges::any_of(facts.seconds,
                              [](const highlights::Second& second) { return second.most_worms_moving > 0; }));

    const highlights::Moments moments = highlights::find_moments(facts);
    REQUIRE(moments.shots.size() == 1);
    const highlights::Shot& shot = moments.shots.front().what;
    CHECK(shot.weapon == Weapon::BAZOOKA);
    CHECK(shot.damage == 44);
    CHECK(shot.distance == Approx(std::hypot(flight.end_x - flight.start_x, flight.end_y - flight.start_y)));
    CHECK(moments.shots.front().from == 676);
    CHECK(moments.shots.front().to == 731);
    CHECK(moments.turns.empty());
    CHECK(moments.rope_stunts.empty());
    // One hit is not a busy stretch.
    CHECK(moments.busy_stretches.empty());
}

TEST_CASE("a worm knocked into the water: its drowning, its death and its killer", "[recorder]") {
    const highlights::Facts facts = highlights::testing::facts_of(recorded("bazooka-turned.wasim"));

    CHECK(facts.drownings ==
          std::vector<highlights::Drowning>{{.step = 758, .team = 2, .worm = 2}, {.step = 759, .team = 1, .worm = 1}});
    CHECK(facts.deaths ==
          std::vector<highlights::Death>{
              {.step = 758, .team = 2, .worm = 2, .killer_team = 1, .killer_worm = 1, .drowned = true},
              {.step = 759, .team = 1, .worm = 1, .killer_team = 0, .killer_worm = 0, .drowned = true}});

    // The hit that drowned it is the water's; the kill is the shot's.
    const auto shots = highlights::find_moments(facts).shots;
    REQUIRE(shots.size() == 1);
    const highlights::Shot& shot = shots.front().what;
    CHECK(shot.damage == 0);
    CHECK(shot.kills == 1);
    CHECK(shot.drowned == 1);
    CHECK(shots.front().score == Approx(45.0 + 15.0));
}

TEST_CASE("a worm that dies on land", "[recorder]") {
    const highlights::Facts facts = highlights::testing::facts_of(recorded("fall-and-grave.wasim"));

    REQUIRE(facts.deaths.size() == 3);
    CHECK(facts.deaths.front() ==
          highlights::Death{.step = 629, .team = 2, .worm = 1, .killer_team = 0, .killer_worm = 0, .drowned = false});
    CHECK(facts.drownings.empty());
    CHECK(facts.seconds.at(629U / highlights::STEPS_PER_SECOND).deaths == 1);
}

TEST_CASE("a played league game: rope runs, shots from the rope, grenades' bounces", "[recorder]") {
    const highlights::Facts facts = highlights::testing::facts_of(recorded("played/league-game-21295-1.wasim"));

    CHECK(facts.team_count == 4);
    CHECK(facts.turns.size() == 51);
    CHECK(facts.rope_runs.size() == 63);
    CHECK(std::ranges::is_sorted(facts.rope_runs, {}, &highlights::RopeRun::start));
    CHECK(std::ranges::all_of(facts.rope_runs, [](const highlights::RopeRun& run) {
        return run.start <= run.end && run.attachments >= 1 && run.rope_steps > 0 && run.path > 0.0 &&
               run.top_speed > 0.0;
    }));
    // A run is one turn's, and its team's.
    CHECK(std::ranges::all_of(facts.rope_runs, [&](const highlights::RopeRun& run) {
        const auto next = std::ranges::upper_bound(facts.turns, run.start, {}, &highlights::TurnStart::step);
        return next != facts.turns.begin() && std::prev(next)->team == run.team &&
               (next == facts.turns.end() || run.end < next->step);
    }));

    // A bazooka fired while hanging on the rope.
    CHECK(std::ranges::any_of(facts.uses, [](const highlights::WeaponUse& use) {
        return use.weapon == Weapon::BAZOOKA && use.since_rope == 1U && use.since_air == 1U;
    }));
    CHECK(std::ranges::all_of(facts.uses, [](const highlights::WeaponUse& use) { return use.last >= use.step; }));
    CHECK(std::ranges::is_sorted(facts.flights, {}, &highlights::Flight::first));
    CHECK(std::ranges::any_of(facts.flights, [](const highlights::Flight& flight) { return flight.bounces >= 4; }));
    CHECK(std::ranges::none_of(facts.hits, &highlights::Hit::after_turn));

    const highlights::Moments moments = highlights::find_moments(facts);
    CHECK(moments.turns.empty());
    CHECK_FALSE(moments.rope_stunts.empty());
    CHECK(moments.rope_stunts.size() <= facts.rope_runs.size());
    CHECK(std::ranges::any_of(moments.rope_stunts, [](const highlights::Moment<highlights::RopeStunt>& moment) {
        return !moment.what.fired.empty() && moment.what.fired_damage > 0;
    }));
    CHECK(std::ranges::any_of(
        moments.shots, [](const highlights::Moment<highlights::Shot>& moment) { return moment.what.from_rope; }));
    // A mine dropped from the rope lasts until it goes off.
    CHECK(std::ranges::all_of(moments.shots, [](const highlights::Moment<highlights::Shot>& moment) {
        return moment.what.damage == 0 || moment.to > moment.from;
    }));
    // One attack a turn: no stretch of it is busy.
    CHECK(moments.busy_stretches.empty());

    // Facts are values.
    highlights::Facts copy = facts;
    CHECK(copy == facts);
    CHECK(highlights::find_moments(copy) == moments);
    copy.rope_runs.front().attachments += 1;
    CHECK_FALSE(copy == facts);
}

TEST_CASE("sudden death's toll is nobody's damage, and no busy stretch", "[recorder]") {
    highlights::Facts facts = highlights::testing::facts_of(recorded("menu-sudden-death.wasim"));

    // Every worm is taken down to 1 health between the first turn and the
    // second.
    REQUIRE(facts.turns.size() >= 2);
    REQUIRE(facts.hits.size() == 8);
    CHECK(std::ranges::all_of(facts.hits, [&](const highlights::Hit& hit) {
        return hit.amount == 99 && hit.counts && hit.after_turn && hit.step < facts.turns[1].step;
    }));
    CHECK(std::ranges::all_of(facts.seconds, [](const highlights::Second& second) { return second.damage == 0; }));
    CHECK(facts.deaths.empty());

    // With a shot that missed earlier in that turn, the toll is still not
    // its damage.
    facts.uses.push_back(
        {.step = 100, .last = 100, .team = 1, .worm = 1, .weapon = Weapon::BAZOOKA, .since_rope = {}, .since_air = {}});
    const highlights::Moments moments = highlights::find_moments(facts);

    CHECK(moments.shots.empty());
    CHECK(moments.busy_stretches.empty());
}

TEST_CASE("events told without a match: a use by a worm never seen, a turn, a hit", "[recorder]") {
    highlights::Recorder recorder;
    recorder.on_event(wh::sim::TurnStarts{.team = 2});
    recorder.on_event(wh::sim::WeaponUsed{.team = 2, .worm = 3, .weapon = Weapon::UZI});
    recorder.on_event(wh::sim::HealthLost{.team = 1, .worm = 1, .amount = 5, .counts = 0});
    recorder.on_event(wh::sim::Flash{});

    const highlights::Facts facts = std::move(recorder).finish();

    CHECK(facts.steps == 0);
    CHECK(facts.turns == std::vector<highlights::TurnStart>{{.step = 0, .team = 2}});
    CHECK(facts.uses ==
          std::vector<highlights::WeaponUse>{
              {.step = 0, .last = 0, .team = 2, .worm = 3, .weapon = Weapon::UZI, .since_rope = {}, .since_air = {}}});
    CHECK(facts.hits == std::vector<highlights::Hit>{
                            {.step = 0, .team = 1, .worm = 1, .amount = 5, .counts = false, .after_turn = false}});
    // A loss that does not count is no damage, and a death is the worm's
    // record's, after a step: no second has anything yet.
    CHECK(facts.seconds.empty());
}
