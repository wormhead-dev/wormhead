// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::read_queue_record and write_queue_record: every pusher's layout
// read back and written, and the bytes no pusher writes refused.
#include <wh/renderer/list/queue_record.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::QueueRecordError;
using wh::renderer::Record;
using wh::renderer::SortKey;
namespace renderer = wh::renderer;

namespace {

std::vector<std::uint8_t> bytes_of(const std::vector<std::int32_t>& words) {
    std::vector<std::uint8_t> bytes(words.size() * sizeof(std::int32_t));
    std::memcpy(bytes.data(), words.data(), bytes.size());
    return bytes;
}

std::expected<Record, QueueRecordError> read(const std::vector<std::int32_t>& words) {
    return renderer::read_queue_record(bytes_of(words));
}

constexpr std::int32_t px(std::int32_t value) { return value * 0x10000; }

constexpr Fixed fx(std::int32_t value) { return Fixed::from_int(value); }

}  // namespace

TEST_CASE("each pusher's record is read back", "[queue-record]") {
    CHECK(read({0, 7, 3, px(1), px(2), px(3), px(4), px(5)}) ==
          Record{renderer::FillArea{SortKey{7}, 3, fx(1), fx(2), fx(3), fx(4), fx(5)}});
    CHECK(read({1, 7, px(1), px(2), 0x1234, 0, 5, 6, 7, 0x100000}) ==
          Record{renderer::ScreenImage{SortKey{7}, fx(1), fx(2), ImageId{0x1234}, 5, 6, 7, 0x100000}});
    CHECK(read({2, 7, 0, px(1), px(2), 0, 99, 0x1234, 0, 0, 6, 7, 0x200000}) ==
          Record{renderer::WorldImage{SortKey{7}, fx(1), fx(2), ImageId{0x1234}, 6, 7, 0x200000}});
    CHECK(read({4, 7, px(1), px(2), 0x40005, 0x8000}) ==
          Record{renderer::ScreenSprite{SortKey{7}, fx(1), fx(2), 0x40005, 0x8000}});
    CHECK(read({5, 7, px(1), px(2), 0x40005, -3}) ==
          Record{renderer::WorldSprite{SortKey{7}, fx(1), fx(2), 0x40005, -3}});
    CHECK(read({6, 7, 5, px(1), px(2), 0, px(9), 620, 0x10000}) ==
          Record{renderer::LayerSprite{SortKey{7}, 5, fx(1), fx(2), fx(9), 620, 0x10000}});
    CHECK(read({8, 0xE0000, 2, 4, 1, 2, 3, 4, 5, 6}) ==
          Record{renderer::Polyline{4,
                                    {{Fixed::from_raw(1), Fixed::from_raw(2), Fixed::from_raw(3)},
                                     {Fixed::from_raw(4), Fixed::from_raw(5), Fixed::from_raw(6)}}}});
    CHECK(read({9, 0xE0000, 1, 4, 5, 1, 2, 3}) ==
          Record{renderer::TwoColourPolyline{4, 5, {{Fixed::from_raw(1), Fixed::from_raw(2), Fixed::from_raw(3)}}}});
    CHECK(read({0xB, 7, 3, 4, 0x18001, 0x28002, 0}) ==
          Record{renderer::OutlinedDot{SortKey{7}, 3, 4, Fixed::from_raw(0x18001), Fixed::from_raw(0x28002)}});
    // Type 0xD keeps one byte at +20; the rest of that word is whatever was there.
    CHECK(read({0xD, 0x1B0000, -0x1000000, 0x12345, 0x1234, 0x7F7F7F01}) ==
          Record{renderer::TiledBackground{Fixed::from_raw(0x12345), ImageId{0x1234}, true}});
    CHECK(read({0xD, 0x1B0000, -0x1000000, 0x12345, 0x1234, 0x7F7F7F00}) ==
          Record{renderer::TiledBackground{Fixed::from_raw(0x12345), ImageId{0x1234}, false}});
    CHECK(read({0xE, 0x180000, 0, px(1), px(2), 0, 99, 600, 1}) == Record{renderer::Landscape{fx(1), fx(2), 600}});
}

TEST_CASE("records end where the pusher's bytes end, the pool may run on", "[queue-record]") {
    std::vector<std::uint8_t> pool = bytes_of({5, 7, px(1), px(2), 0x40005, 0});
    pool.resize(pool.size() + 100, 0xCD);
    CHECK(renderer::read_queue_record(pool).has_value());

    CHECK(renderer::read_queue_record({}) == std::unexpected(QueueRecordError::TRUNCATED));
    CHECK(renderer::read_queue_record(std::vector<std::uint8_t>{5, 0, 0}) ==
          std::unexpected(QueueRecordError::TRUNCATED));
    CHECK(read({5, 7, px(1), px(2), 0x40005}) == std::unexpected(QueueRecordError::TRUNCATED));
    // Two vertices promised, one there.
    CHECK(read({8, 0xE0000, 2, 4, 1, 2, 3}) == std::unexpected(QueueRecordError::TRUNCATED));
}

