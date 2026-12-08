// SPDX-License-Identifier: GPL-3.0-or-later
// Where entities may be (the collision test, and its users): shapes over
// shapes and the landscape's mask, the broad phase and its cache, the
// scheme's phasing and roof, and the moves built on the test.
#include <world/collision.hh>

#include <wh/sim/state/layer.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

using namespace wh::sim;
using testing::empty_mask;
using testing::PIXEL_SHAPE;
using testing::SQUARE_SHAPE;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::px;

namespace {

constexpr std::int32_t INT32_LOWEST = std::numeric_limits<std::int32_t>::min();
constexpr std::int32_t INT32_HIGHEST = std::numeric_limits<std::int32_t>::max();

// What a move along the speed hit, and the part of the step's time it left.
struct Move {
    Hit hit;
    std::int32_t time_left = 0;
};

// Gives the entity a speed and moves it along it for a whole step's time.
Move move_by(TestWorld& world, ObjectId id, Fixed speed_x, Fixed speed_y) {
    EntityBlock& block = world.entity(id);
    block.speed_x = speed_x;
    block.speed_y = speed_y;
    std::int32_t time_left = 0x10000;
    const Hit hit = move_along_speed(world.state, id, time_left);
    return {hit, time_left};
}

}  // namespace

TEST_CASE("the worms' layers run from the standing worms to the swimming ones", "[collision]") {
    CHECK_FALSE(worm_layer(Layer::LANDSCAPE));
    CHECK(worm_layer(Layer::STANDING_WORMS));
    CHECK(worm_layer(Layer::SWIMMING_WORMS));
    CHECK_FALSE(worm_layer(Layer::TIMED_CHARGES));
}

TEST_CASE("shapes outside the table or not loaded overlap nothing", "[collision]") {
    TestWorld world;
    const MatchState& state = world.state;
    const auto past_the_table = static_cast<std::uint32_t>(SHAPE_COUNT);
    CHECK(shapes_overlap(state, PIXEL_SHAPE, 5, 5, PIXEL_SHAPE, 5, 5));
    CHECK_FALSE(shapes_overlap(state, past_the_table, 5, 5, PIXEL_SHAPE, 5, 5));
    CHECK_FALSE(shapes_overlap(state, PIXEL_SHAPE, 5, 5, past_the_table, 5, 5));
    CHECK_FALSE(shapes_overlap(state, 7, 5, 5, PIXEL_SHAPE, 5, 5));
    CHECK_FALSE(shapes_overlap(state, PIXEL_SHAPE, 5, 5, 7, 5, 5));
}

TEST_CASE("two solid shapes overlap where their pixels meet", "[collision]") {
    TestWorld world;
    const MatchState& state = world.state;
    // The square at (10, 10) covers 10..12 both ways.
    CHECK(shapes_overlap(state, SQUARE_SHAPE, 10, 10, PIXEL_SHAPE, 12, 12));
    CHECK(shapes_overlap(state, PIXEL_SHAPE, 12, 12, SQUARE_SHAPE, 10, 10));
    CHECK(shapes_overlap(state, PIXEL_SHAPE, 10, 10, SQUARE_SHAPE, 10, 10));
    CHECK_FALSE(shapes_overlap(state, SQUARE_SHAPE, 10, 10, PIXEL_SHAPE, 13, 10));
    CHECK_FALSE(shapes_overlap(state, SQUARE_SHAPE, 10, 10, PIXEL_SHAPE, 9, 11));
    CHECK_FALSE(shapes_overlap(state, PIXEL_SHAPE, 11, 9, SQUARE_SHAPE, 10, 10));
    CHECK_FALSE(shapes_overlap(state, PIXEL_SHAPE, 10, 10, PIXEL_SHAPE, 45, 10));
}

