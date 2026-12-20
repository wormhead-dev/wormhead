// SPDX-License-Identifier: GPL-3.0-or-later
// The zone, a WORMHEAD rule (wh/sim/state/zone.hh): the rule and its ranges,
// the final zone's draw, the steps, the turns counted, the land cut, the
// water's rise, the front end's view and the checksum; a recorded match's
// start playing its turns with the zone closing and the water rising.
#include <manager/manager_update.hh>
#include <match/zone.hh>

#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/match.hh>
#include <wh/sim/messages/water_rise.hh>
#include <wh/sim/recording/recording.hh>
#include <wh/sim/reload.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/state_stream.hh>
#include <wh/sim/state/zone.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>
#include <support/event_log.hh>
#include <support/match_checks.hh>
#include <support/test_match.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using wh::sim::testing::EventLog;
using wh::sim::testing::solid_at;
using wh::sim::testing::TestMatch;

namespace {

constexpr std::int32_t MAP_WIDTH = 100;
constexpr std::int32_t MAP_HEIGHT = 20;
constexpr std::int32_t CLIP_LEFT = 10;
constexpr std::int32_t CLIP_TOP = 2;
constexpr std::int32_t CLIP_RIGHT = 90;
constexpr std::int32_t CLIP_BOTTOM = 18;

// A match of two teams on land filling the whole map, explosions cutting
// from (10, 2) up to (90, 18), its seed `seed`.
TestMatch on_land(std::uint32_t seed = 1) {
    TestMatch match({1, 1});
    Landscape& landscape = match.state.landscape;
    landscape.mask = testing::empty_mask(MAP_WIDTH, MAP_HEIGHT);
    testing::fill(landscape.mask, 0, 0, MAP_WIDTH, MAP_HEIGHT);
    landscape.clip_left = CLIP_LEFT;
    landscape.clip_top = CLIP_TOP;
    landscape.clip_right = CLIP_RIGHT;
    landscape.clip_bottom = CLIP_BOTTOM;
    match.state.setup.map_width = MAP_WIDTH;
    match.state.setup.map_height = MAP_HEIGHT;
    match.state.data.random.match_random = seed;
    return match;
}

// Closes after two turns and every three after, in two steps, on a zone a
// quarter of the clip's width; the water rises 30 pixels from turn 4.
constexpr ZoneRule SHORT_RULE{
    .first_turn = 2, .every = 3, .steps = 2, .final_percent = 25, .water_turn = 4, .water_pixels = 30};

TestMatch zoned(const ZoneRule& rule = SHORT_RULE, std::uint32_t seed = 1) {
    TestMatch match = on_land(seed);
    enable_zone(match.state, rule);
    return match;
}

const ZoneState& zone(const TestMatch& match) { return match.state.zone.value(); }

// The zone `rule` and `seed` give the match.
ZoneState zoned_state(const ZoneRule& rule = SHORT_RULE, std::uint32_t seed = 1) {
    return zoned(rule, seed).state.zone.value();
}

void close(TestMatch& match) {
    match.call(match.root, [](auto&, MatchDelivery& delivery) { close_zone(delivery); });
}

// Turns played out until one leaves a step due, at most `most`; how many.
std::uint32_t turns_to_close(TestMatch& match, std::uint32_t most = 20) {
    for (std::uint32_t turns = 1; turns <= most; ++turns) {
        end_zone_turn(match.state, match.manager().turn);

        if (zone_close_due(match.state)) {
            return turns;
        }
    }

    return 0;
}

// Whether any pixel from (left, top) up to (right, bottom) is land.
bool any_land(const MatchState& state, std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom) {
    for (std::int32_t y = top; y < bottom; ++y) {
        for (std::int32_t x = left; x < right; ++x) {
            if (solid_at(state, x, y)) {
                return true;
            }
        }
    }

    return false;
}

bool all_land(const MatchState& state, std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom) {
    for (std::int32_t y = top; y < bottom; ++y) {
        for (std::int32_t x = left; x < right; ++x) {
            if (!solid_at(state, x, y)) {
                return false;
            }
        }
    }

    return true;
}

}  // namespace

