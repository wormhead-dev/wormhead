// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/checksum/sync_hash.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::sim::BitmapView;
using wh::sim::hash_bitmap;
using wh::sim::hash_bytes;
using wh::sim::hash_stream_with_legacy_glyphs;
using wh::sim::LegacyGlyph;
using Bytes = std::vector<std::uint8_t>;

TEST_CASE("the stream hash rotates left by 3 and adds each byte", "[sync hash]") {
    CHECK(hash_bytes(Bytes{}) == 0u);
    CHECK(hash_bytes(Bytes{200}) == 200u);
    // rol(rol(1, 3) + 2, 3) + 3 = (8 + 2) * 8 + 3
    CHECK(hash_bytes(Bytes{1, 2, 3}) == 83u);
}

TEST_CASE("the rotation carries the top bits round to the bottom", "[sync hash]") {
    // Ten more steps turn 0xE0 by 30 bits: a shift would lose all three bits.
    CHECK(hash_bytes(Bytes{0xE0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}) == 0x38u);
}

TEST_CASE("without legacy glyphs both hashes are the stream's", "[sync hash]") {
    const Bytes stream{1, 2, 3, 4, 5, 6, 7};
    const auto hashes = hash_stream_with_legacy_glyphs(stream, {});
    CHECK(hashes.current == hash_bytes(stream));
    CHECK(hashes.legacy == hash_bytes(stream));
}

TEST_CASE("the legacy hash reads each glyph's old number in place of its dword", "[sync hash]") {
    const Bytes stream{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    // At the start, the next dword (no bytes between them) and the last dword.
    const std::vector<LegacyGlyph> glyphs{{0, 0x11223344}, {4, 0x55667788}, {12, 0x99AABBCC}};
    const Bytes patched{0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66, 0x55, 8, 9, 10, 11, 0xCC, 0xBB, 0xAA, 0x99};
    const auto hashes = hash_stream_with_legacy_glyphs(stream, glyphs);
    CHECK(hashes.current == hash_bytes(stream));
    CHECK(hashes.legacy == hash_bytes(patched));
    CHECK(hashes.current != hashes.legacy);
}

TEST_CASE("a glyph whose old number is what the stream holds changes nothing", "[sync hash]") {
    const Bytes stream{0, 0x6C, 0x02, 0, 0, 9};
    const std::vector<LegacyGlyph> glyphs{{1, 0x0000026C}};
    const auto hashes = hash_stream_with_legacy_glyphs(stream, glyphs);
    CHECK(hashes.current == hashes.legacy);
}

TEST_CASE("a bitmap with no rows hashes to 0", "[sync hash]") {
    const Bytes pixels{1, 2, 3};
    CHECK(hash_bitmap(BitmapView{.pixels = pixels, .width = 3, .rows = 0, .stride = 3, .bits_per_pixel = 8}) == 0u);
}

TEST_CASE("each row is hashed from 0 without its padding, and the rows are summed", "[sync hash]") {
    const Bytes pixels{1, 2, 3, 0xEE, 4, 5, 6, 0xEE};
    const BitmapView bitmap{.pixels = pixels, .width = 3, .rows = 2, .stride = 4, .bits_per_pixel = 8};
    CHECK(hash_bitmap(bitmap) == hash_bytes(Bytes{1, 2, 3}) + hash_bytes(Bytes{4, 5, 6}));
}

TEST_CASE("a last byte a row only partly fills is left out", "[sync hash]") {
    // 12 one-bit pixels: one whole byte per row; the second byte's pixels are not hashed.
    const Bytes pixels{0xAB, 0xCD, 0x12, 0x34};
    const BitmapView bitmap{.pixels = pixels, .width = 12, .rows = 2, .stride = 2, .bits_per_pixel = 1};
    CHECK(hash_bitmap(bitmap) == 0xABu + 0x12u);
}
