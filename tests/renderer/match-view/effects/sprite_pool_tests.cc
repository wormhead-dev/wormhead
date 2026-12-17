// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::SpritePool: 64 sprites on a set course, moved each
// step, gone when their animation ends, drawn between steps.
#include <wh/renderer/match_view/effects/sprite_pool.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::SortKey;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::PoolSprite;
using wh::renderer::match_view::SpritePool;

namespace {

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

PoolSprite flying(std::uint32_t sprite, std::int32_t last_frame) {
    return {.key = SortKey{0x70000},
            .x = px(100),
            .y = px(50),
            .speed_x = px(2),
            .speed_y = px(-1),
            .accel_x = Fixed::from_raw(0x8000),
            .accel_y = px(1),
            .frame = 0,
            .last_frame = last_frame,
            .frame_step = 0x4000,
            .sprite = sprite};
}

std::vector<WorldSprite> drawn(const SpritePool& pool, std::int32_t between_steps) {
    wh::renderer::DrawList list;
    pool.draw(between_steps, list);
    std::vector<WorldSprite> sprites;

    for (const auto& record : list.records()) {
        sprites.push_back(std::get<WorldSprite>(record));
    }

    return sprites;
}

}  // namespace

TEST_CASE("a pool sprite moves by its speed, then its speed by its acceleration", "[effects][pool]") {
    SpritePool pool;
    REQUIRE(pool.add(flying(7, 0x10000)));
    pool.tick();
    REQUIRE(pool.sprites().size() == 1);
    const PoolSprite& moved = pool.sprites()[0];
    CHECK(moved.x == px(102));
    CHECK(moved.y == px(49));
    CHECK(moved.speed_x == Fixed::from_raw(0x28000));
    CHECK(moved.speed_y == px(0));
    CHECK(moved.frame == 0x4000);
}

TEST_CASE("a pool sprite is drawn ahead by the place between steps until its last frame", "[effects][pool]") {
    SpritePool pool;
    REQUIRE(pool.add(flying(7, 0x2000)));
    // Half a step on, the frame is 0x2000: its last, so not drawn.
    CHECK(drawn(pool, 0x8000).empty());
    // A quarter on: (100.5, 49.75), which the record keeps as whole pixels.
    const std::vector<WorldSprite> early = drawn(pool, 0x4000);
    REQUIRE(early.size() == 1);
    CHECK(early[0].key == SortKey{0x70000});
    CHECK(early[0].x == px(100));
    CHECK(early[0].y == px(49));
    CHECK(early[0].sprite == 7);
    CHECK(early[0].phase == 0x1000);
}

TEST_CASE("a spent pool sprite is replaced by the last, which is looked at again", "[effects][pool]") {
    SpritePool pool;
    REQUIRE(pool.add(flying(1, 0x4000)));   // spent after one step
    REQUIRE(pool.add(flying(2, 0x10000)));  // lives
    REQUIRE(pool.add(flying(3, 0x4000)));   // spent too
    REQUIRE(pool.add(flying(4, 0x10000)));  // moves into slot 0 and stays
    pool.tick();
    REQUIRE(pool.sprites().size() == 2);
    CHECK(pool.sprites()[0].sprite == 4);
    CHECK(pool.sprites()[1].sprite == 2);
}

TEST_CASE("the pool holds 64 sprites", "[effects][pool]") {
    SpritePool pool;

    for (std::size_t added = 0; added < SpritePool::CAPACITY; ++added) {
        REQUIRE(pool.add(flying(1, 0x10000)));
    }

    CHECK_FALSE(pool.add(flying(1, 0x10000)));
    CHECK(pool.sprites().size() == SpritePool::CAPACITY);
}

TEST_CASE("a pool sprite marked readable is drawn as a readable record, others not", "[effects][pool]") {
    SpritePool pool;
    REQUIRE(pool.add(flying(1, 0x10000)));
    PoolSprite word = flying(2, 0x10000);
    word.readable = true;
    REQUIRE(pool.add(word));
    wh::renderer::DrawList list;
    pool.draw(0, list);
    REQUIRE(list.readable().size() == 2);
    CHECK(list.readable()[0] == 0);
    CHECK(list.readable()[1] == 1);
}
