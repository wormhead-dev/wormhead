// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/checksum/sync_hash.hh>

#include <algorithm>
#include <bit>
#include <cassert>
#include <cstdint>
#include <limits>
#include <vector>

namespace wh::sim {

namespace {

std::uint32_t step(std::uint32_t hash, std::uint8_t byte) { return std::rotl(hash, 3) + byte; }

}  // namespace

std::uint32_t hash_bytes(std::span<const std::uint8_t> bytes) {
    return std::ranges::fold_left(bytes, std::uint32_t{0}, step);
}

// WA.exe folds both hashes side by side and takes each glyph's value, low byte
// first, in place of the four stream bytes for the legacy one. That is the
// hash of the stream with the values written in.
SyncHashes hash_stream_with_legacy_glyphs(std::span<const std::uint8_t> stream, std::span<const LegacyGlyph> glyphs) {
    std::vector<std::uint8_t> legacy(stream.begin(), stream.end());
    [[maybe_unused]] std::size_t free_from = 0;  // only the assertion reads it
    for (const LegacyGlyph& glyph : glyphs) {
        assert(glyph.offset >= free_from && glyph.offset + 4 <= legacy.size());

        for (std::size_t index = 0; index < 4; ++index) {
            legacy[glyph.offset + index] = static_cast<std::uint8_t>(glyph.value >> (8 * index));
        }

        free_from = glyph.offset + 4;
    }

    return {.current = hash_bytes(stream), .legacy = hash_bytes(legacy)};
}

std::uint32_t hash_bitmap(const BitmapView& bitmap) {
    assert(static_cast<std::uint64_t>(bitmap.width) * bitmap.bits_per_pixel <=
           static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()));
    const std::size_t row_bytes = bitmap.width * bitmap.bits_per_pixel / 8;
    assert(bitmap.rows == 0 || (bitmap.rows - 1) * bitmap.stride + row_bytes <= bitmap.pixels.size());
    std::uint32_t sum = 0;

    for (std::size_t row = 0; row < bitmap.rows; ++row) {
        sum += hash_bytes(bitmap.pixels.subspan(row * bitmap.stride, row_bytes));
    }

    return sum;
}

}  // namespace wh::sim
