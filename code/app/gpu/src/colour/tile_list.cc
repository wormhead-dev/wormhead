// SPDX-License-Identifier: GPL-3.0-or-later
#include <colour/tile_list.hh>

#include <packing.hh>

#include <algorithm>
#include <utility>

namespace wh::gpu {

namespace {

constexpr std::size_t WORDS_A_TILE = 4;

// The tiles that hold the pixels `low` to `high` of a `side` pixels long
// direction cut into `tiles` tiles of `tile` pixels: first and last, or a
// first past its last when the pixels lie outside.
std::pair<std::int32_t, std::int32_t> tile_range(std::int64_t low, std::int64_t high, std::int32_t side,
                                                 std::int32_t tile, std::int32_t tiles) {
    if (high < 0 || low >= side) {
        return {1, 0};
    }

    const auto clamp_tile = [tile, tiles](std::int64_t pixel) {
        return static_cast<std::int32_t>(std::clamp<std::int64_t>(floor_div(pixel, tile), 0, tiles - 1));
    };
    return {clamp_tile(low), clamp_tile(high)};
}

}  // namespace

TileList::TileList(std::int32_t width, std::int32_t height, std::int32_t tile)
    : width_(width)
    , height_(height)
    , tile_(tile)
    , tiles_x_((width + tile - 1) / tile)
    , tiles_y_((height + tile - 1) / tile)
    , counts_(static_cast<std::size_t>(tiles_x_) * static_cast<std::size_t>(tiles_y_), 0) {}

void TileList::add(const PixelReach& reach) {
    const auto [first_x, last_x] = tile_range(reach.left, reach.right, width_, tile_, tiles_x_);
    const auto [first_y, last_y] = tile_range(reach.top, reach.bottom, height_, tile_, tiles_y_);
    spans_.push_back({.first_x = first_x, .last_x = last_x, .first_y = first_y, .last_y = last_y});
    for (std::int32_t tile_y = first_y; tile_y <= last_y; ++tile_y) {
        for (std::int32_t tile_x = first_x; tile_x <= last_x; ++tile_x) {
            ++counts_.at(tile_at(tile_x, tile_y));
        }
    }
}

void TileList::add_unlisted() { spans_.emplace_back(); }

std::size_t TileList::assemble(std::span<const std::uint32_t> records, std::vector<std::uint32_t>& words) const {
    const std::size_t tile_count = counts_.size();
    std::vector<std::uint32_t> starts(tile_count, 0);
    std::uint32_t total_entries = 0;
    for (std::size_t tile = 0; tile < tile_count; ++tile) {
        starts.at(tile) = total_entries;
        total_entries += counts_.at(tile);
    }

    std::vector<std::uint32_t> cursor = starts;
    std::vector<std::uint32_t> entries(total_entries);
    for (std::size_t index = 0; index < spans_.size(); ++index) {
        const Span& span = spans_.at(index);
        for (std::int32_t tile_y = span.first_y; tile_y <= span.last_y; ++tile_y) {
            for (std::int32_t tile_x = span.first_x; tile_x <= span.last_x; ++tile_x) {
                entries.at(cursor.at(tile_at(tile_x, tile_y))++) = static_cast<std::uint32_t>(index);
            }
        }
    }

    const std::size_t header_words = tile_count * WORDS_A_TILE;
    const std::size_t records_word_offset = ((header_words + entries.size() + 3) / 4) * 4;
    words.assign(records_word_offset + records.size(), 0);
    for (std::size_t tile = 0; tile < tile_count; ++tile) {
        words.at(tile * WORDS_A_TILE) = starts.at(tile);
        words.at(tile * WORDS_A_TILE + 1) = counts_.at(tile);
    }

    std::copy(entries.begin(), entries.end(), words.begin() + static_cast<std::ptrdiff_t>(header_words));
    std::copy(records.begin(), records.end(), words.begin() + static_cast<std::ptrdiff_t>(records_word_offset));
    return records_word_offset;
}

std::size_t TileList::tile_at(std::int32_t tile_x, std::int32_t tile_y) const {
    return static_cast<std::size_t>(tile_y) * static_cast<std::size_t>(tiles_x_) + static_cast<std::size_t>(tile_x);
}

}  // namespace wh::gpu
