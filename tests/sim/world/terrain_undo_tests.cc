// SPDX-License-Identifier: GPL-3.0-or-later
// The instant replay's undo of the landscape (world/terrain_undo.cc): what
// each edit counts while the undo is armed, and when it is full.
#include <world/crater.hh>
#include <world/girder.hh>
#include <world/terrain_undo.hh>

#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using namespace wh::sim;

namespace {

// An armed undo over a map `width` x `height`.
MatchState armed(std::int32_t width, std::int32_t height) {
    MatchState state{};
    state.settings.logic_version = 400;
    state.setup.map_width = width;
    state.setup.map_height = height;
    state.landscape.mask = testing::empty_mask(width, height);
    testing::fill(state.landscape.mask, 0, 0, width, height);
    state.landscape.clip_right = width;
    state.landscape.clip_bottom = height;
    state.terrain_undo.armed = true;
    return state;
}

// What a rectangle inside the map counts: the header, the art's bytes, and
// twice the mask bytes from the byte of its left edge to that of its right.
std::int32_t cost(std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom) {
    const std::int32_t rows = bottom - top;
    const std::int32_t mask_row = (((right + 7) / 8) * 8 - (left / 8) * 8) / 8;
    return 24 + ((right - left) * rows) + (2 * mask_row * rows);
}

}  // namespace

TEST_CASE("an unarmed undo counts nothing", "[terrain undo]") {
    MatchState state = armed(100, 100);
    state.terrain_undo.armed = false;
    save_terrain_undo(state, 3, 2, 13, 7);
    CHECK(state.terrain_undo == TerrainUndo{});
}

TEST_CASE("a rectangle counts its header, its art and its two masks' bytes", "[terrain undo]") {
    MatchState state = armed(100, 100);
    // 10 x 5 pixels; its mask rows span bytes 0 and 1.
    save_terrain_undo(state, 3, 2, 13, 7);
    CHECK(state.terrain_undo.used == 24 + 50 + (2 * 2 * 5));
    CHECK(state.terrain_undo.used == cost(3, 2, 13, 7));
    save_terrain_undo(state, 8, 0, 16, 1);
    CHECK(state.terrain_undo.used == cost(3, 2, 13, 7) + cost(8, 0, 16, 1));
    CHECK_FALSE(state.terrain_undo.full);
}

TEST_CASE("a rectangle is clamped to the map, and an empty one counts nothing", "[terrain undo]") {
    MatchState state = armed(100, 100);
    save_terrain_undo(state, -5, -5, 200, 3);
    CHECK(state.terrain_undo.used == cost(0, 0, 100, 3));
    const std::int32_t before = state.terrain_undo.used;
    save_terrain_undo(state, 50, 50, 50, 60);
    save_terrain_undo(state, 120, 0, 130, 10);
    save_terrain_undo(state, 0, 120, 10, 130);
    save_terrain_undo(state, 10, 10, 5, 20);
    CHECK(state.terrain_undo.used == before);
}

TEST_CASE("a part that does not fit fills the undo, which then counts nothing", "[terrain undo]") {
    SECTION("the header") {
        MatchState state = armed(100, 100);
        state.terrain_undo.used = TerrainUndo::CAPACITY - 23;
        save_terrain_undo(state, 0, 0, 10, 10);
        CHECK(state.terrain_undo.full);
        CHECK(state.terrain_undo.used == TerrainUndo::CAPACITY + 1);
    }

    SECTION("the art") {
        MatchState state = armed(100, 100);
        // The header fills the buffer to the last byte, which still fits.
        state.terrain_undo.used = TerrainUndo::CAPACITY - 24;
        save_terrain_undo(state, 0, 0, 10, 10);
        CHECK(state.terrain_undo.full);
        CHECK(state.terrain_undo.used == TerrainUndo::CAPACITY + 100);
    }

    SECTION("the first mask") {
        MatchState state = armed(100, 100);
        // The header and the art fit; the first mask's 20 bytes do not.
        state.terrain_undo.used = TerrainUndo::CAPACITY - 24 - 100 - 19;
        save_terrain_undo(state, 0, 0, 10, 10);
        CHECK(state.terrain_undo.full);
        CHECK(state.terrain_undo.used == TerrainUndo::CAPACITY + 1);
    }

    SECTION("the second mask") {
        MatchState state = armed(100, 100);
        state.terrain_undo.used = TerrainUndo::CAPACITY - cost(0, 0, 10, 10) + 1;
        save_terrain_undo(state, 0, 0, 10, 10);
        CHECK(state.terrain_undo.full);
        CHECK(state.terrain_undo.used == TerrainUndo::CAPACITY + 1);
        save_terrain_undo(state, 0, 0, 10, 10);
        CHECK(state.terrain_undo.used == TerrainUndo::CAPACITY + 1);
    }

    SECTION("an exact fit") {
        MatchState state = armed(100, 100);
        state.terrain_undo.used = TerrainUndo::CAPACITY - cost(0, 0, 10, 10);
        save_terrain_undo(state, 0, 0, 10, 10);
        CHECK_FALSE(state.terrain_undo.full);
        CHECK(state.terrain_undo.used == TerrainUndo::CAPACITY);
    }
}

TEST_CASE("a crater saves its disc's buffer, 5 pixels past the disc", "[terrain undo]") {
    SECTION("a stencil") {
        MatchState state = armed(256, 256);
        // Radius 30: a disc of 31 in a buffer 2 * 36 + 1 square.
        cut_crater(state, 30, 128, 128);
        CHECK(state.terrain_undo.used == cost(92, 92, 165, 165));
    }

    SECTION("a disc of its own") {
        MatchState state = armed(1024, 1024);
        cut_crater(state, 150, 512, 512);
        CHECK(state.terrain_undo.used == cost(357, 357, 668, 668));
    }

    SECTION("an indestructible landscape") {
        MatchState state = armed(256, 256);
        state.landscape.indestructible = true;
        cut_crater(state, 30, 128, 128);
        CHECK(state.terrain_undo.used == 0);
    }
}

TEST_CASE("a cut saves its shape's rectangle, of an indestructible landscape too", "[terrain undo]") {
    for (const bool indestructible : {false, true}) {
        MatchState state = armed(100, 100);
        state.landscape.indestructible = indestructible;
        CollisionShape cut{.landscape = false, .hot_x = 5, .hot_y = 4, .mask = testing::empty_mask(10, 8)};
        state.setup.landscape_cuts[1] = cut;
        CHECK(cut_landscape_mask(state, 1, 50, 40) != indestructible);
        CHECK(state.terrain_undo.used == cost(45, 36, 55, 44));
    }
}

TEST_CASE("a landed picture saves its rectangle centred on its place", "[terrain undo]") {
    MatchState state = armed(200, 100);
    land_image(state, testing::empty_mask(72, 20), 100, 50);
    CHECK(state.terrain_undo.used == cost(64, 40, 136, 60));
}
