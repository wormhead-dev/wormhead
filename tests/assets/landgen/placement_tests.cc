// SPDX-License-Identifier: GPL-3.0-or-later
// The random terrain's bridges and theme objects (landgen/placement.hh):
// each step on hand-made cell grids, then the random passes.
#include <landgen/generator.hh>
#include <landgen/picture_ops.hh>
#include <landgen/placement.hh>

#include <wh/assets/maps/level_objects.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace wh::assets::landgen;
using wh::assets::Image;
using wh::assets::LevelObject;
using wh::assets::ObjectAnchor;
using wh::assets::ObjectDrawing;

namespace {

constexpr auto SOLID_CELL = static_cast<std::uint8_t>(Cell::SOLID);
constexpr auto RESERVED_CELL = static_cast<std::uint8_t>(Cell::RESERVED);

void fill(Image& picture, std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom,
          std::uint8_t value) {
    for (std::int32_t y = top; y < bottom; ++y) {
        for (std::int32_t x = left; x < right; ++x) {
            set_pixel(picture, x, y, value);
        }
    }
}

// A width x height map (in pixels) with its art, masks and cell grid.
struct Scene {
    Image left_end = blank_picture(8, 8, 8);
    Image middle = blank_picture(8, 64, 8);
    Image right_end = blank_picture(8, 8, 8);
    Generator generator;

    Scene(std::int32_t width, std::int32_t height) {
        generator.width = width;
        generator.height = height;
        const auto w = static_cast<std::uint16_t>(width);
        const auto h = static_cast<std::uint16_t>(height);
        generator.art = blank_picture(8, w, h);
        generator.collision = blank_picture(1, w, h);
        generator.display = blank_picture(1, w, h);
        generator.cells = blank_picture(8, static_cast<std::uint16_t>(w / 8), static_cast<std::uint16_t>(h / 8));
        fill(left_end, 0, 0, 8, 8, 5);
        fill(middle, 0, 0, 64, 8, 6);
        fill(right_end, 0, 0, 8, 8, 7);
        generator.bridge_left = &left_end;
        generator.bridge = &middle;
        generator.bridge_right = &right_end;
    }

    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
    Scene(Scene&&) = delete;
    Scene& operator=(Scene&&) = delete;
    ~Scene() = default;

    [[nodiscard]] std::uint8_t cell(std::int32_t column, std::int32_t row) const {
        return generator.cells.pixel(column, row);
    }
};

// Solid cell pillars: columns [0, 11) and [60, 80), rows 10 down, on an
// 80 x 25 grid; the art the same, so classifying keeps them.
void pillars(Scene& scene) {
    fill(scene.generator.art, 0, 80, 88, 200, 1);
    fill(scene.generator.art, 480, 80, 640, 200, 1);
    classify_cells(scene.generator, 0, 0, 80, 25);
}

LevelObject object(std::int32_t width, std::int32_t height, ObjectAnchor anchor, std::uint8_t ink = 9) {
    LevelObject made;
    made.name = "thing";
    made.info.weight = 1;
    made.info.anchor = anchor;
    made.picture = blank_picture(8, static_cast<std::uint16_t>(width), static_cast<std::uint16_t>(height));
    std::ranges::fill(made.picture.pixels, ink);
    made.cells = wh::assets::build_object_cells(made.picture, anchor);
    return made;
}

}  // namespace

TEST_CASE("pieces are blitted behind the art and over the masks", "[landgen]") {
    Image destination = blank_picture(8, 4, 1);
    set_pixel(destination, 1, 0, 3);
    Image source = blank_picture(8, 3, 1);
    fill(source, 0, 0, 3, 1, 8);
    set_pixel(source, 2, 0, 0);
    blit(destination, 0, 0, source, Blit::BEHIND);
    CHECK(destination.pixel(0, 0) == 8);
    CHECK(destination.pixel(1, 0) == 3);
    CHECK(destination.pixel(2, 0) == 0);
    blit(destination, -1, 0, source, Blit::OVER);
    CHECK(destination.pixel(0, 0) == 8);
    CHECK(destination.pixel(1, 0) == 0 + 3);
    blit(destination, 1, 0, source, Blit::OVER);
    CHECK(destination.pixel(1, 0) == 8);
}

