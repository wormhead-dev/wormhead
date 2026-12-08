// SPDX-License-Identifier: GPL-3.0-or-later
// The crate drop's sampler: the places the box fits, the free columns down
// to the water left out, the air above the worms ruled out, and the pick by
// the match's generator in column order.
#include <objects/drop_point.hh>

#include <wh/math/random.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::noted;

namespace {

constexpr std::int32_t COLUMNS = 41;  // 64 - 24 + 1
constexpr std::int32_t LAST_ROW = 31;  // the water at 60, less the box's 29

// A 64 pixel square map with its water at row 60 and ground from row
// `ground` down, logic version 500.
struct Map : TestWorld {
    explicit Map(std::int32_t ground = 50) {
        state.settings.logic_version = 500;
        state.setup.map_width = 64;
        state.setup.map_height = 64;
        state.data.frame.water_level = 60;
        state.data.frame.frame = 7;
        state.data.random.match_random = 0x1234;

        if (ground < 64) {
            solid(0, ground, 64, 64);
        }
    }

    std::optional<DropPoint> find(bool from_top = true, bool clear = false) {
        return find_drop_point(state, from_top, clear);
    }

    // The draw the sampler makes.
    [[nodiscard]] std::uint32_t next_draw() const {
        wh::math::MatchRandom random(state.data.random.match_random);
        return random.next(state.data.frame.frame);
    }
};

// The place the pick lands on among those `place` names, in column order.
std::pair<std::int32_t, std::int32_t> nth_place(const std::function<bool(std::int32_t, std::int32_t)>& place,
                                                std::uint32_t draw) {
    std::vector<std::pair<std::int32_t, std::int32_t>> places;

    for (std::int32_t x = 0; x < COLUMNS; ++x) {
        for (std::int32_t y = 0; y <= LAST_ROW; ++y) {
            if (place(x, y)) {
                places.emplace_back(x, y);
            }
        }
    }

    REQUIRE_FALSE(places.empty());
    return places.at(draw % places.size());
}

}  // namespace

TEST_CASE("a crate drops from the top of a free column over the ground", "[drop point]") {
    Map map;
    const std::uint32_t draw = map.next_draw();
    // Over ground at row 50 the box's top row fits down to row 21.
    const auto [x, y] = nth_place([](std::int32_t, std::int32_t row) { return row <= 21; }, draw);
    const DropPoint point = map.find().value();
    CHECK(point.x == Fixed::from_int(12 + x));
    // The column is free to the map's top, which has no border: it starts
    // above the map.
    CHECK(point.y == Fixed::from_int(19 - 256));
    CHECK(map.state.data.random.match_random == draw);
    (void)y;
}

TEST_CASE("with a border the top of the column is the map's top", "[drop point]") {
    Map map;
    map.state.setup.has_border = true;
    const DropPoint point = map.find().value();
    CHECK(point.y == Fixed::from_int(19));
}

TEST_CASE("a pick from the bottom of the run lands on the ground", "[drop point]") {
    Map map;
    const std::uint32_t draw = map.next_draw();
    const auto [x, y] = nth_place([](std::int32_t, std::int32_t row) { return row <= 21; }, draw);
    const DropPoint point = map.find(false).value();
    CHECK(point.x == Fixed::from_int(12 + x));
    CHECK(point.y == Fixed::from_int(19 + 21));
    (void)y;
}

TEST_CASE("a run under a ledge starts below it", "[drop point]") {
    // A roof over every column from row 0 to 9: the runs start at row 10.
    Map map;
    map.solid(0, 0, 64, 10);
    const DropPoint point = map.find().value();
    CHECK(point.y == Fixed::from_int(19 + 10));
    Map deep;
    deep.solid(0, 0, 64, 20);
    const DropPoint bottom = deep.find(false).value();
    CHECK(bottom.y == Fixed::from_int(19 + 21));
}