TEST_CASE("the landscape's shape tests the landscape's mask, either way round", "[collision]") {
    TestWorld world;
    world.solid(20, 30, 21, 31);
    const MatchState& state = world.state;
    CHECK(shapes_overlap(state, PIXEL_SHAPE, 20, 30, LANDSCAPE_SHAPE, 0, 0));
    CHECK(shapes_overlap(state, LANDSCAPE_SHAPE, 0, 0, PIXEL_SHAPE, 20, 30));
    CHECK_FALSE(shapes_overlap(state, LANDSCAPE_SHAPE, 0, 0, PIXEL_SHAPE, 21, 30));
    // A landscape placed 5 pixels right holds the pixel at 25.
    CHECK(shapes_overlap(state, LANDSCAPE_SHAPE, 5, 0, PIXEL_SHAPE, 25, 30));
    CHECK_FALSE(shapes_overlap(state, LANDSCAPE_SHAPE, 5, 0, PIXEL_SHAPE, 20, 30));
    // Two landscapes are never tested against each other.
    CHECK_FALSE(shapes_overlap(state, LANDSCAPE_SHAPE, 0, 0, LANDSCAPE_SHAPE, 0, 0));
    // A shape across two of the 32-pixel words a row is walked in.
    world.solid(32, 10, 33, 11);
    CHECK(shapes_overlap(state, SQUARE_SHAPE, 30, 9, LANDSCAPE_SHAPE, 0, 0));
    CHECK_FALSE(shapes_overlap(state, SQUARE_SHAPE, 29, 9, LANDSCAPE_SHAPE, 0, 0));
}

TEST_CASE("the rows a mask holds no bytes for are empty", "[collision]") {
    TestWorld world;
    // A landscape of two rows that holds only the first, solid.
    CollisionMask& land = world.state.landscape.mask;
    land = empty_mask(32, 2);
    land.rows.assign(land.stride, 0xFF);
    CHECK(shapes_overlap(world.state, PIXEL_SHAPE, 5, 0, LANDSCAPE_SHAPE, 0, 0));
    CHECK_FALSE(shapes_overlap(world.state, PIXEL_SHAPE, 5, 1, LANDSCAPE_SHAPE, 0, 0));

    // A shape two pixels tall whose second row is missing, over a landscape
    // solid only in its second row.
    land = empty_mask(32, 2);
    testing::fill(land, 0, 1, 32, 2);
    CollisionShape shape = testing::solid_shape(1, 2);
    shape.mask.rows.resize(shape.mask.stride);
    world.state.setup.shapes[7] = shape;
    CHECK_FALSE(shapes_overlap(world.state, 7, 5, 0, LANDSCAPE_SHAPE, 0, 0));
    CHECK(shapes_overlap(world.state, 7, 5, 1, LANDSCAPE_SHAPE, 0, 0));
}

TEST_CASE("nothing is in the way of an entity the match does not know", "[collision]") {
    TestWorld world;
    world.solid(0, 0, 64, 64);
    const ObjectId unknown{999};
    CHECK(find_collision(world.state, unknown, px(5), px(5), PIXEL_SHAPE, layer_bit(Layer::LANDSCAPE)) == NO_OBJECT);
    CHECK(find_collision_at(world.state, unknown, px(5), px(5)) == NO_OBJECT);
    world.state.transient.collision_cache.entity = world.landscape;
    refresh_overlaps(world.state, unknown);
    CHECK(world.state.transient.collision_cache.entity == world.landscape);
}

TEST_CASE("the first entity in the way, from the lowest layer up, among the layers asked", "[collision]") {
    TestWorld world;
    world.solid(20, 20, 21, 21);
    const ObjectId self = world.add_stone(5, 5, layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::GRAVESTONES));
    const ObjectId stone = world.add_stone(20, 20);
    CHECK(find_collision_at(world.state, self, px(20), px(20)) == world.landscape);
    CHECK(find_collision(world.state, self, px(20), px(20), PIXEL_SHAPE, layer_bit(Layer::GRAVESTONES)) == stone);
    CHECK(find_collision(world.state, self, px(21), px(20), PIXEL_SHAPE,
                         layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::GRAVESTONES)) == NO_OBJECT);
    // No layers, no test.
    CHECK(find_collision(world.state, self, px(20), px(20), PIXEL_SHAPE, 0) == NO_OBJECT);
}

