// SPDX-License-Identifier: GPL-3.0-or-later
// The Teleport (worm_teleport.cc): where a worm fits (and the cursor's
// search, match/placement.hh), the launch and state TELEPORTING.
#include <worms/worm.hh>
#include <worms/worm_teleport.hh>

#include <wh/sim/match/placement.hh>

#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

using namespace wh::sim;
using testing::empty_mask;
using testing::TestWorld;
using wh::math::Fixed;

namespace {

constexpr std::int32_t TELEPORT_GLYPH = 424;

// Worm 1 a pixel at (30, 30) of a landscape 64 pixels square with its pixel
// at (10, 10) solid, probing the landscape.
TestWorld world(std::int32_t version = 400) {
    TestWorld match;
    match.state.settings.logic_version = version;
    match.state.setup.map_width = 64;
    match.state.data.frame.lowest_spawn_y = 60;
    match.state.data.frame.water_level = 56;
    match.solid(10, 10, 11, 11);
    match.place_worm(1, 1, 30, 30, layer_bit(Layer::GRAVESTONES));
    match.worm(1, 1).block.probe_layers = layer_bit(Layer::LANDSCAPE);
    return match;
}

std::optional<Clearance> clearance(TestWorld& match, Fixed x, Fixed y) {
    return find_clearance(match.state, match.worm_id(1, 1), x, y);
}

bool at(const std::optional<Clearance>& found, std::int32_t x, std::int32_t y) {
    return found && found->x == Fixed::from_int(x) && found->y == Fixed::from_int(y);
}

// f(worm, delivery) on worm 1, as its own code runs it.
template <typename F>
void as_worm(TestWorld& match, const F& f) {
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { f(worm, delivery); });
}

void play_sprites_at_once(MatchState& state) {
    for (auto& timing : state.setup.glyphs) {
        timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
    }
}

}  // namespace

TEST_CASE("a worm fits at a free pixel, the target taken to its whole pixel", "[worm teleport]") {
    for (const std::int32_t version : {400, 363}) {
        CAPTURE(version);
        TestWorld match = world(version);
        EntityBlock& entity = match.entity(match.worm_id(1, 1));
        entity.resting = 2;
        CHECK(at(clearance(match, Fixed::from_raw(0x14B333), Fixed::from_raw(0xA4000)), 20, 10));
        CHECK_FALSE(clearance(match, Fixed::from_raw(0xA8000), Fixed::from_int(10)));
        // The worm keeps its place and its own layers.
        CHECK(entity.x == Fixed::from_int(30));
        CHECK(entity.y == Fixed::from_int(30));
        CHECK(entity.collides_with == layer_bit(Layer::GRAVESTONES));
        // Before rules 364 the worm moved there and back, which ends its rest.
        CHECK(entity.resting == (version >= 364 ? 2 : 0));
    }
}

TEST_CASE("a worm does not fit below the lowest place, or in a bordered map's top 8 rows", "[worm teleport]") {
    TestWorld match = world();
    CHECK_FALSE(clearance(match, Fixed::from_int(20), Fixed::from_int(60)));
    CHECK(at(clearance(match, Fixed::from_int(20), Fixed::from_int(59)), 20, 59));
    CHECK(at(clearance(match, Fixed::from_int(20), Fixed::from_int(7)), 20, 7));
    match.state.setup.has_border = true;
    CHECK_FALSE(clearance(match, Fixed::from_int(20), Fixed::from_int(7)));
    CHECK(at(clearance(match, Fixed::from_int(20), Fixed::from_int(8)), 20, 8));
}

TEST_CASE("under rules 31 to 52 a map whose top blocks worms keeps them off its sides and the water",
          "[worm teleport]") {
    struct Case {
        std::int32_t x;
        std::int32_t y;
        bool fits;
    };

    for (const Case test : {Case{7, 20, false}, Case{8, 20, true}, Case{55, 20, true}, Case{56, 20, false},
                            Case{20, 47, true}, Case{20, 48, false}}) {
        CAPTURE(test.x, test.y);
        TestWorld match = world(52);
        match.state.settings.roof_without_border = true;
        CHECK(clearance(match, Fixed::from_int(test.x), Fixed::from_int(test.y)).has_value() == test.fits);
        match.state.settings.logic_version = 53;
        CHECK(clearance(match, Fixed::from_int(test.x), Fixed::from_int(test.y)).has_value());
        match.state.settings.logic_version = 52;
        match.state.settings.roof_without_border = false;
        CHECK(clearance(match, Fixed::from_int(test.x), Fixed::from_int(test.y)).has_value());
    }
}

