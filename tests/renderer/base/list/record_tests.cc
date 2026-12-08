// SPDX-License-Identifier: GPL-3.0-or-later
// The records' WA.exe type numbers, the keys their pushers write, and the
// bytes each reserves in the queue's pool.
#include <wh/renderer/list/record.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::renderer::Record;
using wh::renderer::RecordType;
using wh::renderer::SortKey;

namespace {

constexpr SortKey KEY{0x123};

std::vector<wh::renderer::PolylineVertex> vertices(std::size_t count) {
    return std::vector<wh::renderer::PolylineVertex>(count);
}

}  // namespace

TEST_CASE("each record has WA.exe's type number and pool size", "[record]") {
    struct Expected {
        Record record;
        RecordType type;
        std::int64_t size;
    };

    const std::vector<Expected> table{
        {wh::renderer::FillArea{.key = KEY}, RecordType::FILL_AREA, 32},
        {wh::renderer::ScreenImage{.key = KEY}, RecordType::SCREEN_IMAGE, 40},
        {wh::renderer::WorldImage{.key = KEY}, RecordType::WORLD_IMAGE, 52},
        {wh::renderer::ScreenSprite{.key = KEY}, RecordType::SCREEN_SPRITE, 24},
        {wh::renderer::WorldSprite{.key = KEY}, RecordType::WORLD_SPRITE, 24},
        {wh::renderer::LayerSprite{.key = KEY}, RecordType::LAYER_SPRITE, 36},
        {wh::renderer::Polyline{.vertices = vertices(3)}, RecordType::POLYLINE, 28 + 36},
        {wh::renderer::TwoColourPolyline{.vertices = vertices(2)}, RecordType::TWO_COLOUR_POLYLINE, 32 + 24},
        {wh::renderer::OutlinedDot{.key = KEY}, RecordType::OUTLINED_DOT, 28},
        {wh::renderer::TiledBackground{}, RecordType::TILED_BACKGROUND, 24},
        {wh::renderer::Landscape{}, RecordType::LANDSCAPE, 36},
    };

    for (const Expected& expected : table) {
        CHECK(wh::renderer::record_type(expected.record) == expected.type);
        CHECK(wh::renderer::record_size(expected.record) == expected.size);
    }
}

TEST_CASE("records take the caller's key, or their pusher's constant", "[record]") {
    CHECK(wh::renderer::sort_key(wh::renderer::FillArea{.key = KEY}) == KEY);
    CHECK(wh::renderer::sort_key(wh::renderer::ScreenImage{.key = KEY}) == KEY);
    CHECK(wh::renderer::sort_key(wh::renderer::WorldImage{.key = KEY}) == KEY);
    CHECK(wh::renderer::sort_key(wh::renderer::ScreenSprite{.key = KEY}) == KEY);
    CHECK(wh::renderer::sort_key(wh::renderer::WorldSprite{.key = KEY}) == KEY);
    CHECK(wh::renderer::sort_key(wh::renderer::LayerSprite{.key = KEY}) == KEY);
    CHECK(wh::renderer::sort_key(wh::renderer::OutlinedDot{.key = KEY}) == KEY);
    CHECK(wh::renderer::sort_key(wh::renderer::Polyline{}) == SortKey{0xE0000});
    CHECK(wh::renderer::sort_key(wh::renderer::TwoColourPolyline{}) == SortKey{0xE0000});
    CHECK(wh::renderer::sort_key(wh::renderer::TiledBackground{}) == SortKey{0x1B0000});
    CHECK(wh::renderer::sort_key(wh::renderer::Landscape{}) == SortKey{0x180000});
}

TEST_CASE("comparing keys subtracts with wrap-around", "[record]") {
    CHECK(wh::renderer::compare_keys(SortKey{5}, SortKey{3}) == 2);
    CHECK(wh::renderer::compare_keys(SortKey{3}, SortKey{5}) == -2);
    // 0x7FFFFFFF - (-1) wraps: WA.exe orders these two the wrong way round.
    CHECK(wh::renderer::compare_keys(SortKey{0x7FFFFFFF}, SortKey{-1}) < 0);
}

TEST_CASE("a record draws the world, or what is read over it", "[record]") {
    using wh::renderer::RecordPart;

    struct Expected {
        Record record;
        RecordPart part;
    };

    const std::vector<Expected> table{
        {wh::renderer::FillArea{}, RecordPart::WORLD},    {wh::renderer::ScreenImage{}, RecordPart::UI},
        {wh::renderer::WorldImage{}, RecordPart::UI},     {wh::renderer::ScreenSprite{}, RecordPart::UI},
        {wh::renderer::WorldSprite{}, RecordPart::WORLD}, {wh::renderer::LayerSprite{}, RecordPart::WORLD},
        {wh::renderer::Polyline{}, RecordPart::UI},       {wh::renderer::TwoColourPolyline{}, RecordPart::UI},
        {wh::renderer::OutlinedDot{}, RecordPart::UI},    {wh::renderer::TiledBackground{}, RecordPart::WORLD},
        {wh::renderer::Landscape{}, RecordPart::WORLD},
    };

    for (const Expected& expected : table) {
        CHECK(wh::renderer::record_part(expected.record) == expected.part);
    }
}