TEST_CASE("a column free down to the water is no place, and nothing is drawn", "[drop point]") {
    Map map(64);
    const std::uint32_t before = map.state.data.random.match_random;
    CHECK_FALSE(map.find());
    CHECK(map.state.data.random.match_random == before);
}

TEST_CASE("only the run reaching the water goes; a run above a ledge stays", "[drop point]") {
    // A ledge from x 0 to 63 at rows 35..36 above open water: the run above
    // it (rows 0..6) stays, the one below it reaches the water and goes.
    Map map(64);
    map.solid(0, 35, 64, 37);
    const std::uint32_t draw = map.next_draw();
    const auto [x, y] = nth_place([](std::int32_t, std::int32_t row) { return row <= 6; }, draw);
    const DropPoint point = map.find(false).value();
    CHECK(point.x == Fixed::from_int(12 + x));
    CHECK(point.y == Fixed::from_int(19 + 6));
    (void)y;
}

TEST_CASE("solid entities on the drawn layers are in the way", "[drop point]") {
    // A crate-layer stone at (20, 30) in the air: the columns whose box
    // covers x 20 have only rows 0 and 1 above it.
    const auto blocked = [](std::int32_t x, std::int32_t y) { return y <= 21 && (x > 20 || y <= 1); };

    for (const auto& [layer, rules, logic] :
         {std::tuple{Layer::STANDING_WORMS, 0, 500}, std::tuple{Layer::CRATES, 0, 500},
          std::tuple{Layer::UNKNOWN_12, 0, 500}, std::tuple{Layer::SWINGING_WORMS, 2, 500},
          std::tuple{Layer::FLOATING_WORMS, 0, 500}}) {
        Map map;
        map.state.settings.control_rules = static_cast<std::uint8_t>(rules);
        map.state.settings.logic_version = logic;
        map.add_stone(20, 30, 0, layer);
        const std::uint32_t draw = map.next_draw();
        const auto [x, y] = nth_place(blocked, draw);
        const DropPoint point = map.find(false).value();
        CHECK(point.x == Fixed::from_int(12 + x));
        CHECK(point.y == Fixed::from_int(19 + (x > 20 ? 21 : 1)));
        (void)y;
    }
}

TEST_CASE("entities on other layers, out of the picture or not targetable are not drawn", "[drop point]") {
    const auto open = [](std::int32_t, std::int32_t y) { return y <= 21; };

    for (const auto& [layer, rules, logic, x, y, targetable] :
         {std::tuple{Layer::GRAVESTONES, 0, 500, 20, 30, 1}, std::tuple{Layer::SWINGING_WORMS, 1, 500, 20, 30, 1},
          std::tuple{Layer::CRATES, 0, 500, -5, 30, 1}, std::tuple{Layer::CRATES, 0, 500, 70, 30, 1},
          std::tuple{Layer::CRATES, 0, 500, 20, -3, 1}, std::tuple{Layer::CRATES, 0, 500, 20, 70, 1},
          std::tuple{Layer::CRATES, 0, 500, 20, 30, 0}, std::tuple{Layer::FLOATING_WORMS, 0, 37, 20, 30, 1}}) {
        Map map;
        map.state.settings.control_rules = static_cast<std::uint8_t>(rules);
        map.state.settings.logic_version = logic;
        const ObjectId stone = map.add_stone(x, y, 0, layer);
        map.entity(stone).targetable = static_cast<std::uint32_t>(targetable);
        const std::uint32_t draw = map.next_draw();
        const auto [column, row] = nth_place(open, draw);
        const DropPoint point = map.find(false).value();
        CHECK(point.x == Fixed::from_int(12 + column));
        (void)row;
    }
}