// The expected table is the game's 1089 points in the game's sorted order.
TEST_CASE("a worm searches 866 points around a pixel, in the order the game's sort leaves them", "[worm teleport]") {
    const std::span<const SearchPoint> points = search_points();
    REQUIRE(points.size() == 866);
    const std::vector<SearchPoint> first{{0, 0},   {0, -1}, {0, 1},  {1, 0},  {-1, 0},  {1, 1},  {2, 0},
                                         {0, -2},  {-1, 1}, {0, 2},  {1, -1}, {-1, -1}, {-2, 0}, {-3, 0},
                                         {-1, -2}, {3, 0},  {0, -3}, {-1, 2}, {1, -2},  {1, 2},  {-2, 1}};
    CHECK(std::ranges::equal(points.first(first.size()), first));
    CHECK(points.back() == SearchPoint{-12, 10});
    // Trailing points further than 16 pixels are left out, the ones before
    // the last nearer point stay (69 of them, (-1, 16) the first).
    const auto beyond = [](SearchPoint point) { return (point.dx * point.dx) + (point.dy * point.dy) > 256; };
    CHECK(std::ranges::count_if(points, beyond) == 69);
    CHECK(*std::ranges::find_if(points, beyond) == SearchPoint{-1, 16});
    // The whole order.
    std::uint32_t digest = 0;

    for (const SearchPoint point : points) {
        digest = (digest * 31) + static_cast<std::uint8_t>(point.dx);
        digest = (digest * 31) + static_cast<std::uint8_t>(point.dy);
    }

    CHECK(digest == 0x0BB353C6u);
}

TEST_CASE("under rules 2 to 30 a worm fits at the nearest free point around the pixel", "[worm teleport]") {
    for (const std::int32_t version : {30, 2}) {
        CAPTURE(version);
        TestWorld match = world(version);
        EntityBlock& entity = match.entity(match.worm_id(1, 1));
        CHECK(at(clearance(match, Fixed::from_raw(0x14B333), Fixed::from_raw(0xA4000)), 20, 10));
        // The solid pixel: the one above it.
        CHECK(at(clearance(match, Fixed::from_int(10), Fixed::from_int(10)), 10, 9));
        // Then below, right, left, and of the eight two steps away (1, 1)
        // before (2, 0).
        match.solid(20, 9, 21, 12);
        CHECK(at(clearance(match, Fixed::from_int(20), Fixed::from_int(10)), 21, 10));
        match.solid(21, 10, 22, 11);
        CHECK(at(clearance(match, Fixed::from_int(20), Fixed::from_int(10)), 19, 10));
        match.solid(19, 10, 20, 11);
        CHECK(at(clearance(match, Fixed::from_int(20), Fixed::from_int(10)), 21, 11));
        // The worm keeps its place.
        CHECK(entity.x == Fixed::from_int(30));
        CHECK(entity.y == Fixed::from_int(30));
        // Nothing below the lowest place, though the points above it are free.
        CHECK_FALSE(clearance(match, Fixed::from_int(20), Fixed::from_int(60)));
        CHECK(match.state.unported.parts.empty());
    }
}

TEST_CASE("under rules 2 to 30 a worm fits nowhere when no point within 16 pixels is free", "[worm teleport]") {
    TestWorld match = world(30);
    match.solid(4, 4, 37, 37);
    CHECK_FALSE(clearance(match, Fixed::from_int(20), Fixed::from_int(20)));
    // Row 4 free: of its points only (0, -16) is in the search.
    TestWorld edge = world(30);
    edge.solid(4, 5, 37, 37);
    CHECK(at(clearance(edge, Fixed::from_int(20), Fixed::from_int(20)), 20, 4));
}

