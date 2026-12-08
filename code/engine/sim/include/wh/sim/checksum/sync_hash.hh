// SPDX-License-Identifier: GPL-3.0-or-later
// The hashes of WA.exe's sync checksum. Each is the same step,
// hash = rol(hash, 3) + byte, over different bytes: the sync stream
// (sync_stream.hh), the stream as peers running WA.exe 3.6.22 to 3.6.25 have
// it, and the rows of a bitmap, which the landscape uses for its collision
// mask. A sync point's checksum is the stream's hash plus the landscape's.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::sim {

// The hash of a run of bytes, from 0: the stream's hash.
[[nodiscard]] std::uint32_t hash_bytes(std::span<const std::uint8_t> bytes);

// WA.exe 3.6.22 to 3.6.25 numbered the animation glyphs from 0x26C up
// differently. So that such a peer can be recognised, the animation serializer
// notes where each glyph whose old number differs lands in the stream, and
// what those peers have there.
struct LegacyGlyph {
    std::size_t offset;   // where the glyph's dword starts in the stream
    std::uint32_t value;  // the glyph's old number
};

struct SyncHashes {
    std::uint32_t current;  // the stream as written
    std::uint32_t legacy;   // the stream with the old glyph numbers
};

// Both hashes in one pass. The glyphs come in stream order, each dword
// inside the stream and after the previous one.
[[nodiscard]] SyncHashes hash_stream_with_legacy_glyphs(std::span<const std::uint8_t> stream,
                                                        std::span<const LegacyGlyph> glyphs);

// A bitmap as the checksum reads it: `rows` rows `stride` bytes apart, each
// `width` pixels of `bits_per_pixel` bits. width * bits_per_pixel fits in a
// signed 32-bit value, as it does in WA.exe.
struct BitmapView {
    std::span<const std::uint8_t> pixels;
    std::size_t width = 0;
    std::size_t rows = 0;
    std::size_t stride = 0;
    std::size_t bits_per_pixel = 0;
};

// The sum of the rows' hashes, each over the row's whole bytes: a last byte
// the row only partly fills and the padding up to the stride are left out.
[[nodiscard]] std::uint32_t hash_bitmap(const BitmapView& bitmap);

}  // namespace wh::sim