TEST_CASE("a bridge needs a ledge at each end, clear air, an arch and 4 pieces", "[landgen]") {
    Scene scene(640, 200);
    pillars(scene);
    const Generator& generator = scene.generator;
    std::int32_t pieces = 0;
    CHECK(block_clear(generator, 20, 8));
    CHECK_FALSE(block_clear(generator, 5, 8));
    // A ledge needs rows 3, 4 and 5 under the row solid.
    CHECK_FALSE(bridge_fits(generator, 10, 2, pieces));   // rows 5..7: empty
    CHECK_FALSE(bridge_fits(generator, 10, 6, pieces));   // rows 9..11: 9 empty
    CHECK_FALSE(bridge_fits(generator, 10, 21, pieces));  // rows 24..26: 25 off the grid
    CHECK_FALSE(bridge_fits(generator, 10, 20, pieces));  // rows 23..25: 25 off the grid
    // From column 10 at row 8: pieces until column 10 + 8n + 15 is in the
    // right pillar.
    CHECK(bridge_fits(generator, 10, 8, pieces));
    CHECK(pieces == 5);
    CHECK(span_clear(generator, 10, 8, pieces));
    // From column 2 the first block is still in the pillar.
    CHECK_FALSE(bridge_fits(generator, 2, 8, pieces));

    // A short gap: the far ledge after 2 pieces is too close.
    Scene narrow(640, 200);
    fill(narrow.generator.art, 0, 80, 88, 200, 1);
    fill(narrow.generator.art, 240, 80, 640, 200, 1);
    classify_cells(narrow.generator, 0, 0, 80, 25);
    CHECK_FALSE(bridge_fits(narrow.generator, 10, 8, pieces));
    CHECK(pieces == 1);

    // No far ledge: the walk runs off the map.
    Scene cliff(640, 200);
    fill(cliff.generator.art, 0, 80, 88, 200, 1);
    classify_cells(cliff.generator, 0, 0, 80, 25);
    CHECK_FALSE(bridge_fits(cliff.generator, 10, 8, pieces));

    // A ledge on a grid wider than the map: refused at the map's edge.
    Scene wide(640, 200);
    wide.generator.width = 80;
    pillars(wide);
    CHECK_FALSE(bridge_fits(wide.generator, 70, 8, pieces));

    // Something under the arch.
    Scene blocked(640, 200);
    pillars(blocked);
    set_pixel(blocked.generator.cells, 38, 12, SOLID_CELL);
    CHECK_FALSE(span_clear(blocked.generator, 10, 8, 5));
}

TEST_CASE("a bridge is pasted end, middles, end and its cells reserved", "[landgen]") {
    Scene scene(640, 200);
    pillars(scene);
    set_pixel(scene.generator.art, 82, 66, 2);
    paste_bridge(scene.generator, 10, 8, 5);
    const Generator& generator = scene.generator;
    CHECK(generator.art.pixel(80, 64) == 5);
    CHECK(generator.art.pixel(80 + 64, 64) == 6);
    CHECK(generator.art.pixel(80 + 6 * 64, 64) == 7);
    CHECK(generator.art.pixel(82, 66) == 2);  // behind what the art has
    CHECK(generator.collision.pixel(150, 64) == 1);
    CHECK(generator.display.pixel(150, 64) == 0);
    CHECK(scene.cell(10, 8) == RESERVED_CELL);
    CHECK(scene.cell(10 + 5 * 8 + 15, 13) == RESERVED_CELL);
    CHECK(scene.cell(10 + 5 * 8 + 16, 13) == SOLID_CELL);

    Scene none(640, 200);
    paste_bridge(none.generator, 0, 0, -1);
    CHECK(none.generator.art.pixel(64, 0) == 7);
}

TEST_CASE("bridges are tried left, then right, from random cells", "[landgen]") {
    Scene walk(640, 200);
    pillars(walk);
    CHECK(try_bridge(walk.generator, 30, 8, -1));
    CHECK(walk.cell(10, 8) == RESERVED_CELL);
    Scene right(640, 200);
    pillars(right);
    CHECK(try_bridge(right.generator, 0, 8, 1));
    CHECK_FALSE(try_bridge(right.generator, 30, 2, 1));

    Scene scene(640, 200);
    pillars(scene);
    place_bridges(scene.generator, 0);
    CHECK(scene.cell(10, 8) == 0);
    scene.generator.random = 7;
    place_bridges(scene.generator, 6);
    bool reserved = false;

    for (std::int32_t row = 0; row < 25; ++row) {
        reserved = reserved || scene.cell(10, row) == RESERVED_CELL;
    }

    CHECK(reserved);
}

TEST_CASE("an object fits where its grid allows and no other object or reservation is", "[landgen]") {
    Scene scene(256, 128);
    LevelObject thing = object(16, 16, ObjectAnchor::BOTTOM);
    thing.cells.fit.assign(4, wh::assets::FitCell::ANY);
    CHECK(object_fits(scene.generator, thing, 2, 2));
    set_pixel(scene.generator.cells, 3, 3, RESERVED_CELL);
    CHECK_FALSE(object_fits(scene.generator, thing, 2, 2));
    set_pixel(scene.generator.cells, 3, 3, 0x80);
    CHECK_FALSE(object_fits(scene.generator, thing, 2, 2));
    // A bottom-anchored object's last row must rest on solid cells.
    LevelObject resting = thing;
    resting.cells.fit = {wh::assets::FitCell::MUST_BE_EMPTY, wh::assets::FitCell::ANY,
                         wh::assets::FitCell::MUST_BE_SOLID, wh::assets::FitCell::MUST_BE_SOLID};
    CHECK_FALSE(object_fits(scene.generator, resting, 5, 5));
    set_pixel(scene.generator.cells, 5, 6, SOLID_CELL);
    set_pixel(scene.generator.cells, 6, 6, SOLID_CELL);
    CHECK(object_fits(scene.generator, resting, 5, 5));
    set_pixel(scene.generator.cells, 5, 5, SOLID_CELL);
    CHECK_FALSE(object_fits(scene.generator, resting, 5, 5));
}