TEST_CASE("an entity without a shape is not drawn", "[drop point]") {
    for (const std::uint32_t shape : {std::uint32_t{40}, std::uint32_t{SHAPE_COUNT}}) {
        Map map;
        const ObjectId stone = map.add_stone(20, 30, 0, Layer::CRATES);
        map.entity(stone).shape = shape;
        const std::uint32_t draw = map.next_draw();
        const auto [column, row] = nth_place([](std::int32_t, std::int32_t y) { return y <= 21; }, draw);
        const DropPoint point = map.find(false).value();
        CHECK(point.x == Fixed::from_int(12 + column));
        (void)row;
    }
}

TEST_CASE("the air above a worm, a crate and some others is no place", "[drop point]") {
    // A stone standing in the ground at (32, 50): every column is within
    // reach and loses its run above the ground.
    for (const auto& [layer, logic] :
         {std::tuple{Layer::STANDING_WORMS, 500}, std::tuple{Layer::CRATES, 500}, std::tuple{Layer::UNKNOWN_12, 500},
          std::tuple{static_cast<Layer>(10), 500}, std::tuple{static_cast<Layer>(17), 500},
          std::tuple{Layer::SWINGING_WORMS, 500}, std::tuple{Layer::FLOATING_WORMS, 500}}) {
        Map map;
        map.state.settings.logic_version = logic;
        map.add_stone(32, 50, 0, layer);
        CHECK_FALSE(map.find(true, true));
    }
}

TEST_CASE("the ruled-out air reaches 64 pixels to each side", "[drop point]") {
    // A crate 60 pixels left of the map: the box's left columns it reaches
    // run from its x less 76 to its x plus 52, none of them the map's.
    Map map;
    map.add_stone(-60, 50, 0, Layer::CRATES);
    const std::uint32_t draw = map.next_draw();
    const auto [x, y] = nth_place([](std::int32_t, std::int32_t row) { return row <= 21; }, draw);
    const DropPoint point = map.find(true, true).value();
    CHECK(point.x == Fixed::from_int(12 + x));
    (void)y;
}

TEST_CASE("an entity on another layer rules nothing out", "[drop point]") {
    Map map;
    map.add_stone(32, 50, 0, Layer::GRAVESTONES);
    CHECK(map.find(true, true));
}

TEST_CASE("below logic version 44 a swinging or floating worm rules nothing out", "[drop point]") {
    for (const Layer layer : {Layer::SWINGING_WORMS, Layer::FLOATING_WORMS}) {
        Map map;
        map.state.settings.logic_version = 43;
        map.add_stone(32, 50, 0, layer);
        CHECK(map.find(true, true));
    }
}

TEST_CASE("below logic version 44 the ruled-out air is as deep at the band's ends as in its middle", "[drop point]") {
    // A crate off the map at (-50, 50): its band's last columns, 0..2, reach
    // only 2..0 rows each side from logic version 44, short of the runs; 64
    // before it.
    for (const std::int32_t logic : {43, 44}) {
        CAPTURE(logic);
        Map map;
        map.state.settings.logic_version = logic;
        map.add_stone(-50, 50, 0, Layer::CRATES);
        const std::uint32_t draw = map.next_draw();
        const auto [x, y] = nth_place(
            [&](std::int32_t column, std::int32_t row) { return row <= 21 && (logic >= 44 || column >= 3); }, draw);
        const DropPoint point = map.find(true, true).value();
        CHECK(point.x == Fixed::from_int(12 + x));
        (void)y;
    }
}

TEST_CASE("below logic version 56 a map's rows are read its width's whole bytes apart", "[drop point]") {
    // 40 pixels wide, rows of 8 bytes but read 5 apart: the ground from row
    // 30 is first met reading row 48.
    for (const std::int32_t logic : {55, 56}) {
        CAPTURE(logic);
        Map map(64);
        map.state.settings.logic_version = logic;
        map.state.setup.map_width = 40;
        map.state.landscape.mask = testing::empty_mask(40, 64);
        map.solid(0, 30, 40, 64);
        CHECK(map.find(false).value().y == Fixed::from_int(19 + (logic < 56 ? 19 : 1)));
    }
}