TEST_CASE("an entity out of the broad phase is passed through", "[collision]") {
    TestWorld world;
    const ObjectId self = world.add_stone(5, 5, layer_bit(Layer::GRAVESTONES));
    const ObjectId stone = world.add_stone(20, 20);
    world.entity(stone).targetable = 0;
    CHECK(find_collision_at(world.state, self, px(20), px(20)) == NO_OBJECT);
    // Nor is it marked as overlapping where the tester is.
    EntityBase& entity = *entity_of(world.state, stone);
    entity.broadphase_overlap = true;
    world.entity(self).x = px(20);
    world.entity(self).y = px(20);
    refresh_overlaps(world.state, self);
    CHECK_FALSE(entity.broadphase_overlap);
}

TEST_CASE("an entity the tester already overlaps where it is does not stop it", "[collision]") {
    TestWorld world;
    const ObjectId self = world.add_stone(20, 20, layer_bit(Layer::GRAVESTONES));
    // A square over (20..22, 20..22).
    const ObjectId stone = world.add_stone(20, 20);
    world.entity(stone).shape = SQUARE_SHAPE;
    CHECK(find_collision_at(world.state, self, px(21), px(20)) == NO_OBJECT);
    CHECK(entity_of(world.state, stone)->broadphase_overlap);
    // From outside the square it is in the way.
    world.entity(self).x = px(19);
    CHECK(find_collision_at(world.state, self, px(20), px(20)) == stone);
    CHECK_FALSE(entity_of(world.state, stone)->broadphase_overlap);
}

TEST_CASE("the landscape is passed through where the tester is in it only by the scheme's rule", "[collision]") {
    TestWorld world;
    world.solid(20, 20, 22, 21);
    const ObjectId self = world.add_stone(20, 20);
    CHECK(find_collision_at(world.state, self, px(21), px(20)) == world.landscape);
    CHECK_FALSE(entity_of(world.state, world.landscape)->broadphase_overlap);
    world.state.settings.terrain_overlap_phasing = true;
    // A cache of another entity: the overlaps are worked out again.
    world.state.transient.collision_cache.entity = world.landscape;
    CHECK(find_collision_at(world.state, self, px(21), px(20)) == NO_OBJECT);
    CHECK(entity_of(world.state, world.landscape)->broadphase_overlap);
}

TEST_CASE("an entity tested again from where it was keeps its overlaps, even stale ones", "[collision]") {
    TestWorld world;
    const ObjectId self = world.add_stone(20, 20, layer_bit(Layer::GRAVESTONES));
    const ObjectId stone = world.add_stone(20, 20);
    refresh_overlaps(world.state, self);
    const CollisionCache cached = world.state.transient.collision_cache;
    CHECK(cached.entity == self);
    CHECK(cached.shape == PIXEL_SHAPE);
    CHECK(cached.collides_with == layer_bit(Layer::GRAVESTONES));
    CHECK(cached.x == px(20));
    CHECK(entity_of(world.state, stone)->broadphase_overlap);
    // The stone moves on; its flag is reused while the tester stays put.
    world.entity(stone).x = px(25);
    CHECK(find_collision_at(world.state, self, px(25), px(20)) == NO_OBJECT);
    // A new shape is a new test: the square at (23, 20) reaches the stone.
    world.entity(self).shape = SQUARE_SHAPE;
    CHECK(find_collision_at(world.state, self, px(23), px(20)) == stone);
    CHECK_FALSE(entity_of(world.state, stone)->broadphase_overlap);
    CHECK(world.state.transient.collision_cache.shape == SQUARE_SHAPE);
}

TEST_CASE("an entity that collides with nothing marks nothing", "[collision]") {
    TestWorld world;
    const ObjectId self = world.add_stone(20, 20, 0);
    const ObjectId stone = world.add_stone(30, 30);
    entity_of(world.state, stone)->broadphase_overlap = true;
    refresh_overlaps(world.state, self);
    CHECK(world.state.transient.collision_cache.entity == self);
    CHECK(world.state.transient.collision_cache.collides_with == 0u);
    CHECK(entity_of(world.state, stone)->broadphase_overlap);
}