TEST_CASE("without the zone nothing changes and the checksum gains nothing", "[zone]") {
    TestMatch match = on_land();
    const std::uint32_t checksum = match_checksum(match.state);
    end_zone_turn(match.state, match.manager().turn);
    CHECK_FALSE(match.state.zone.has_value());
    CHECK_FALSE(zone_of(match.state).has_value());
    CHECK_FALSE(zone_close_due(match.state));
    CHECK_FALSE(zone_water_due(match.state).has_value());
    CHECK(zone_checksum(match.state) == 0);
    CHECK(match_checksum(match.state) == checksum);
}

TEST_CASE("the zone acts only under the WORMHEAD logic version", "[zone]") {
    TestMatch match = zoned();
    CHECK(match.state.settings.logic_version == WORMHEAD_LOGIC_VERSION);
    CHECK(zone_of(match.state).has_value());
    CHECK(zone_checksum(match.state) != 0);

    match.state.settings.logic_version = 500;
    CHECK_FALSE(zone_of(match.state).has_value());
    CHECK(zone_checksum(match.state) == 0);
    end_zone_turn(match.state, match.manager().turn);
    CHECK(zone(match).turns == 0);
}

TEST_CASE("the rule's options are held to their ranges", "[zone]") {
    constexpr ZoneRule BELOW{
        .first_turn = 0, .every = 0, .steps = 0, .final_percent = 0, .water_turn = -1, .water_pixels = -1};
    constexpr ZoneRule LEAST{
        .first_turn = 1, .every = 1, .steps = 1, .final_percent = 1, .water_turn = 0, .water_pixels = 0};
    constexpr ZoneRule ABOVE{.first_turn = 5000,
                             .every = 5000,
                             .steps = 5000,
                             .final_percent = 5000,
                             .water_turn = 5000,
                             .water_pixels = 5000};
    constexpr ZoneRule MOST{.first_turn = MOST_ZONE_TURN,
                            .every = MOST_ZONE_EVERY,
                            .steps = MOST_ZONE_STEPS,
                            .final_percent = 100,
                            .water_turn = MOST_ZONE_TURN,
                            .water_pixels = MOST_ZONE_WATER};
    CHECK(zoned_state(BELOW).rule == LEAST);
    CHECK(zoned_state(ABOVE).rule == MOST);
    CHECK(zoned_state().rule == SHORT_RULE);
}

TEST_CASE("the zone starts as the clip and closes on a final zone drawn from the seed", "[zone]") {
    const TestMatch match = zoned();
    CHECK(zone(match).whole == ZoneEdges{.left = CLIP_LEFT, .right = CLIP_RIGHT});
    // A quarter of the clip's 80 columns, inside it.
    const ZoneEdges target = zone(match).target;
    CHECK(target.right - target.left == 20);
    CHECK(target.left >= CLIP_LEFT);
    CHECK(target.right <= CLIP_RIGHT);

    // The same seed draws the same zone; the seeds draw it apart.
    CHECK(zoned_state().target == target);
    std::set<std::int32_t> lefts;
    for (std::uint32_t seed = 0; seed < 16; ++seed) {
        const ZoneEdges drawn = zoned_state(SHORT_RULE, seed).target;
        CHECK(drawn.right - drawn.left == 20);
        CHECK(drawn.left >= CLIP_LEFT);
        CHECK(drawn.right <= CLIP_RIGHT);
        lefts.insert(drawn.left);
    }

    CHECK(lefts.size() > 1);

    // The whole clip stays when the final zone is all of it.
    ZoneRule whole = SHORT_RULE;
    whole.final_percent = 100;
    CHECK(zoned_state(whole).target == zone(match).whole);
}

TEST_CASE("the final zone is drawn where the land is", "[zone]") {
    // Land in columns 60 to 89 above the water, and in 15 to 34 under it
    // alone: the zone's 20 columns hold at least half the most land, 10
    // columns of it, from left edge 50 to 70.
    std::set<std::int32_t> lefts;
    for (std::uint32_t seed = 0; seed < 32; ++seed) {
        TestMatch match = on_land(seed);
        CollisionMask& mask = match.state.landscape.mask;
        mask = testing::empty_mask(MAP_WIDTH, MAP_HEIGHT);
        testing::fill(mask, 60, 5, 90, 12);
        testing::fill(mask, 15, 14, 35, MAP_HEIGHT);
        match.state.data.frame.water_level = 14;
        enable_zone(match.state, SHORT_RULE);

        const ZoneEdges target = zone(match).target;
        INFO("seed " << seed);
        CHECK(target.right - target.left == 20);
        CHECK(target.left >= 50);
        CHECK(target.left <= 70);
        lefts.insert(target.left);
    }

    CHECK(lefts.size() > 1);
}