TEST_CASE("below logic version 56 the places' rows are kept the map's height's whole bytes apart", "[drop point]") {
    // 50 rows, the water at 50 and the ground at 48..49: the places of a
    // column are 48 bits apart, so its ground's bits are the next column's
    // top two, and no box fits there.
    for (const std::int32_t logic : {55, 56}) {
        CAPTURE(logic);
        Map map(64);
        map.state.settings.logic_version = logic;
        map.state.setup.map_height = 50;
        map.state.data.frame.water_level = 50;
        map.state.landscape.mask = testing::empty_mask(64, 50);
        map.solid(0, 48, 64, 50);
        const std::uint32_t draw = map.next_draw();
        const auto [x, y] =
            nth_place([&](std::int32_t column,
                          std::int32_t row) { return row <= 19 && (logic >= 56 || column == 0 || row >= 2); },
                      draw);
        const DropPoint point = map.find(false).value();
        CHECK(point.x == Fixed::from_int(12 + x));
        CHECK(point.y == Fixed::from_int(19 + 19));
        (void)y;
    }
}

namespace {

// Logic version -2 on a map 128 pixels wide and 256 high, its ground from
// row 150 and its water at 200, the generator at `seed`, frame 7, shape 5
// one pixel.
struct OldMap : TestWorld {
    explicit OldMap(std::uint32_t seed) {
        state.settings.logic_version = -2;
        state.setup.map_width = 128;
        state.setup.map_height = 256;
        state.data.frame.water_level = 200;
        state.data.frame.frame = 7;
        state.data.random.match_random = seed;
        state.setup.shapes[5] = testing::solid_shape(1, 1);
        state.landscape.mask = testing::empty_mask(128, 256);
        solid(0, 150, 128, 256);
    }

    std::optional<DropPoint> find(bool from_top, bool clear = false) { return find_drop_point(state, from_top, clear); }
};

}  // namespace

TEST_CASE("below logic version -1 a crate's place is a random point fallen to rest 8 pixels at a time",
          "[drop point]") {
    // The first try, (52, 30), rests at 142: 8 more is ground.
    OldMap map(0x1242);
    CHECK(map.find(false) == DropPoint{.x = Fixed::from_int(52), .y = Fixed::from_int(142)});
    CHECK(map.state.data.random.match_random == 3717743038U);
    // From the top it rises up its free column to 256 pixels above the map.
    OldMap top(0x1242);
    CHECK(top.find(true) == DropPoint{.x = Fixed::from_int(52), .y = Fixed::from_int(-258)});
    // A first try in the ground is passed over: (84, 62) on the second.
    OldMap retry(0x1246);
    CHECK(retry.find(false) == DropPoint{.x = Fixed::from_int(84), .y = Fixed::from_int(142)});
    CHECK(retry.state.data.random.match_random == 2233977054U);
    // A bordered map's points reach 1920 rows down: the seventh try.
    OldMap bordered(0x1242);
    bordered.state.setup.has_border = true;
    CHECK(bordered.find(false) == DropPoint{.x = Fixed::from_int(92), .y = Fixed::from_int(142)});
    CHECK(bordered.state.unported.parts.empty());
    // The worms' box is sampled whatever the version.
    OldMap worms(0x1242);
    worms.state.landscape.mask = testing::empty_mask(64, 256);
    worms.state.setup.map_width = 64;
    worms.solid(0, 150, 64, 256);
    CHECK(find_drop_point(worms.state, false, false, WORM_BOX));
}

