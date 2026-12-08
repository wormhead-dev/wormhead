// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's records as text: one tab-separated line each, for diffing two
// frames' queues.
#include <wh/renderer/frame/indexed_frame.hh>
#include <wh/renderer/list/record_text.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::queue_hashes;
using wh::renderer::QueueHashes;
using wh::renderer::Record;
using wh::renderer::record_text;
using wh::renderer::records_text;
using wh::renderer::SortKey;

TEST_CASE("each kind of record reads as its type, key and fields", "[record-text]") {
    using namespace wh::renderer;
    const Fixed one = Fixed::from_int(1);
    const Fixed two = Fixed::from_int(2);
    CHECK(record_text(FillArea{.key = SortKey{0x10},
                               .colour = 3,
                               .left = one,
                               .top = two,
                               .right = one,
                               .bottom = two,
                               .depth = Fixed::from_raw(-1)}) ==
          "0\t00000010\tcolour=3 left=00010000 top=00020000 right=00010000 bottom=00020000 depth=ffffffff");
    CHECK(record_text(ScreenImage{.key = SortKey{0},
                                  .x = one,
                                  .y = two,
                                  .image = ImageId{7},
                                  .source_top = 1,
                                  .source_right = 2,
                                  .source_bottom = 3,
                                  .blit_flags = 4}) ==
          "1\t00000000\tx=00010000 y=00020000 image=00000007 source=1,2,3 flags=00000004");
    CHECK(record_text(WorldImage{.key = SortKey{0x20},
                                 .x = one,
                                 .y = two,
                                 .image = ImageId{8},
                                 .source_right = 5,
                                 .source_bottom = 6,
                                 .blit_flags = 0}) ==
          "2\t00000020\tx=00010000 y=00020000 image=00000008 source=5,6 flags=00000000");
    CHECK(record_text(ScreenSprite{.key = SortKey{-2}, .x = one, .y = two, .sprite = 0x252, .phase = 1}) ==
          "4\tfffffffe\tx=00010000 y=00020000 sprite=00000252 phase=00000001");
    CHECK(record_text(WorldSprite{.key = SortKey{0x80000}, .x = one, .y = two, .sprite = 0x40054, .phase = 0}) ==
          "5\t00080000\tx=00010000 y=00020000 sprite=00040054 phase=00000000");
    CHECK(record_text(LayerSprite{.key = SortKey{0x1A0013},
                                  .projection = 4,
                                  .x = one,
                                  .y = two,
                                  .override_depth = one,
                                  .sprite = 0x26D,
                                  .phase = 2}) ==
          "6\t001a0013\tx=00010000 y=00020000 sprite=0000026d phase=00000002 projection=4 depth=00010000");
    CHECK(record_text(Polyline{.colour = 9, .vertices = {{.x = one, .y = two, .depth = one}}}) ==
          "8\t000e0000\tcolour=9 vertices=1 00010000,00020000,00010000");
    CHECK(record_text(TwoColourPolyline{.colour_a = 1, .colour_b = 2, .vertices = {}}) ==
          "9\t000e0000\tcolours=1,2 vertices=0");
    CHECK(record_text(OutlinedDot{.key = SortKey{1}, .fill_colour = 4, .outline_colour = 5, .x = one, .y = two}) ==
          "b\t00000001\tx=00010000 y=00020000 fill=4 outline=5");
    CHECK(record_text(TiledBackground{.depth = one, .image = ImageId{3}, .screen_anchored = true}) ==
          "d\t001b0000\tdepth=00010000 image=00000003 anchored=1");
    CHECK(record_text(TiledBackground{.depth = one, .image = ImageId{3}, .screen_anchored = false})
              .ends_with("anchored=0"));
    CHECK(record_text(Landscape{.x = one, .y = two, .max_height = 700}) ==
          "e\t00180000\tx=00010000 y=00020000 height=700");
}