TEST_CASE("a clip with no columns leaves the zone empty", "[zone]") {
    TestMatch match = on_land();
    match.state.landscape.clip_right = CLIP_LEFT - 5;
    enable_zone(match.state, SHORT_RULE);
    CHECK(zone(match).whole == ZoneEdges{.left = CLIP_LEFT, .right = CLIP_LEFT});
    CHECK(zone(match).target == ZoneEdges{.left = CLIP_LEFT, .right = CLIP_LEFT});
}

TEST_CASE("each step moves both edges the same share of their way", "[zone]") {
    ZoneState state;
    state.rule.steps = 4;
    state.whole = {.left = 0, .right = 100};
    state.target = {.left = 40, .right = 60};
    CHECK(zone_edges(state, 0) == ZoneEdges{.left = 0, .right = 100});
    CHECK(zone_edges(state, 1) == ZoneEdges{.left = 10, .right = 90});
    CHECK(zone_edges(state, 2) == ZoneEdges{.left = 20, .right = 80});
    CHECK(zone_edges(state, 4) == ZoneEdges{.left = 40, .right = 60});
    CHECK(zone_edges(state, 9) == ZoneEdges{.left = 40, .right = 60});
}

TEST_CASE("the zone closes after its first turns and every few after, its steps only", "[zone]") {
    TestMatch match = zoned();
    CHECK(turns_to_close(match) == 2);
    close(match);
    CHECK(zone(match).closed == 1);
    CHECK_FALSE(zone_close_due(match.state));
    CHECK(turns_to_close(match) == 3);
    close(match);
    CHECK(zone(match).closed == 2);
    // Its two steps closed, it closes no more.
    CHECK(turns_to_close(match) == 0);
    CHECK(zone(match).turns == 25);
}

TEST_CASE("the match's start and its placement turns are not counted", "[zone]") {
    TestMatch match = zoned();
    match.manager().turn.match_start_pending = 1;
    end_zone_turn(match.state, match.manager().turn);
    end_zone_turn(match.state, match.manager().turn);
    CHECK(zone(match).turns == 0);
    CHECK_FALSE(zone_close_due(match.state));

    match.manager().turn.match_start_pending = 0;
    end_zone_turn(match.state, match.manager().turn);
    CHECK(zone(match).turns == 1);
}

TEST_CASE("a step cuts the land outside the zone, the clip's whole height", "[zone]") {
    TestMatch match = zoned();
    match.state.zone.value().target = {.left = 40, .right = 60};
    close(match);
    const ZoneEdges edges = zone_edges(zone(match), 1);
    REQUIRE(edges == ZoneEdges{.left = 25, .right = 75});

    // Outside the zone the clip is cut; inside it, and outside the clip, the
    // land stays.
    CHECK_FALSE(any_land(match.state, CLIP_LEFT, CLIP_TOP, edges.left, CLIP_BOTTOM));
    CHECK_FALSE(any_land(match.state, edges.right, CLIP_TOP, CLIP_RIGHT, CLIP_BOTTOM));
    CHECK(all_land(match.state, edges.left, CLIP_TOP, edges.right, CLIP_BOTTOM));
    CHECK(all_land(match.state, 0, 0, CLIP_LEFT, MAP_HEIGHT));
    CHECK(all_land(match.state, CLIP_RIGHT, 0, MAP_WIDTH, MAP_HEIGHT));
    CHECK(all_land(match.state, 0, 0, MAP_WIDTH, CLIP_TOP));
    CHECK(all_land(match.state, 0, CLIP_BOTTOM, MAP_WIDTH, MAP_HEIGHT));

    // A front end hears where the zone is now.
    CHECK(match.events.told<ZoneCut>() == std::vector{ZoneCut{.left = edges.left, .right = edges.right}});
}