TEST_CASE("under rules 2 to 25 a bordered map's top 8 rows end the search, from 26 they are passed over",
          "[worm teleport]") {
    TestWorld match = world(25);
    match.state.setup.has_border = true;
    match.solid(20, 8, 21, 9);
    // The first point after the pixel is the one above it, in row 7.
    CHECK_FALSE(clearance(match, Fixed::from_int(20), Fixed::from_int(8)));
    match.state.settings.logic_version = 26;
    CHECK(at(clearance(match, Fixed::from_int(20), Fixed::from_int(8)), 20, 9));
    // A pixel in the top rows itself.
    match.state.settings.logic_version = 25;
    CHECK_FALSE(clearance(match, Fixed::from_int(30), Fixed::from_int(7)));
    match.state.settings.logic_version = 26;
    CHECK(at(clearance(match, Fixed::from_int(30), Fixed::from_int(7)), 30, 8));
}

TEST_CASE("from rules 26 a map whose top blocks worms keeps the search 8 pixels off its sides", "[worm teleport]") {
    TestWorld match = world(26);
    match.state.settings.roof_without_border = true;
    // From x = 4 the nearest point at x = 8 or more is (4, 0) away.
    CHECK(at(clearance(match, Fixed::from_int(4), Fixed::from_int(30)), 8, 30));
    CHECK(at(clearance(match, Fixed::from_int(60), Fixed::from_int(30)), 55, 30));
    // Not under 25; nor the water under 30.
    match.state.settings.logic_version = 25;
    CHECK(at(clearance(match, Fixed::from_int(4), Fixed::from_int(30)), 4, 30));
    match.state.settings.logic_version = 30;
    CHECK(at(clearance(match, Fixed::from_int(20), Fixed::from_int(52)), 20, 52));
}