TEST_CASE("with enemy phasing a worm passes through the enemy's worms", "[collision]") {
    TestWorld world({2, 1});
    world.state.settings.enemy_phasing = Phasing::WORMS;
    world.place_worm(1, 1, 10, 10, layer_bit(Layer::STANDING_WORMS));
    world.place_worm(1, 2, 20, 10);
    world.place_worm(2, 1, 30, 10);
    const ObjectId self = world.worm_id(1, 1);
    CHECK(find_collision_at(world.state, self, px(30), px(10)) == NO_OBJECT);
    CHECK(find_collision_at(world.state, self, px(20), px(10)) == world.worm_id(1, 2));
}

TEST_CASE("with friendly phasing a worm passes through its own side's worms", "[collision]") {
    TestWorld world({2, 1});
    world.state.settings.friendly_phasing = Phasing::WORMS;
    world.place_worm(1, 1, 10, 10, layer_bit(Layer::STANDING_WORMS) | layer_bit(Layer::GRAVESTONES));
    world.place_worm(1, 2, 20, 10);
    world.place_worm(2, 1, 30, 10);
    const ObjectId stone = world.add_stone(40, 10);
    const ObjectId self = world.worm_id(1, 1);
    CHECK(find_collision_at(world.state, self, px(20), px(10)) == NO_OBJECT);
    CHECK(find_collision_at(world.state, self, px(30), px(10)) == world.worm_id(2, 1));
    // Phasing is between worms of teams only.
    CHECK(find_collision_at(world.state, self, px(40), px(10)) == stone);
    // A team of another alliance is allied when the alliances match.
    world.set_alliance(2, 0);
    CHECK(find_collision_at(world.state, self, px(30), px(10)) == NO_OBJECT);
}

TEST_CASE("outside the worms' layers phasing takes the scheme's second level", "[collision]") {
    TestWorld world({2});
    world.state.settings.friendly_phasing = Phasing::WORMS;
    world.place_worm(1, 1, 10, 10, layer_bit(Layer::STANDING_WORMS) | layer_bit(static_cast<Layer>(9)));
    world.place_worm(1, 2, 20, 10);
    const ObjectId self = world.worm_id(1, 1);
    const ObjectId other = world.worm_id(1, 2);
    // A worm off the worms' layers 2..7 needs level 2 to pass.
    world.worm(1, 1).entity.block.layer = Layer::TIMED_CHARGES;
    CHECK(find_collision_at(world.state, self, px(20), px(10)) == other);
    world.worm(1, 1).entity.block.layer = Layer::STANDING_WORMS;
    change_layer(world.state, other, static_cast<Layer>(9));
    CHECK(find_collision_at(world.state, self, px(20), px(10)) == other);
    world.state.settings.friendly_phasing = Phasing::ENTITIES;
    CHECK(find_collision_at(world.state, self, px(20), px(10)) == NO_OBJECT);
}

TEST_CASE("an entity of no team does not phase", "[collision]") {
    TestWorld world;
    world.state.settings.friendly_phasing = Phasing::DAMAGE;
    world.state.settings.enemy_phasing = Phasing::DAMAGE;
    const ObjectId self = world.add_stone(10, 10, layer_bit(Layer::STANDING_WORMS));
    world.place_worm(1, 1, 20, 10);
    CHECK(find_collision_at(world.state, self, px(20), px(10)) == world.worm_id(1, 1));
}

TEST_CASE("under the scheme's roof the top of the map stops a worm", "[collision]") {
    TestWorld world;
    world.state.setup.map_width = 100;
    world.state.settings.roof_mode = RoofMode::MAP_WIDTH;
    world.state.setup.has_border = true;
    world.place_worm(1, 1, 50, 30);
    const ObjectId self = world.worm_id(1, 1);
    // Above y = 17 within the map's width, whatever the mask holds.
    CHECK(find_collision_at(world.state, self, px(50), px(16)) == world.landscape);
    CHECK(find_collision_at(world.state, self, px(50), px(-40)) == world.landscape);
    CHECK(find_collision_at(world.state, self, px(50), px(17)) == NO_OBJECT);
    // The roof reaches 4 pixels past the map's right edge, and not past it
    // in mode 1.
    CHECK(find_collision_at(world.state, self, px(103), px(10)) == world.landscape);
    CHECK(find_collision_at(world.state, self, px(104), px(10)) == NO_OBJECT);
    world.state.settings.roof_mode = RoofMode::EVERYWHERE;
    CHECK(find_collision_at(world.state, self, px(104), px(10)) == world.landscape);
}