TEST_CASE("a step cuts what was landed outside the zone since, and indestructible land", "[zone]") {
    TestMatch match = zoned();
    match.state.landscape.indestructible = true;
    close(match);
    testing::fill(match.state.landscape.mask, CLIP_LEFT, CLIP_TOP, CLIP_LEFT + 4, CLIP_TOP + 4);
    close(match);

    const ZoneEdges edges = zone(match).target;
    CHECK_FALSE(any_land(match.state, CLIP_LEFT, CLIP_TOP, edges.left, CLIP_BOTTOM));
    CHECK_FALSE(any_land(match.state, edges.right, CLIP_TOP, CLIP_RIGHT, CLIP_BOTTOM));
    CHECK(all_land(match.state, edges.left, CLIP_TOP, edges.right, CLIP_BOTTOM));
}

TEST_CASE("a step's cuts count in an armed undo", "[zone]") {
    TestMatch match = zoned();
    match.state.terrain_undo.armed = true;
    close(match);
    CHECK(match.state.terrain_undo.used > 0);
}

TEST_CASE("a clip past the mask cuts only the mask", "[zone]") {
    TestMatch match = on_land();
    match.state.landscape.clip_left = -20;
    match.state.landscape.clip_top = -5;
    match.state.landscape.clip_right = MAP_WIDTH + 20;
    match.state.landscape.clip_bottom = MAP_HEIGHT + 5;
    ZoneRule rule = SHORT_RULE;
    rule.final_percent = 50;
    rule.steps = 1;
    enable_zone(match.state, rule);
    close(match);

    const ZoneEdges edges = zone(match).target;
    CHECK_FALSE(any_land(match.state, 0, 0, std::max(edges.left, 0), MAP_HEIGHT));
    CHECK_FALSE(any_land(match.state, std::min(edges.right, MAP_WIDTH), 0, MAP_WIDTH, MAP_HEIGHT));
}

TEST_CASE("a clip with no rows cuts nothing", "[zone]") {
    TestMatch match = on_land();
    match.state.landscape.clip_bottom = CLIP_TOP;
    enable_zone(match.state, SHORT_RULE);
    close(match);
    CHECK(all_land(match.state, 0, 0, MAP_WIDTH, MAP_HEIGHT));
    CHECK(match.events.told<ZoneCut>().size() == 1);
}

TEST_CASE("a zone whose edges stay cuts nothing", "[zone]") {
    ZoneRule rule = SHORT_RULE;
    rule.final_percent = 100;
    TestMatch match = zoned(rule);
    close(match);
    CHECK(all_land(match.state, 0, 0, MAP_WIDTH, MAP_HEIGHT));
    CHECK(match.events.told<ZoneCut>() == std::vector{ZoneCut{.left = CLIP_LEFT, .right = CLIP_RIGHT}});
}

TEST_CASE("the water rises after every turn from its turn", "[zone]") {
    TestMatch match = zoned();

    for (std::uint32_t turn = 1; turn <= 6; ++turn) {
        end_zone_turn(match.state, match.manager().turn);
        INFO("turn " << turn);
        CHECK(zone_water_due(match.state) == (turn >= 4 ? std::optional<std::int32_t>{30} : std::nullopt));
        zone_water_started(match.state);
        CHECK_FALSE(zone_water_due(match.state).has_value());
    }

    for (const ZoneRule rule :
         {ZoneRule{.water_turn = 0, .water_pixels = 30}, ZoneRule{.water_turn = 1, .water_pixels = 0}}) {
        TestMatch dry = zoned(rule);
        end_zone_turn(dry.state, dry.manager().turn);
        CHECK_FALSE(zone_water_due(dry.state).has_value());
        CHECK_FALSE(zone_of(dry.state).value().turns_to_water.has_value());
    }
}

TEST_CASE("the front end's view of the zone", "[zone]") {
    TestMatch match = zoned();
    const ZoneState& state = zone(match);
    CHECK(zone_of(match.state) ==
          ZoneView{.now = state.whole, .next = zone_edges(state, 1), .turns_to_next = 2, .turns_to_water = 4U});

    end_zone_turn(match.state, match.manager().turn);
    end_zone_turn(match.state, match.manager().turn);
    // The step is due.
    CHECK(zone_of(match.state).value().turns_to_next == 0);
    close(match);
    CHECK(zone_of(match.state) ==
          ZoneView{.now = zone_edges(state, 1), .next = state.target, .turns_to_next = 3, .turns_to_water = 2U});

    for (int turn = 0; turn < 3; ++turn) {
        end_zone_turn(match.state, match.manager().turn);
    }

    close(match);
    // Final, and the water rising after every turn.
    CHECK(zone_of(match.state) ==
          ZoneView{.now = state.target, .next = std::nullopt, .turns_to_next = 0, .turns_to_water = 0U});
}