TEST_CASE("a pasted object draws, stamps its masks and marks its cells", "[landgen]") {
    Scene scene(256, 128);
    fill(scene.generator.art, 16, 16, 20, 20, 2);
    LevelObject behind = object(12, 12, ObjectAnchor::BOTTOM);
    behind.info.drawing = ObjectDrawing::BEHIND_TERRAIN;
    behind.info.stamps_collision_mask = true;
    paste_object(scene.generator, behind, 2, 2);
    CHECK(scene.generator.art.pixel(16, 16) == 2);
    CHECK(scene.generator.art.pixel(20, 20) == 9);
    CHECK(scene.generator.collision.pixel(20, 20) == 1);
    CHECK(scene.generator.display.pixel(20, 20) == 0);
    CHECK(scene.cell(2, 2) == SOLID_CELL);
    CHECK(scene.cell(3, 3) == (static_cast<std::uint8_t>(Cell::PARTIAL) | 0x80));

    LevelObject over = object(8, 8, ObjectAnchor::TOP, 4);
    over.info.drawing = ObjectDrawing::OVER_TERRAIN;
    over.info.stamps_second_mask = true;
    over.info.reserves_cells = true;
    paste_object(scene.generator, over, 2, 2);
    CHECK(scene.generator.art.pixel(16, 16) == 4);
    CHECK(scene.generator.display.pixel(16, 16) == 1);
    CHECK(scene.cell(2, 2) == RESERVED_CELL);
}

TEST_CASE("an object slides toward a direction until it fits or leaves the map", "[landgen]") {
    const LevelObject thing = object(16, 16, ObjectAnchor::BOTTOM);
    LevelObject on_ground = thing;
    on_ground.cells.fit = {wh::assets::FitCell::ANY, wh::assets::FitCell::ANY, wh::assets::FitCell::MUST_BE_SOLID,
                           wh::assets::FitCell::MUST_BE_SOLID};
    const auto scene_with_ground = [](Scene& scene) { fill(scene.generator.cells, 0, 10, 32, 16, SOLID_CELL); };

    for (const auto& [direction, column, row] :
         {std::tuple{ObjectAnchor::BOTTOM, 4, 1}, std::tuple{ObjectAnchor::TOP, 4, 14},
          std::tuple{ObjectAnchor::LEFT, 9, 9}, std::tuple{ObjectAnchor::RIGHT, 0, 9}}) {
        Scene scene(256, 128);
        scene_with_ground(scene);
        set_pixel(scene.generator.cells, 2, 10, RESERVED_CELL);
        set_pixel(scene.generator.cells, 1, 10, RESERVED_CELL);
        CHECK(slide_and_place(scene.generator, on_ground, column, row, direction));
    }

    Scene scene(256, 128);
    CHECK_FALSE(slide_and_place(scene.generator, thing, -1, 2, ObjectAnchor::LEFT));
    CHECK_FALSE(slide_and_place(scene.generator, on_ground, 3, 2, ObjectAnchor::LEFT));
    CHECK_FALSE(slide_and_place(scene.generator, on_ground, 3, 2, ObjectAnchor::TOP));
    CHECK_FALSE(slide_and_place(scene.generator, on_ground, 3, 2, ObjectAnchor::RIGHT));
    CHECK_FALSE(slide_and_place(scene.generator, on_ground, 3, 2, ObjectAnchor::BOTTOM));
}

TEST_CASE("objects are picked by weight and placed by random tries", "[landgen]") {
    Scene scene(256, 128);
    fill(scene.generator.art, 0, 96, 256, 128, 1);
    classify_cells(scene.generator, 0, 0, 32, 16);
    place_objects(scene.generator, 3);  // no objects: nothing
    std::vector<LevelObject> objects{object(16, 16, ObjectAnchor::BOTTOM), object(8, 8, ObjectAnchor::LEFT)};
    objects[1].cells.fit.assign(1, wh::assets::FitCell::ANY);
    // With no weight the first is never picked; the second fits anywhere.
    objects[0].info.weight = 0;
    scene.generator.objects = objects;
    // Columns 0..25 reserved: an object tried there slides left off the map,
    // then right to column 26.
    fill(scene.generator.cells, 0, 0, 26, 16, RESERVED_CELL);
    place_objects(scene.generator, 0);
    CHECK(scene.generator.random == 0);
    scene.generator.random = 99;
    place_objects(scene.generator, 12);
    std::int32_t drawn = 0;

    for (std::int32_t y = 0; y < 96; ++y) {
        for (std::int32_t x = 0; x < 256; ++x) {
            drawn += scene.generator.art.pixel(x, y) == 9 ? 1 : 0;
        }
    }

    CHECK(drawn > 0);
}