TEST_CASE("bytes no pusher writes are refused", "[queue-record]") {
    for (const std::int32_t type : {3, 7, 0xA, 0xC, 0xF, -1}) {
        CHECK(read({type, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}) == std::unexpected(QueueRecordError::UNKNOWN_TYPE));
    }

    // A fraction in a rounded field, or something else in a constant one.
    const std::vector<std::vector<std::int32_t>> refused{
        {0, 7, 3, px(1), px(2), px(3), px(4), px(5) + 1},
        {1, 7, px(1), px(2), 0x1234, 1, 5, 6, 7, 0},
        {2, 7, 1, px(1), px(2), 0, 0, 0x1234, 0, 0, 6, 7, 0},
        {2, 7, 0, px(1), px(2), 0, 0, 0x1234, 0, 3, 6, 7, 0},
        {4, 7, px(1) + 1, px(2), 0, 0},
        {6, 7, 5, px(1), px(2), 0, px(9) + 1, 620, 0},
        {8, 0xE0001, 0, 4},
        {9, 7, 0, 4, 5},
        {0xB, 7, 3, 4, 0, 0, 1},
        {0xD, 0x1B0000, 0, 0, 0, 0},
        {0xE, 0x180000, 0, px(1), px(2), 0, 0, 600, 2},
        // A negative vertex count.
        {8, 0xE0000, -1, 4},
    };

    for (const auto& words : refused) {
        CAPTURE(words[0]);
        CHECK(read(words) == std::unexpected(QueueRecordError::NOT_AS_PUSHED));
    }
}

TEST_CASE("each record is written as its pusher writes it, the words it leaves 0", "[queue-record]") {
    const auto written = [](const Record& record) { return renderer::write_queue_record(record); };
    CHECK(written(renderer::FillArea{SortKey{7}, 3, fx(1), fx(2), fx(3), fx(4), fx(5)}) ==
          bytes_of({0, 7, 3, px(1), px(2), px(3), px(4), px(5)}));
    CHECK(written(renderer::ScreenImage{SortKey{7}, fx(1), fx(2), ImageId{0x1234}, 5, 6, 7, 0x100000}) ==
          bytes_of({1, 7, px(1), px(2), 0x1234, 0, 5, 6, 7, 0x100000}));
    CHECK(written(renderer::WorldImage{SortKey{7}, fx(1), fx(2), ImageId{0x1234}, 6, 7, 0x200000}) ==
          bytes_of({2, 7, 0, px(1), px(2), 0, 0, 0x1234, 0, 0, 6, 7, 0x200000}));
    CHECK(written(renderer::ScreenSprite{SortKey{7}, fx(1), fx(2), 0x40005, 0x8000}) ==
          bytes_of({4, 7, px(1), px(2), 0x40005, 0x8000}));
    CHECK(written(renderer::WorldSprite{SortKey{7}, fx(1), fx(2), 0x40005, -3}) ==
          bytes_of({5, 7, px(1), px(2), 0x40005, -3}));
    CHECK(written(renderer::LayerSprite{SortKey{7}, 5, fx(1), fx(2), fx(9), 620, 0x10000}) ==
          bytes_of({6, 7, 5, px(1), px(2), 0, px(9), 620, 0x10000}));
    // The polylines' pushers reserve three words more than they write.
    CHECK(written(renderer::Polyline{4,
                                     {{Fixed::from_raw(1), Fixed::from_raw(2), Fixed::from_raw(3)},
                                      {Fixed::from_raw(4), Fixed::from_raw(5), Fixed::from_raw(6)}}}) ==
          bytes_of({8, 0xE0000, 2, 4, 1, 2, 3, 4, 5, 6, 0, 0, 0}));
    CHECK(written(renderer::TwoColourPolyline{4, 5, {{Fixed::from_raw(1), Fixed::from_raw(2), Fixed::from_raw(3)}}}) ==
          bytes_of({9, 0xE0000, 1, 4, 5, 1, 2, 3, 0, 0, 0}));
    CHECK(written(renderer::OutlinedDot{SortKey{7}, 3, 4, Fixed::from_raw(0x18001), Fixed::from_raw(0x28002)}) ==
          bytes_of({0xB, 7, 3, 4, 0x18001, 0x28002, 0}));
    CHECK(written(renderer::TiledBackground{Fixed::from_raw(0x12345), ImageId{0x1234}, true}) ==
          bytes_of({0xD, 0x1B0000, -0x1000000, 0x12345, 0x1234, 1}));
    CHECK(written(renderer::TiledBackground{Fixed::from_raw(0x12345), ImageId{0x1234}, false}) ==
          bytes_of({0xD, 0x1B0000, -0x1000000, 0x12345, 0x1234, 0}));
    CHECK(written(renderer::Landscape{fx(1), fx(2), 600}) == bytes_of({0xE, 0x180000, 0, px(1), px(2), 0, 0, 600, 1}));
}