TEST_CASE("the checksum follows the zone", "[zone]") {
    TestMatch match = zoned();
    std::set<std::uint32_t> seen{zone_checksum(match.state)};
    const auto changed = [&] {
        const std::uint32_t checksum = zone_checksum(match.state);
        CHECK(match_checksum(match.state) != 0);
        return seen.insert(checksum).second;
    };

    end_zone_turn(match.state, match.manager().turn);
    CHECK(changed());
    end_zone_turn(match.state, match.manager().turn);
    CHECK(changed());
    close(match);
    CHECK(changed());
    match.state.zone.value().water_due = true;
    CHECK(changed());
    CHECK(zone_checksum(zoned(SHORT_RULE, 7).state) != zone_checksum(zoned(SHORT_RULE, 1).state));
}

TEST_CASE("the manager's update closes the zone a step is due and raises its due water", "[zone]") {
    const auto update = [](TestMatch& match) {
        match.call(match.root, [](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
                update_turn(object, delivery);
            }
        });
    };
    const auto between_turns = [](TestMatch& match) {
        match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
        match.state.settings.fixed_wind = true;
        ManagerTurnBlock& turn = match.manager().turn;
        turn.turn_end_phase = 1;
        turn.scheduler_team_count = 2;
        turn.cursors.teams[0] = 1;
        turn.cursors.teams[1] = 2;
    };

    TestMatch closing = on_land();
    enable_zone(
        closing.state,
        ZoneRule{.first_turn = 1, .every = 3, .steps = 2, .final_percent = 25, .water_turn = 4, .water_pixels = 30});
    between_turns(closing);
    update(closing);
    CHECK(zone(closing).closed == 1);
    CHECK(closing.events.told<ZoneCut>().size() == 1);

    TestMatch rising = on_land();
    enable_zone(
        rising.state,
        ZoneRule{.first_turn = 10, .every = 1, .steps = 1, .final_percent = 25, .water_turn = 1, .water_pixels = 30});
    between_turns(rising);
    update(rising);
    CHECK(zone(rising).closed == 0);
    CHECK(rising.events.told<WaterRise>() == std::vector<WaterRise>{WaterRise{.pixels = 30, .seconds = 1}});
    CHECK_FALSE(zone(rising).water_due);
}