TEST_CASE("below logic version -1 a crate's place clear of the worms keeps 64 pixels from mines and crates",
          "[drop point]") {
    // A mine at (52, 100) is 42 pixels from the first try's rest; two more
    // tries rest within 64 of it; the seventh, (92, 142), does not.
    OldMap map(0x1242);
    map.add_stone(52, 100, 0, Layer::MINES);
    CHECK(map.find(false, true) == DropPoint{.x = Fixed::from_int(92), .y = Fixed::from_int(142)});
    CHECK(map.state.data.random.match_random == 573927558U);
    // A gravestone is no matter.
    OldMap stone(0x1242);
    stone.add_stone(52, 100);
    CHECK(stone.find(false, true) == DropPoint{.x = Fixed::from_int(52), .y = Fixed::from_int(142)});
}

TEST_CASE("below logic version -1 a crate finds no place after 75 tries, or faults on a narrow map", "[drop point]") {
    OldMap solid_map(0x1242);
    solid_map.solid(0, 0, 128, 256);
    CHECK_FALSE(solid_map.find(false));
    // Two draws a try.
    wh::math::MatchRandom random(0x1242);

    for (int draw = 0; draw < 150; ++draw) {
        random.next(7);
    }

    CHECK(solid_map.state.data.random.match_random == random.state());
    OldMap narrow(0x1242);
    narrow.state.setup.map_width = 64;
    CHECK_FALSE(narrow.find(false));
    CHECK(noted(narrow.state, "a division WA.exe faults on (an old drop point's map width)"));
}

TEST_CASE("below logic version -1 a place clear of the worms with nothing on the map is the first rest",
          "[drop point]") {
    // Not even the match's worm.
    OldMap map(0x1242);
    const std::vector<ObjectId> entities(map.state.world.entities.slots().begin(),
                                         map.state.world.entities.slots().end());
    for (const ObjectId id : entities) {
        map.state.world.entities.empty_slot(id);
    }

    CHECK(map.find(false, true) == DropPoint{.x = Fixed::from_int(52), .y = Fixed::from_int(142)});
    CHECK(map.state.data.random.match_random == 3717743038U);
}

TEST_CASE("below logic version -1 an emptied slot is passed by, and any mine too near rules a try out",
          "[drop point]") {
    // A mine near the first try's rest and one far from it, after an
    // emptied slot: the seventh try, as with the near mine alone.
    OldMap map(0x1242);
    const ObjectId gone = map.add_stone(10, 10, 0, Layer::MINES);
    map.state.world.entities.empty_slot(gone);
    map.add_stone(52, 100, 0, Layer::MINES);
    map.add_stone(100, 10, 0, Layer::MINES);
    CHECK(map.find(false, true) == DropPoint{.x = Fixed::from_int(92), .y = Fixed::from_int(142)});
    CHECK(map.state.data.random.match_random == 573927558U);
}

TEST_CASE("below logic version -1 a rise from the top stops under an overhang", "[drop point]") {
    // A roof over rows 0..10: the first try, (52, 30), rises to under it.
    OldMap map(0x1242);
    map.solid(0, 0, 128, 11);
    CHECK(map.find(true) == DropPoint{.x = Fixed::from_int(52), .y = Fixed::from_int(14)});
}

TEST_CASE("below logic version -1 a rest in the water or at the map's top is no place", "[drop point]") {
    // The water at 100: every rest at 142 is in it, so all 75 tries fail.
    OldMap water(0x1242);
    water.state.data.frame.water_level = 100;
    CHECK_FALSE(water.find(false));
    CHECK(water.state.data.random.match_random == 413097526U);
    // Solid from row 1: a try in row 0 rests where it is, at the top.
    OldMap top(0x1240);
    top.solid(0, 1, 128, 256);
    CHECK_FALSE(top.find(false));
    CHECK(top.state.data.random.match_random == 3310002244U);
}

TEST_CASE("an entity high above or deep below the run rules out only what its window reaches", "[drop point]") {
    // Standing far below the ground the search window finds no run's
    // bottom; standing high in the air it finds a run's bottom only where
    // its window reaches it.
    Map deep;
    deep.add_stone(32, 200, 0, Layer::CRATES);
    CHECK(deep.find(true, true));
    Map high;
    high.add_stone(32, -150, 0, Layer::CRATES);
    CHECK(high.find(true, true));
}