TEST_CASE("a queue's records read one a line, numbered in order", "[record-text]") {
    const std::vector<Record> records{wh::renderer::Landscape{.max_height = 1},
                                      wh::renderer::WorldSprite{.key = SortKey{5}}};
    CHECK(records_text(records) ==
          "0\te\t00180000\tx=00000000 y=00000000 height=1\n"
          "1\t5\t00000005\tx=00000000 y=00000000 sprite=00000000 phase=00000000\n");
    CHECK(records_text({}).empty());
}

namespace {

// A LaneHash of `words`.
std::uint64_t mixed(std::initializer_list<std::uint32_t> words) {
    wh::renderer::LaneHash hash;

    for (const std::uint32_t word : words) {
        hash.add(word);
    }

    return hash.value();
}

}  // namespace

TEST_CASE("a queue hashes its world and what is read over it apart, pictures' numbers left out", "[record-text]") {
    using namespace wh::renderer;
    const QueueHashes none = queue_hashes({});
    CHECK(none == QueueHashes{.world = mixed({}), .ui = mixed({})});
    // Each part hashes its records' types, keys and fields, in order.
    const Record land = Landscape{.max_height = 1};
    const Record sky = TiledBackground{.image = ImageId{7}};
    const Record tag = WorldImage{.image = ImageId{9}};
    const std::vector<Record> frame{land, tag, sky};
    CHECK(queue_hashes(frame) == QueueHashes{.world = mixed({0xE, 0x180000, 0, 0, 1, 0xD, 0x1B0000, 0, 0}),
                                             .ui = mixed({2, 0, 0, 0, 0, 0, 0})});
    // Another picture's number changes neither part.
    const std::vector<Record> renumbered{land, WorldImage{.image = ImageId{0x1234}},
                                         TiledBackground{.image = ImageId{0x5678}}};
    CHECK(queue_hashes(renumbered) == queue_hashes(frame));
    // A name tag that moves changes only what is read over the world; the
    // world's records in another order change only the world.
    const std::vector<Record> tag_moved{land, WorldImage{.x = Fixed::from_int(1)}, sky};
    CHECK(queue_hashes(tag_moved).world == queue_hashes(frame).world);
    CHECK(queue_hashes(tag_moved).ui != queue_hashes(frame).ui);
    const std::vector<Record> reordered{sky, tag, land};
    CHECK(queue_hashes(reordered).world != queue_hashes(frame).world);
    CHECK(queue_hashes(reordered).ui == queue_hashes(frame).ui);
}

TEST_CASE("every field a record's line shows counts in its queue hash, its picture's number not", "[record-text]") {
    using namespace wh::renderer;
    const Fixed one = Fixed::from_int(1);
    const PolylineVertex corner{.x = one};
    // Each kind beside the same with one field changed, and with its picture
    // renumbered where it has one.
    const std::vector<std::pair<Record, Record>> changed{
        {FillArea{}, FillArea{.depth = one}},
        {ScreenImage{}, ScreenImage{.blit_flags = 1}},
        {WorldImage{}, WorldImage{.source_bottom = 1}},
        {ScreenSprite{}, ScreenSprite{.phase = 1}},
        {WorldSprite{}, WorldSprite{.sprite = 1}},
        {LayerSprite{}, LayerSprite{.override_depth = one}},
        {Polyline{.vertices = {corner}}, Polyline{.vertices = {corner, corner}}},
        {TwoColourPolyline{.vertices = {corner}}, TwoColourPolyline{.vertices = {PolylineVertex{.depth = one}}}},
        {OutlinedDot{}, OutlinedDot{.outline_colour = 1}},
        {TiledBackground{}, TiledBackground{.screen_anchored = true}},
        {Landscape{}, Landscape{.y = one}},
    };

    for (const auto& [record, other] : changed) {
        CHECK(queue_hashes(std::vector{record}) != queue_hashes(std::vector{other}));
    }

    CHECK(queue_hashes(std::vector<Record>{ScreenImage{}}) ==
          queue_hashes(std::vector<Record>{ScreenImage{.image = ImageId{4}}}));
}