TEST_CASE("the roof needs a border or the scheme's borderless rule, and stops only worms", "[collision]") {
    TestWorld world;
    world.state.setup.map_width = 100;
    world.state.settings.roof_mode = RoofMode::MAP_WIDTH;
    world.place_worm(1, 1, 50, 30, layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::GRAVESTONES));
    const ObjectId self = world.worm_id(1, 1);
    CHECK(find_collision_at(world.state, self, px(50), px(10)) == NO_OBJECT);
    world.state.settings.roof_without_border = true;
    CHECK(find_collision_at(world.state, self, px(50), px(10)) == world.landscape);
    // Another layer has no roof: there only a shape stops the worm.
    world.worm(1, 1).entity.block.collides_with = layer_bit(Layer::GRAVESTONES);
    CHECK(find_collision_at(world.state, self, px(50), px(10)) == NO_OBJECT);
    const ObjectId stone = world.add_stone(50, 10);
    CHECK(find_collision_at(world.state, self, px(50), px(10)) == stone);
    // Nor does a gravestone hit the roof.
    const ObjectId tester = world.add_stone(50, 40);
    CHECK(find_collision_at(world.state, tester, px(50), px(12)) == NO_OBJECT);
}

TEST_CASE("an entity moves only where nothing is in the way, and wakes up when it does", "[collision]") {
    TestWorld world;
    world.solid(20, 20, 21, 21);
    const ObjectId stone = world.add_stone(10, 20);
    EntityBlock& block = world.entity(stone);
    block.resting = 1;
    CHECK_FALSE(move_to(world.state, stone, px(20), px(20)));
    CHECK(block.x == px(10));
    CHECK(block.resting == 1);
    CHECK(move_to(world.state, stone, px(21), px(20)));
    CHECK(block.x == px(21));
    CHECK(block.resting == 0);
}

TEST_CASE("a probe tests a place; before logic version 24 by moving there and back", "[collision]") {
    TestWorld world;
    world.solid(20, 20, 21, 21);
    const ObjectId stone = world.add_stone(10, 20);
    EntityBlock& block = world.entity(stone);
    world.state.settings.logic_version = 23;
    block.resting = 1;
    CHECK_FALSE(probe_position(world.state, stone, px(20), px(20)));
    CHECK(block.resting == 1);
    CHECK(probe_position(world.state, stone, px(21), px(20)));
    // Back where it was, but awake.
    CHECK(block.x == px(10));
    CHECK(block.resting == 0);

    world.state.settings.logic_version = 24;
    block.resting = 1;
    CHECK_FALSE(probe_position(world.state, stone, px(20), px(20)));
    CHECK(block.resting == 1);
    CHECK(probe_position(world.state, stone, px(21), px(20)));
    CHECK(block.x == px(10));
    CHECK(block.resting == 0);
    block.resting = -1;
    CHECK(probe_position(world.state, stone, px(21), px(20)));
    CHECK(block.resting == -1);
}

TEST_CASE("a step along the ground climbs a wall or drops to the ground below", "[collision]") {
    TestWorld world;
    world.solid(11, 18, 12, 21);
    world.solid(9, 23, 10, 24);
    const ObjectId stone = world.add_stone(10, 20);
    Fixed x = px(10);
    Fixed y = px(20);
    // The wall at 11 is three pixels tall: two steps are not enough.
    CHECK(slide_x(world.state, stone, px(1), x, y, 2) == Slide::BLOCKED);
    CHECK(x == px(10));
    CHECK(slide_x(world.state, stone, px(1), x, y, 0) == Slide::BLOCKED);
    CHECK(slide_x(world.state, stone, px(1), x, y, 3) == Slide::MOVED);
    CHECK(x == px(11));
    CHECK(y == px(17));
    // Left, the ground is two pixels down.
    x = px(10);
    y = px(20);
    CHECK(slide_x(world.state, stone, px(-1), x, y, 3) == Slide::MOVED);
    CHECK(x == px(9));
    CHECK(y == px(22));
    // With two steps it is not reached: a fall, y left as it was.
    x = px(10);
    y = px(20);
    CHECK(slide_x(world.state, stone, px(-1), x, y, 2) == Slide::FALLING);
    CHECK(x == px(9));
    CHECK(y == px(20));
    // Without steps a free step is a fall.
    x = px(10);
    CHECK(slide_x(world.state, stone, px(-1), x, y, 0) == Slide::FALLING);
    CHECK(x == px(9));
}