TEST_CASE("an unusual map is not sampled", "[drop point]") {
    const auto unusual = [](const std::function<void(Map&)>& change) {
        Map map;
        change(map);
        CHECK_FALSE(map.find());
        CHECK(noted(map.state, "a drop point on an unusual map"));
    };
    unusual([](Map& map) { map.state.data.frame.water_level = 28; });
    unusual([](Map& map) { map.state.data.frame.water_level = 65; });
    unusual([](Map& map) { map.state.setup.map_width = 23; });
    unusual([](Map& map) { map.state.setup.map_width = 63; });
    unusual([](Map& map) { map.state.landscape.mask.height = 63; });
}

TEST_CASE("a run's top or bottom on a byte's edge", "[drop point]") {
    // A roof over rows 0..7: the runs start at row 8.
    Map roofed;
    roofed.solid(0, 0, 64, 8);
    CHECK(roofed.find().value().y == Fixed::from_int(19 + 8));
    // Ground from row 52: the runs end at row 23.
    Map low(52);
    CHECK(low.find(false).value().y == Fixed::from_int(19 + 23));
}

TEST_CASE("a run reaching the water goes, whether it fills its bytes or not", "[drop point]") {
    // Over open water, under a ledge at rows 26..27 (a run of 28..31) or at
    // rows 6..7 (a run of 8..31): no place is left.
    for (const std::int32_t ledge : {26, 6}) {
        Map map(64);
        map.solid(0, ledge, 64, ledge + 2);
        CHECK_FALSE(map.find());
    }
}

TEST_CASE("a shape's clear pixels are not drawn", "[drop point]") {
    // A crate-layer shape two pixels wide with only its right pixel set,
    // at (19, 30): the pixel set is at x 20.
    Map map;
    CollisionShape shape{.mask = testing::empty_mask(2, 1)};
    testing::fill(shape.mask, 1, 0, 2, 1);
    map.state.setup.shapes[4] = shape;
    const ObjectId stone = map.add_stone(19, 30, 0, Layer::CRATES);
    map.entity(stone).shape = 4;
    const std::uint32_t draw = map.next_draw();
    const auto [x, y] =
        nth_place([](std::int32_t column, std::int32_t row) { return row <= 21 && (column > 20 || row <= 1); }, draw);
    CHECK(map.find(false).value().x == Fixed::from_int(12 + x));
    (void)y;
}

TEST_CASE("an emptied slot in the lists is passed by", "[drop point]") {
    Map map;
    const ObjectId stone = map.add_stone(32, 50, 0, Layer::CRATES);
    map.state.world.layers[11].empty_slot(stone);
    map.state.world.entities.empty_slot(stone);
    CHECK(map.find(true, true));
}

TEST_CASE("the air ruled out above an entity stops at a gap once its window is spent", "[drop point]") {
    // A taller map, 128 rows with the water at 120: a ledge at rows 40..41
    // splits each column into a run of 0..11 and one of 42..81 over the
    // ground at 110. An entity on the ground (layer 17, not drawn) rules
    // out the lower run only.
    Map map;
    map.state.setup.map_height = 128;
    map.state.data.frame.water_level = 120;
    map.state.landscape.mask = testing::empty_mask(64, 128);
    map.solid(0, 40, 64, 42);
    map.solid(0, 110, 64, 128);
    map.add_stone(32, 110, 0, static_cast<Layer>(17));
    CHECK(map.find(false, true).value().y == Fixed::from_int(19 + 11));
}

