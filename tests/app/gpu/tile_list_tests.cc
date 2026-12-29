// SPDX-License-Identifier: GPL-3.0-or-later
// The tile lists the storage buffers of lights and particles start with:
// which tiles list a record, in what order, and where the records follow.
#include <colour/tile_list.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using wh::gpu::TileList;

namespace {

// A picture of three tiles by two, whose headers take four words a tile.
constexpr std::int32_t WIDTH = 40;
constexpr std::int32_t HEIGHT = 20;
constexpr std::int32_t TILE = 16;
constexpr std::size_t TILES = 6;
constexpr std::size_t HEADER_WORDS = 24;

// A tile's header: its first entry in the lists and how many it has.
struct Header {
    std::uint32_t first = 0;
    std::uint32_t count = 0;

    friend bool operator==(const Header&, const Header&) = default;
};

std::array<Header, TILES> headers_of(const std::vector<std::uint32_t>& words) {
    std::array<Header, TILES> headers{};
    for (std::size_t tile = 0; tile < TILES; ++tile) {
        headers.at(tile) = {.first = words.at(tile * 4), .count = words.at(tile * 4 + 1)};
    }

    return headers;
}

// The `count` words of `words` from `first` on.
std::vector<std::uint32_t> words_from(const std::vector<std::uint32_t>& words, std::size_t first, std::size_t count) {
    const auto begin = words.begin() + static_cast<std::ptrdiff_t>(first);
    return {begin, begin + static_cast<std::ptrdiff_t>(count)};
}

}  // namespace

TEST_CASE("a record is listed by every tile that holds a pixel it reaches, in the order added", "[gpu]") {
    TileList tiles(WIDTH, HEIGHT, TILE);
    // Across the line between the first two tiles of the top row.
    tiles.add({.left = 10, .right = 20, .top = 2, .bottom = 3});
    // The whole bottom row.
    tiles.add({.left = 0, .right = 39, .top = 17, .bottom = 17});
    // Across the line between the two rows, in their first tiles.
    tiles.add({.left = 15, .right = 15, .top = 15, .bottom = 16});
    const std::vector<std::uint32_t> records{10, 11, 12, 13, 20, 21, 22, 23, 30, 31, 32, 33};
    std::vector<std::uint32_t> words;

    const std::size_t records_at = tiles.assemble(records, words);

    const std::array<Header, TILES> expected{Header{.first = 0, .count = 2}, Header{.first = 2, .count = 1},
                                             Header{.first = 3, .count = 0}, Header{.first = 3, .count = 2},
                                             Header{.first = 5, .count = 1}, Header{.first = 6, .count = 1}};
    CHECK(headers_of(words) == expected);
    // Each tile's list holds its records' indexes, the first added first.
    CHECK(words_from(words, HEADER_WORDS, 7) == std::vector<std::uint32_t>{0, 2, 0, 1, 2, 1, 1});
    // The seven entries are filled up to eight words, and the records follow.
    CHECK(records_at == HEADER_WORDS + 8);
    CHECK(words.at(HEADER_WORDS + 7) == 0);
    CHECK(words_from(words, records_at, records.size()) == records);
    CHECK(words.size() == records_at + records.size());
}

TEST_CASE("a reach past the picture's edges is listed by the tiles at those edges", "[gpu]") {
    TileList tiles(WIDTH, HEIGHT, TILE);
    tiles.add({.left = -100, .right = 100, .top = -100, .bottom = 100});
    tiles.add({.left = -5, .right = 0, .top = 19, .bottom = 400});
    std::vector<std::uint32_t> words;

    const std::size_t records_at = tiles.assemble({}, words);

    // The first is in every tile's list, the second only in the first tile of
    // the bottom row.
    const std::array<Header, TILES> expected{Header{.first = 0, .count = 1}, Header{.first = 1, .count = 1},
                                             Header{.first = 2, .count = 1}, Header{.first = 3, .count = 2},
                                             Header{.first = 5, .count = 1}, Header{.first = 6, .count = 1}};
    CHECK(headers_of(words) == expected);
    CHECK(words_from(words, HEADER_WORDS, 7) == std::vector<std::uint32_t>{0, 0, 0, 0, 1, 0, 0});
    CHECK(records_at == HEADER_WORDS + 8);
    CHECK(words.size() == records_at);
}

TEST_CASE("a record that reaches no pixel of the picture, or is added unlisted, is in no tile's list", "[gpu]") {
    TileList tiles(WIDTH, HEIGHT, TILE);
    // Left of the picture, right of it, above it and below it.
    tiles.add({.left = -30, .right = -1, .top = 0, .bottom = 5});
    tiles.add({.left = 40, .right = 50, .top = 0, .bottom = 5});
    tiles.add({.left = 0, .right = 5, .top = -9, .bottom = -1});
    tiles.add({.left = 0, .right = 5, .top = 20, .bottom = 30});
    tiles.add_unlisted();
    const std::vector<std::uint32_t> records(20, 7);
    std::vector<std::uint32_t> words{1, 2, 3};

    const std::size_t records_at = tiles.assemble(records, words);

    // No tile lists a record, so the records follow the headers at once.
    CHECK(headers_of(words) == std::array<Header, TILES>{});
    CHECK(records_at == HEADER_WORDS);
    CHECK(words_from(words, records_at, records.size()) == records);
    CHECK(words.size() == HEADER_WORDS + records.size());
}

TEST_CASE("the records start at the next word that four divides after the lists", "[gpu]") {
    const std::vector<std::uint32_t> record{1, 2, 3, 4};
    for (const std::size_t listed : {std::size_t{1}, std::size_t{4}, std::size_t{5}}) {
        CAPTURE(listed);
        TileList tiles(WIDTH, HEIGHT, TILE);
        for (std::size_t index = 0; index < listed; ++index) {
            tiles.add({.left = 0, .right = 0, .top = 0, .bottom = 0});
        }

        std::vector<std::uint32_t> words;
        const std::size_t records_at = tiles.assemble(record, words);

        // Four entries fill a row of words, and a fifth starts the next.
        CHECK(records_at == HEADER_WORDS + (listed > 4 ? std::size_t{8} : std::size_t{4}));
        CHECK(words_from(words, records_at, record.size()) == record);
    }
}