TEST_CASE("from logic version 196 a step saturates at the edge of the coordinates", "[collision]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(10, 20);
    const auto slide = [&](std::int32_t from, std::int32_t dx) {
        Fixed x = Fixed::from_raw(from);
        Fixed y = px(20);
        CHECK(slide_x(world.state, stone, Fixed::from_raw(dx), x, y, 0) == Slide::FALLING);
        return x.raw();
    };
    CHECK(slide(0x7FFF8000, 0x10000) == INT32_HIGHEST);
    CHECK(slide(-0x7FFF8000, -0x10000) == INT32_LOWEST);
    CHECK(slide(-0x50000, 0x10000) == -0x40000);
    CHECK(slide(-0x50000, -0x10000) == -0x60000);
    CHECK(slide(0, 0x10000) == 0x10000);
    // Before, it wraps.
    world.state.settings.logic_version = 195;
    CHECK(slide(0x7FFF8000, 0x10000) == -0x7FFF8000);
}

TEST_CASE("the ground's slope is the average step over three pixels each side", "[collision]") {
    TestWorld world;

    // Ground rising one pixel a pixel to the right: column x is solid from
    // row 30 - x down.
    for (std::int32_t x = 0; x < 30; ++x) {
        world.solid(x, 30 - x, x + 1, 64);
    }

    const ObjectId stone = world.add_stone(10, 19, layer_bit(Layer::GRAVESTONES));
    CHECK(ground_slope(world.state, stone, px(10), px(19), 3) == std::optional<std::int32_t>(-0x10000));
    // The entity's own layers are put back.
    CHECK(world.entity(stone).collides_with == layer_bit(Layer::GRAVESTONES));
}

TEST_CASE("no slope without ground right below, or room to either side", "[collision]") {
    TestWorld world;
    // A pit one pixel wide and two deep at (10, 20).
    world.solid(9, 19, 10, 22);
    world.solid(11, 19, 12, 22);
    world.solid(10, 21, 11, 22);
    const ObjectId stone = world.add_stone(10, 20, layer_bit(Layer::GRAVESTONES));
    CHECK(ground_slope(world.state, stone, px(10), px(20), 1) == std::nullopt);
    CHECK(world.entity(stone).collides_with == layer_bit(Layer::GRAVESTONES));
    CHECK(ground_slope(world.state, stone, px(10), px(10), 1) == std::nullopt);
    CHECK(world.entity(stone).collides_with == layer_bit(Layer::GRAVESTONES));
}

TEST_CASE("a move along x stops at a wall to the right, at the end of the last free pixel", "[collision]") {
    TestWorld world;
    world.solid(12, 20, 13, 21);
    const ObjectId stone = world.add_stone(10, 20);
    const Move result = move_by(world, stone, px(3), Fixed());
    CHECK(result.hit.other == world.landscape);
    CHECK(result.hit.direction == HitSide::RIGHT);
    CHECK(world.entity(stone).x == Fixed::from_raw(0xBFFFF));
    CHECK(world.entity(stone).y == px(20));
    // A third of the way: two thirds of the time are left.
    CHECK(result.time_left == 0xAAAB);
}

TEST_CASE("a move along x rising into the ground is hit from above", "[collision]") {
    TestWorld world;
    world.solid(11, 19, 12, 20);
    const ObjectId stone = world.add_stone(10, 20);
    const Move result = move_by(world, stone, px(3), px(-1));
    CHECK(result.hit.other == world.landscape);
    CHECK(result.hit.direction == HitSide::UP);
    CHECK(world.entity(stone).x == px(11));
    CHECK(world.entity(stone).y == px(20));
    CHECK(result.time_left == 0xAAAB);
}