TEST_CASE("the placement generator picks the place and leaves the match's alone", "[drop point]") {
    Map map;
    wh::math::Lcg random(0x5678);
    map.state.transient.placement_random = random;
    const std::uint32_t draw = random.next();
    const auto [x, y] = nth_place([](std::int32_t, std::int32_t row) { return row <= 21; }, draw);
    const DropPoint point = find_drop_point(map.state, true, false, CRATE_BOX, DropRandom::PLACEMENT).value();
    CHECK(point.x == Fixed::from_int(12 + x));
    CHECK(map.state.transient.placement_random == random);
    CHECK(map.state.data.random.match_random == 0x1234);
    (void)y;
}

TEST_CASE("a worm's respawn is a place clear of the worms, or else any place", "[drop point]") {
    Map clear;
    Map expected;
    CHECK(pick_worm_respawn_position(clear.state, DropRandom::MATCH) ==
          find_drop_point(expected.state, false, true, WORM_BOX));
    // A worm at (32, 50) rules out every column's air; the second search
    // takes a place beside it all the same.
    Map crowded;
    crowded.add_stone(32, 50, 0, Layer::STANDING_WORMS);
    Map any;
    any.add_stone(32, 50, 0, Layer::STANDING_WORMS);
    CHECK_FALSE(find_drop_point(any.state, false, true, WORM_BOX));
    const DropPoint beside = find_drop_point(any.state, false, false, WORM_BOX).value();
    CHECK(pick_worm_respawn_position(crowded.state, DropRandom::MATCH) == beside);
}

TEST_CASE("with no place a worm waits above a map without a border, in a drawn column", "[drop point]") {
    // No ground: every column is free down to the water, so no place.
    Map map(64);
    const std::uint32_t draw = map.next_draw();
    const DropPoint point = pick_worm_respawn_position(map.state, DropRandom::MATCH).value();
    CHECK(point.x == Fixed::from_int(static_cast<std::int32_t>((draw & 0xFFFFU) % 64)));
    CHECK(point.y == Fixed::from_raw(-0x70000));
    // Below logic version 42 a quarter of the map's height up.
    Map old(64);
    old.state.settings.logic_version = 41;
    CHECK(pick_worm_respawn_position(old.state, DropRandom::MATCH).value().y == Fixed::from_int(-16));
    // The placement generator draws the column at setup.
    Map setup(64);
    wh::math::Lcg random(0x9ABC);
    setup.state.transient.placement_random = random;
    const std::uint32_t placement_draw = random.next();
    CHECK(pick_worm_respawn_position(setup.state, DropRandom::PLACEMENT).value().x ==
          Fixed::from_int(static_cast<std::int32_t>((placement_draw & 0xFFFFU) % 64)));
    CHECK(setup.state.data.random.match_random == 0x1234);
}

TEST_CASE("with no place on a bordered map a worm goes to the middle by the lowest place", "[drop point]") {
    Map map(64);
    map.state.setup.has_border = true;
    map.state.data.frame.lowest_spawn_y = 40;
    const DropPoint point = pick_worm_respawn_position(map.state, DropRandom::MATCH).value();
    CHECK(point.x == Fixed::from_int(32));
    CHECK(point.y == Fixed::from_int(39));
    CHECK(map.state.data.random.game_state == GameState::PLAYING);
    CHECK(map.state.data.random.match_random == 0x1234);
    // Below logic version 43, 64 pixels below it, and the match shows an
    // error.
    Map old(64);
    old.state.settings.logic_version = 42;
    old.state.setup.has_border = true;
    old.state.data.frame.lowest_spawn_y = 40;
    CHECK(pick_worm_respawn_position(old.state, DropRandom::MATCH).value().y == Fixed::from_int(104));
    CHECK(old.state.data.random.game_state == GameState::FAULT);
}

TEST_CASE("with no place on a map of no width WA.exe faults", "[drop point]") {
    Map map(64);
    map.state.setup.map_width = 0;
    CHECK_FALSE(pick_worm_respawn_position(map.state, DropRandom::MATCH));
    CHECK(noted(map.state, "a division WA.exe faults on (a map of no width)"));
}