TEST_CASE("a recorded match's turns close its zone and raise the water", "[zone][dataset]") {
    const auto recorded = recording::decode(testing::file_bytes(wh::testing::recordings() / "turn-change.wasim"));
    REQUIRE(recorded.has_value());
    auto first = recording::starting_state(recorded.value());
    REQUIRE(first.has_value());
    const MatchState start = std::move(first).value();

    // Steps after the second turn and the third; after every turn the water
    // rises sudden death's 10 pixels and then the zone's 30. Four turns, and
    // the last rises.
    const auto play = [&](EventLog& log) {
        MatchState state = start;
        enable_zone(
            state,
            ZoneRule{
                .first_turn = 2, .every = 1, .steps = 2, .final_percent = 50, .water_turn = 1, .water_pixels = 30});
        std::get<Manager>(state.objects.at(state.objects.root()).kind).turn.sudden_death = 1;
        state.settings.water_rise_per_turn = 10;
        state.settings.sudden_death_health_drop = 0;

        for (int frame = 0; frame < 30000 && state.zone.value().turns < 4; ++frame) {
            step(state, {}, {}, &log);
        }

        for (int frame = 0; frame < 300; ++frame) {
            step(state, {}, {}, &log);
        }

        return state;
    };

    EventLog log;
    const MatchState state = play(log);
    const ZoneState& zone = state.zone.value();
    REQUIRE(zone.turns == 4);
    CHECK(zone.closed == 2);
    const ZoneEdges halfway = zone_edges(zone, 1);
    CHECK(log.told<ZoneCut>() == std::vector{ZoneCut{.left = halfway.left, .right = halfway.right},
                                             ZoneCut{.left = zone.target.left, .right = zone.target.right}});

    // No land is left outside the final zone.
    const std::int32_t height = state.landscape.mask.height;
    CHECK_FALSE(any_land(state, state.landscape.clip_left, 0, zone.target.left, height));
    CHECK_FALSE(any_land(state, zone.target.right, 0, state.landscape.clip_right, height));

    // The zone's rise followed sudden death's after each of the four turns
    // (and the round's time running out started sudden death's once more),
    // and every rise rose whole: none started over another.
    const std::vector<WaterRise> rises = log.told<WaterRise>();
    std::int32_t risen = 0;
    std::size_t zone_rises = 0;
    for (std::size_t index = 0; index < rises.size(); ++index) {
        risen += rises[index].pixels;

        if (rises[index] == WaterRise{.pixels = 30, .seconds = 1}) {
            ++zone_rises;
            REQUIRE(index > 0);
            CHECK(rises[index - 1] == WaterRise{.pixels = 10, .seconds = 1});
        }
    }

    CHECK(zone_rises == 4);
    CHECK(start.data.frame.water_level - state.data.frame.water_level == risen);

    // Every worm that stood outside the zone has drowned.
    std::size_t outside = 0;
    for (const auto& node : start.objects) {
        const auto* const worm = std::get_if<Worm>(&node.kind);
        if (worm == nullptr) {
            continue;
        }

        const std::int32_t x = worm->entity.block.x.whole();
        if (x < zone.target.left || x >= zone.target.right) {
            INFO("worm " << worm->block.team << "/" << worm->block.slot << " at " << x);
            const auto team = static_cast<std::size_t>(worm->block.team - 1);
            const auto slot = static_cast<std::size_t>(worm->block.slot - 1);
            CHECK(state.data.teams.teams.at(team).worms.at(slot).health == 0);
            ++outside;
        }
    }

    CHECK(outside > 0);

    // Played again, the match is the same.
    EventLog again;
    CHECK(match_checksum(play(again)) == match_checksum(state));
}

TEST_CASE("the reload keeps a zone and its checksum", "[zone]") {
    TestMatch match = zoned();
    close(match);
    const ZoneState kept = zone(match);
    const auto zone_sum = zone_checksum(match.state);
    const auto whole = match_checksum(match.state);
    const StateImage snapshot = write_state(match.state);
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    REQUIRE(match.state.zone.has_value());
    CHECK(zone(match) == kept);
    CHECK(zone_checksum(match.state) == zone_sum);
    CHECK(match_checksum(match.state) == whole);
}

TEST_CASE("the zone closes once, holds physics, then raises its water", "[zone]") {
    TestMatch match = on_land();
    enable_zone(
        match.state,
        ZoneRule{.first_turn = 1, .every = 3, .steps = 2, .final_percent = 25, .water_turn = 1, .water_pixels = 30});
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    match.state.settings.fixed_wind = true;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.turn_end_phase = 1;
    turn.scheduler_team_count = 2;
    turn.cursors.teams[0] = 1;
    turn.cursors.teams[1] = 2;

    auto update = [&] {
        match.call(match.root, [](auto& object, MatchDelivery& delivery) {
            using T = std::remove_cvref_t<decltype(object)>;
            if constexpr (std::is_same_v<T, Manager>) {
                update_turn(object, delivery);
            }
        });
    };

    const auto before = zone_checksum(match.state);
    update();
    CHECK(zone(match).turns == 1u);
    CHECK(zone(match).closed == 1u);
    CHECK(match.state.data.frame.physics_countdown == 50);
    CHECK(match.events.told<ZoneCut>().size() == 1);
    CHECK(zone_checksum(match.state) != before);

    update();
    CHECK(zone(match).turns == 1u);
    CHECK(zone(match).closed == 1u);
    CHECK(match.events.told<ZoneCut>().size() == 1);
    CHECK(match.events.told<WaterRise>().empty());

    match.state.data.frame.physics_countdown = 0;
    update();
    CHECK(zone(match).turns == 1u);
    CHECK(match.events.told<WaterRise>() == std::vector<WaterRise>{WaterRise{.pixels = 30, .seconds = 1}});
    CHECK_FALSE(zone(match).water_due);
}