TEST_CASE("a move along x sinking into the ground is hit from below, at the end of its row", "[collision]") {
    TestWorld world;
    // Two thirds of the way along x it reaches row 21.
    world.solid(12, 21, 13, 22);
    const ObjectId stone = world.add_stone(10, 20);
    const Move result = move_by(world, stone, px(3), px(2));
    CHECK(result.hit.other == world.landscape);
    CHECK(result.hit.direction == HitSide::DOWN);
    CHECK(world.entity(stone).x == px(12));
    CHECK(world.entity(stone).y == Fixed::from_raw(px(20).raw() | 0xFFFF));
    CHECK(result.time_left == 0x5556);
}

TEST_CASE("a move along y rising into the ground is hit from above", "[collision]") {
    TestWorld world;
    world.solid(10, 18, 11, 19);
    const ObjectId stone = world.add_stone(10, 20);
    const Move result = move_by(world, stone, Fixed(), px(-3));
    CHECK(result.hit.other == world.landscape);
    CHECK(result.hit.direction == HitSide::UP);
    CHECK(world.entity(stone).x == px(10));
    CHECK(world.entity(stone).y == px(19));
    CHECK(result.time_left == 0xAAAB);
}

TEST_CASE("a move along y drifting left into the ground is hit from the left", "[collision]") {
    TestWorld world;
    world.solid(9, 21, 10, 22);
    const ObjectId stone = world.add_stone(10, 20);
    const Move result = move_by(world, stone, px(-1), px(3));
    CHECK(result.hit.other == world.landscape);
    CHECK(result.hit.direction == HitSide::LEFT);
    CHECK(world.entity(stone).x == px(10));
    CHECK(world.entity(stone).y == px(21));
    CHECK(result.time_left == 0xAAAB);
}

TEST_CASE("a move along y drifting right into the ground is hit from the right", "[collision]") {
    TestWorld world;
    // Two thirds of the way along y it reaches column 11.
    world.solid(11, 22, 12, 23);
    const ObjectId stone = world.add_stone(10, 20);
    const Move result = move_by(world, stone, px(2), px(3));
    CHECK(result.hit.other == world.landscape);
    CHECK(result.hit.direction == HitSide::RIGHT);
    CHECK(world.entity(stone).x == Fixed::from_raw(px(10).raw() | 0xFFFF));
    CHECK(world.entity(stone).y == px(22));
    CHECK(result.time_left == 0x5556);
}

TEST_CASE("a move of half the coordinates' range is the fault WA.exe would stop on", "[collision]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(0, 20);
    // From x = 0 by the most negative speed, with no y to go: the progress
    // along y divides by zero.
    const Move result = move_by(world, stone, Fixed::from_raw(INT32_LOWEST), Fixed());
    CHECK(noted(world.state, "a division WA.exe faults on (the physics step's progress)"));
    CHECK(result.hit.other == NO_OBJECT);
    CHECK(result.time_left == 0);
    CHECK(world.entity(stone).x == Fixed::from_raw(INT32_LOWEST));
    CHECK(world.entity(stone).y == px(20));
}

TEST_CASE("a move of half the range along y alone goes straight there", "[collision]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 0);
    const Move result = move_by(world, stone, Fixed(), Fixed::from_raw(INT32_LOWEST));
    CHECK(result.hit.other == NO_OBJECT);
    CHECK(result.time_left == 0);
    CHECK(world.entity(stone).x == px(5));
    CHECK(world.entity(stone).y == Fixed::from_raw(INT32_LOWEST));
}

TEST_CASE("from logic version 60 a move saturates at the edge of the coordinates", "[collision]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 5);
    world.entity(stone).x = Fixed::from_raw(0x7FFF8000);
    move_by(world, stone, px(1), Fixed());
    CHECK(world.entity(stone).x == Fixed::from_raw(INT32_HIGHEST));
    world.entity(stone).x = Fixed::from_raw(-0x7FFF8000);
    move_by(world, stone, px(-1), Fixed());
    CHECK(world.entity(stone).x == Fixed::from_raw(INT32_LOWEST));
    // Left of 0 a move is plain either way.
    world.entity(stone).x = px(-5);
    move_by(world, stone, px(1), Fixed());
    CHECK(world.entity(stone).x == px(-4));
    move_by(world, stone, px(-1), Fixed());
    CHECK(world.entity(stone).x == px(-5));
}

