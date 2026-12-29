// SPDX-License-Identifier: GPL-3.0-or-later
// The tile lists of a storage buffer of lights or particles: which of a
// frame's records each tile of the picture reads.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace wh::gpu {

// The pixels a record reaches, edges included.
struct PixelReach {
    std::int64_t left = 0;
    std::int64_t right = 0;
    std::int64_t top = 0;
    std::int64_t bottom = 0;
};

// A picture cut into square tiles, and for each tile the list of the records
// that reach it, in the order they were added. A shader reads only the list
// of the tile its pixel is in.
class TileList {
public:
    // A `width` by `height` picture, both positive, in tiles of `tile`
    // pixels a side.
    TileList(std::int32_t width, std::int32_t height, std::int32_t tile);

    // Adds the next record to the list of every tile that holds a pixel of
    // `reach`. A reach that lies outside the picture is in no list.
    void add(const PixelReach& reach);
    // Adds the next record to no list.
    void add_unlisted();

    // The buffer in `words`: a header of four words a tile, which gives the
    // tile's first entry and its count in the lists; the lists, a record's
    // index each; then `records`, from the next word that four divides.
    // Gives the word the records start at.
    [[nodiscard]] std::size_t assemble(std::span<const std::uint32_t> records, std::vector<std::uint32_t>& words) const;

private:
    // The tiles a record is listed in, first to last across and down. No
    // tile when a first is past its last.
    struct Span {
        std::int32_t first_x = 1;
        std::int32_t last_x = 0;
        std::int32_t first_y = 1;
        std::int32_t last_y = 0;
    };

    [[nodiscard]] std::size_t tile_at(std::int32_t tile_x, std::int32_t tile_y) const;

    std::int32_t width_ = 0;
    std::int32_t height_ = 0;
    std::int32_t tile_ = 0;
    std::int32_t tiles_x_ = 0;
    std::int32_t tiles_y_ = 0;
    std::vector<Span> spans_;
    std::vector<std::uint32_t> counts_;
};

}  // namespace wh::gpu