TEST_CASE("under rules below 2 a worm fits at the point, else the nearest of 31 pixels above, else below",
          "[worm teleport]") {
    TestWorld match = world(1);
    CHECK(at(clearance(match, Fixed::from_raw(0x14B333), Fixed::from_raw(0xA4000)), 20, 10));
    CHECK(at(clearance(match, Fixed::from_int(10), Fixed::from_int(10)), 10, 9));
    // Nothing at pixel 896 or lower.
    CHECK_FALSE(clearance(match, Fixed::from_int(20), Fixed::from_int(896)));
    // A bordered map's top 8 rows hold no worm, nor are they searched.
    match.state.setup.has_border = true;
    CHECK_FALSE(clearance(match, Fixed::from_int(20), Fixed::from_int(7)));
    CHECK(at(clearance(match, Fixed::from_int(20), Fixed::from_int(8)), 20, 8));
    // Rows 8 to 10 solid: the search above stops at row 8, the nearest
    // below fits.
    match.solid(50, 8, 51, 11);
    CHECK(at(clearance(match, Fixed::from_int(50), Fixed::from_int(9)), 50, 11));
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("under rules below 2 a worm fits nowhere 31 pixels about a solid point", "[worm teleport]") {
    TestWorld match = world(1);
    match.state.landscape.mask = empty_mask(64, 128);
    // A solid column from row 0 to row 127: nothing fits at row 40 nor within
    // 31 rows of it either way.
    match.solid(40, 0, 41, 128);
    CHECK_FALSE(clearance(match, Fixed::from_int(40), Fixed::from_int(40)));
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("below logic version -1 a worm fits at pixel 896 and lower too", "[worm teleport]") {
    TestWorld match = world(-2);
    match.state.landscape.mask = empty_mask(64, 1024);
    CHECK(at(clearance(match, Fixed::from_int(20), Fixed::from_int(896)), 20, 896));
}

TEST_CASE("a worm waiting to be placed teleports to the target at once and stands", "[worm teleport]") {
    for (const std::int32_t version : {455, 454}) {
        CAPTURE(version);
        TestWorld match = world(version);
        Worm& worm = match.worm(1, 1);
        EntityBlock& entity = worm.entity.block;
        entity.state = std::to_underlying(WormState::AWAITING_SPAWN);
        entity.settle_hold = 1;
        WormBlock& block = worm.block;
        block.placement_owed = 1;
        block.ground_slope = 5;
        block.probe_ground = 1;
        block.slope_direction = SlopeStance::DOWNHILL;
        block.target_x = Fixed::from_int(20).raw();
        block.target_y = Fixed::from_int(12).raw();
        as_worm(match, teleport);
        CHECK(entity.x == Fixed::from_int(20));
        CHECK(entity.y == Fixed::from_int(12));
        CHECK(entity.collides_with == layer_bit(Layer::GRAVESTONES));
        CHECK(state_of(worm) == (version >= 455 ? WormState::IDLE_BLOCKED : WormState::IDLE));
        CHECK(entity.settle_hold == 0);
        CHECK(block.placement_owed == 0);
        CHECK(block.ground_slope == 0);
        CHECK(block.probe_ground == 0u);
        CHECK(block.slope_direction == SlopeStance::LEVEL);
        CHECK(match.record(1, 1).teleports == 0);
    }
}

TEST_CASE("a placed worm teleports away: its record counts it, and it shows the teleport", "[worm teleport]") {
    TestWorld match = world();
    play_sprites_at_once(match.state);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::FIRING);
    worm.block.teleport_progress = 77;
    as_worm(match, teleport);
    CHECK(state_of(worm) == WormState::TELEPORTING);
    CHECK(match.record(1, 1).teleports == 1);
    CHECK(worm.animation.glyph == TELEPORT_GLYPH);
    CHECK(worm.block.teleport_progress == 0);
    CHECK(worm.entity.block.x == Fixed::from_int(30));
}

TEST_CASE("half way through the teleport the worm arrives; at the end it stands", "[worm teleport]") {
    struct Case {
        std::int32_t progress;
        std::int32_t version;
        bool arrives;
        bool stands;
    };

    for (const Case test :
         {Case{0x7D72, 95, true, false}, Case{0x8000, 94, true, false}, Case{0x8001, 400, false, false},
          Case{0x7000, 400, false, false}, Case{0xFD71, 400, false, true}}) {
        CAPTURE(test.progress, test.version);
        TestWorld match = world(test.version);
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::TELEPORTING);
        WormBlock& block = worm.block;
        block.teleport_progress = test.progress;
        block.ground_slope = 5;
        block.slope_direction = SlopeStance::DOWNHILL;
        block.probe_ground = 7;
        block.target_x = Fixed::from_int(20).raw();
        block.target_y = Fixed::from_int(12).raw();
        as_worm(match, tick_teleporting);
        CHECK(block.teleport_progress == test.progress + 0x28F);
        CHECK((worm.entity.block.x == Fixed::from_int(20)) == test.arrives);
        CHECK(block.ground_slope == (test.arrives ? 0 : 5));
        CHECK(block.slope_direction == (test.arrives ? SlopeStance::LEVEL : SlopeStance::DOWNHILL));
        CHECK(block.probe_ground == (test.arrives ? (test.version >= 95 ? 1u : 0u) : 7u));
        CHECK(state_of(worm) == (test.stands ? WormState::IDLE : WormState::TELEPORTING));
    }
}

TEST_CASE("a teleport's frame measures the slope where the worm arrived, from rules 95", "[worm teleport]") {
    for (const std::int32_t version : {95, 94}) {
        CAPTURE(version);
        TestWorld match = world(version);
        // Ground under the target, none under the worm.
        match.solid(0, 13, 64, 14);
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::TELEPORTING);
        worm.entity.block.settle_hold = 1;
        worm.block.teleport_progress = 0x7D72;
        worm.block.target_x = Fixed::from_int(20).raw();
        worm.block.target_y = Fixed::from_int(12).raw();
        match.deliver(match.worm_id(1, 1), Message{.id = MessageId::FRAME});
        CHECK(worm.entity.block.x == Fixed::from_int(20));
        // The slope found clears the request; before rules 95 none was made.
        CHECK(worm.block.probe_ground == 0u);
        CHECK(worm.block.ground_slope == 0);
    }
}