TEST_CASE("before logic version 60 a move wraps, and the walk goes the long way round", "[collision]") {
    TestWorld world;
    world.state.settings.logic_version = 59;
    const ObjectId stone = world.add_stone(5, 5);
    world.entity(stone).x = Fixed::from_raw(0x7FFF8000);
    const Move result = move_by(world, stone, px(1), Fixed());
    CHECK(result.hit.other == NO_OBJECT);
    CHECK(world.entity(stone).x == Fixed::from_raw(-0x7FFF8000));
}

TEST_CASE("a drowned barrel, mine or layer-12 entity sinks through the ground", "[collision]") {
    TestWorld world;
    world.solid(10, 21, 11, 24);
    world.state.setup.shapes[5] = testing::solid_shape(1, 1);
    world.state.setup.shapes[9] = testing::solid_shape(1, 1);
    const auto fall = [&](std::int32_t version, Layer layer, std::uint32_t shape, std::uint32_t drowned) {
        world.state.settings.logic_version = version;
        const ObjectId stone = world.add_stone(10, 20, layer_bit(Layer::LANDSCAPE), layer);
        world.entity(stone).shape = shape;
        world.entity(stone).drowned = drowned;
        const Move result = move_by(world, stone, Fixed(), px(3));
        return result.hit.other == NO_OBJECT && world.entity(stone).y == px(23);
    };
    CHECK(fall(400, Layer::UNKNOWN_12, PIXEL_SHAPE, 1));
    CHECK(fall(400, Layer::GRAVESTONES, 5, 1));
    CHECK(fall(400, Layer::GRAVESTONES, 9, 1));
    CHECK_FALSE(fall(400, Layer::UNKNOWN_12, PIXEL_SHAPE, 0));
    CHECK_FALSE(fall(400, Layer::GRAVESTONES, PIXEL_SHAPE, 1));
    // Layer 12 sinks from logic version 35, the shapes from 8.
    CHECK_FALSE(fall(34, Layer::UNKNOWN_12, PIXEL_SHAPE, 1));
    CHECK(fall(34, Layer::GRAVESTONES, 5, 1));
    CHECK_FALSE(fall(7, Layer::GRAVESTONES, 5, 1));
}

TEST_CASE("an entity changes layer to the end of both its lists", "[collision]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 5);
    const ObjectId other = world.add_stone(6, 5);
    world.state.transient.collision_cache.entity = stone;
    change_layer(world.state, stone, static_cast<Layer>(14));
    CHECK(world.entity(stone).layer == static_cast<Layer>(14));
    CHECK(world.state.transient.collision_cache.entity == NO_OBJECT);
    CHECK_FALSE(world.state.world.layers[13].index_of(stone).has_value());
    CHECK(world.state.world.layers[14].slots().back() == stone);
    CHECK(world.state.world.entities.slots().back() == stone);
    CHECK(world.state.world.entities.index_of(other) < world.state.world.entities.index_of(stone));
}

TEST_CASE("a layer out of range is the fault WA.exe would stop on", "[collision]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 5);
    change_layer(world.state, stone, static_cast<Layer>(32));
    CHECK(noted(world.state, "an entity layer out of range"));
    CHECK(world.entity(stone).layer == Layer::GRAVESTONES);
    CHECK(world.state.world.layers[13].index_of(stone).has_value());
    world.state.unported.parts.clear();
    world.entity(stone).layer = static_cast<Layer>(40);  // past the last list
    change_layer(world.state, stone, Layer::MOVING_WORMS);
    CHECK(noted(world.state, "an entity layer out of range"));
    CHECK(world.entity(stone).layer == static_cast<Layer>(40));
    CHECK_FALSE(world.state.world.layers[3].index_of(stone).has_value());
}
