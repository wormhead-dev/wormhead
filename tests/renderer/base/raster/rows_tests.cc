// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/rows.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace renderer = wh::renderer;

namespace {

// The byte-at-a-time rule the rows must agree with.
std::vector<std::uint8_t> keyed_by_bytes(const std::vector<std::uint8_t>& source, std::vector<std::uint8_t> target) {
    for (std::size_t at = 0; at < source.size(); ++at) {
        if (source[at] != 0) {
            target[at] = source[at];
        }
    }

    return target;
}

}  // namespace

TEST_CASE("key_row lays non-zero bytes over the target eight at a time", "[raster][rows]") {
    // A clear chunk, a solid chunk, a mixed chunk, a chunk whose only zero is
    // its top byte, then a three-byte tail with a zero in it.
    const std::vector<std::uint8_t> source{0, 0, 0, 0, 0, 0, 0, 0,  //
                                           1, 2, 3, 4, 5, 6, 7, 8,  //
                                           9, 0, 9, 0, 0, 9, 9, 0,  //
                                           1, 1, 1, 1, 1, 1, 1, 0,  //
                                           4, 0, 4};
    const std::vector<std::uint8_t> under(source.size(), 0xEE);
    std::vector<std::uint8_t> target = under;
    renderer::key_row(source, target);
    CHECK(target == keyed_by_bytes(source, under));
}

TEST_CASE("key_row of a high-bit chunk keeps every byte", "[raster][rows]") {
    // 0x80 bytes would fool a borrow test that skipped the ~word mask.
    const std::vector<std::uint8_t> source(8, 0x80);
    std::vector<std::uint8_t> target(8, 1);
    renderer::key_row(source, target);
    CHECK(target == source);
}

TEST_CASE("key_row of an empty row does nothing", "[raster][rows]") {
    std::vector<std::uint8_t> target;
    renderer::key_row({}, target);
    CHECK(target.empty());
}

TEST_CASE("an image view's row is its bytes from the place on, or nothing past them", "[raster][rows]") {
    const std::vector<std::uint8_t> bytes{1, 2, 3, 4, 5};
    const renderer::ImageView view{.width = 2, .height = 3, .stride = 2, .pixels = bytes};
    const auto second = view.row(0, 1, 2);
    REQUIRE(second.has_value());
    const std::span<const std::uint8_t> bytes_read = second.value();
    CHECK(std::vector<std::uint8_t>(bytes_read.begin(), bytes_read.end()) == std::vector<std::uint8_t>{3, 4});
    CHECK(view.row(1, 0, 3).has_value());  // on into the next row's bytes
    CHECK_FALSE(view.row(0, 2, 2).has_value());
    CHECK_FALSE(view.row(-1, 0, 1).has_value());
    CHECK_FALSE(view.row(0, 0, -1).has_value());
}