TEST_CASE("a worm placed by the Teleport pops in; one teleporting away does not", "[worm teleport]") {
    for (const std::int32_t owed : {1, 0}) {
        CAPTURE(owed);
        TestWorld match = world();
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::AWAITING_SPAWN);
        worm.block.placement_owed = owed;
        worm.block.target_x = Fixed::from_int(20).raw();
        worm.block.target_y = Fixed::from_int(12).raw();
        as_worm(match, teleport);
        const auto started = match.events.told<SoundStarted>();
        const bool popped = std::ranges::any_of(started, [](const SoundStarted& sound) {
            return sound.sound == wh::ids::Sound{wh::ids::EffectSample::WORM_POP};
        });
        CHECK(popped == (owed == 1));

        // It sparkles where it pops in.
        if (owed == 1) {
            CHECK(match.events.told<PlacementSparkled>() ==
                  std::vector{PlacementSparkled{.x = Fixed::from_int(20), .y = Fixed::from_int(12)}});
        } else {
            CHECK(match.events.told<PlacementSparkled>().empty());
        }
    }
}

namespace {

std::optional<PlacementSpot> spot(TestWorld& match, Fixed x, Fixed y) {
    return placement_spot(match.state, PlacementProbe{.worm = match.worm_id(1, 1), .x = x, .y = y});
}

bool at(const std::optional<PlacementSpot>& found, std::int32_t x, std::int32_t y) {
    return found && found->x == Fixed::from_int(x) && found->y == Fixed::from_int(y);
}

}  // namespace

TEST_CASE("the cursor's click puts the worm at the cursor's pixel where it fits", "[worm teleport]") {
    TestWorld match = world();
    CHECK(at(spot(match, Fixed::from_raw(0x14B333), Fixed::from_raw(0xA4000)), 20, 10));
    // Below the lowest place a worm may be put, nowhere.
    CHECK_FALSE(spot(match, Fixed::from_int(20), Fixed::from_int(60)));
    CHECK(at(spot(match, Fixed::from_int(20), Fixed::from_int(59)), 20, 59));
    // Nor for anything but a worm.
    CHECK_FALSE(placement_spot(match.state, PlacementProbe{.worm = match.landscape, .x = Fixed{}, .y = Fixed{}}));
    CHECK_FALSE(placement_spot(match.state, PlacementProbe{.worm = NO_OBJECT, .x = Fixed{}, .y = Fixed{}}));
}

TEST_CASE("the cursor's click prefers the nearest point where the worm rests on something", "[worm teleport]") {
    TestWorld match = world();
    // Each point a step away fits; only the one above the solid pixel has
    // nothing free below it, so it costs 1 and the others 5.
    CHECK(at(spot(match, Fixed::from_int(10), Fixed::from_int(10)), 10, 9));
    // Nowhere within 16 pixels: none.
    match.solid(0, 0, 64, 40);
    CHECK_FALSE(spot(match, Fixed::from_int(20), Fixed::from_int(20)));
}

TEST_CASE("the cursor's click keeps out of a bordered map's top rows and off a roofed map's sides and water",
          "[worm teleport]") {
    TestWorld match = world();
    match.state.setup.has_border = true;
    // The nearest point below row 8 is 6 steps down; it costs 10, as the
    // worm would fit a pixel lower too, and nothing nearer is cheaper.
    CHECK(at(spot(match, Fixed::from_int(20), Fixed::from_int(2)), 20, 8));
    match.state.setup.has_border = false;
    match.state.settings.roof_without_border = true;
    CHECK(at(spot(match, Fixed::from_int(2), Fixed::from_int(20)), 8, 20));
    CHECK(at(spot(match, Fixed::from_int(60), Fixed::from_int(20)), 55, 20));
    CHECK(at(spot(match, Fixed::from_int(20), Fixed::from_int(50)), 20, 47));
}

TEST_CASE("the engine's probe leaves the collision cache at the worm; the producers' leaves the match as it was",
          "[worm teleport]") {
    TestWorld match = world();
    match.state.transient.collision_cache = {};
    const PlacementProbe probe{.worm = match.worm_id(1, 1), .x = Fixed::from_int(20), .y = Fixed::from_int(10)};
    CHECK(at(placement_spot(match.state, probe), 20, 10));
    CHECK(match.state.transient.collision_cache.entity == NO_OBJECT);
    CHECK(at(probe_placement(match.state, probe), 20, 10));
    CHECK(match.state.transient.collision_cache.entity == match.worm_id(1, 1));
    CHECK(match.entity(match.worm_id(1, 1)).collides_with == layer_bit(Layer::GRAVESTONES));
}
