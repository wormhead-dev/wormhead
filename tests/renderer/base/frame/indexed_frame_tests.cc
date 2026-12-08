// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::IndexedFrame: a back buffer and palette captured, hashed and
// turned into RGBA.
#include <wh/renderer/frame/indexed_frame.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

using wh::assets::Rgb;
using wh::renderer::ImageView;
using wh::renderer::IndexedFrame;
using wh::renderer::Palette;

namespace {

Palette ramp() {
    Palette palette{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        palette[index] = {static_cast<std::uint8_t>(index), static_cast<std::uint8_t>(index * 2),
                          static_cast<std::uint8_t>(index * 3)};
    }

    return palette;
}

}  // namespace

TEST_CASE("a frame keeps the back buffer's rows without their padding", "[frame]") {
    const std::vector<std::uint8_t> back{1, 2, 9, 3, 4, 9};
    const IndexedFrame frame =
        wh::renderer::capture_frame({.width = 2, .height = 2, .stride = 3, .pixels = back}, ramp());
    CHECK(frame.width == 2);
    CHECK(frame.height == 2);
    CHECK(frame.indices == std::vector<std::uint8_t>{1, 2, 3, 4});
    CHECK(frame.palette == ramp());
    CHECK(frame.view().at(1, 1) == 4);
}

TEST_CASE("the index hash follows the indices and the size, the palette hash the colours", "[frame]") {
    const IndexedFrame frame{.width = 2, .height = 1, .indices = {5, 6}, .palette = ramp()};
    IndexedFrame other_index = frame;
    other_index.indices[1] = 7;
    IndexedFrame other_colour = frame;
    other_colour.palette[200].blue ^= 1U;
    const IndexedFrame other_size{.width = 1, .height = 2, .indices = {5, 6}, .palette = ramp()};
    const wh::renderer::FrameHashes hashes = wh::renderer::frame_hashes(frame);
    CHECK(hashes == wh::renderer::frame_hashes(IndexedFrame{frame}));
    CHECK(hashes.indices != wh::renderer::frame_hashes(other_index).indices);
    CHECK(hashes.palette == wh::renderer::frame_hashes(other_index).palette);
    CHECK(hashes.indices == wh::renderer::frame_hashes(other_colour).indices);
    CHECK(hashes.palette != wh::renderer::frame_hashes(other_colour).palette);
    CHECK(hashes.indices != wh::renderer::frame_hashes(other_size).indices);
    // What is seen follows the pixels' colours and the size, not the indices
    // or the colours no pixel reads.
    CHECK(hashes.shown != wh::renderer::frame_hashes(other_index).shown);
    CHECK(hashes.shown == wh::renderer::frame_hashes(other_colour).shown);
    CHECK(hashes.shown != wh::renderer::frame_hashes(other_size).shown);
    IndexedFrame same_look = frame;
    same_look.indices = {9, 10};
    same_look.palette[9] = frame.palette[5];
    same_look.palette[10] = frame.palette[6];
    CHECK(wh::renderer::frame_hashes(same_look).shown == hashes.shown);
    CHECK(wh::renderer::frame_hashes(same_look).indices != hashes.indices);
    IndexedFrame seen_colour = frame;
    seen_colour.palette[5].red ^= 1U;
    CHECK(wh::renderer::frame_hashes(seen_colour).shown != hashes.shown);
}

TEST_CASE("the mix spreads its words over eight lanes by xxHash32's round, then folds them and their count",
          "[frame]") {
    const std::vector<std::uint32_t> words{7, 0xFFFFFFFFU, 3, 0x80000000U, 11, 12, 13, 14, 15, 16};
    std::array<std::uint32_t, 8> lanes{1, 2, 3, 4, 5, 6, 7, 8};
    for (std::size_t at = 0; at < words.size(); ++at) {
        std::uint32_t& lane = lanes.at(at % 8);
        lane = std::rotl(lane + (words[at] * 0x85EBCA77U), 13) * 0x9E3779B1U;
    }

    std::uint64_t expected = 0xCBF29CE484222325ULL;

    for (const std::uint32_t lane : lanes) {
        expected = (expected ^ lane) * 0x9E3779B97F4A7C15ULL;
    }

    expected = (expected ^ words.size()) * 0x9E3779B97F4A7C15ULL;
    wh::renderer::LaneHash hash;

    for (const std::uint32_t word : words) {
        hash.add(word);
    }

    CHECK(hash.value() == expected);
    // One word more, even a zero, is another hash: the count is folded in.
    hash.add(0);
    CHECK(hash.value() != expected);
}

TEST_CASE("the mix takes words eight at a time as it takes them one by one", "[frame]") {
    std::vector<std::uint32_t> words(45);
    for (std::size_t at = 0; at < words.size(); ++at) {
        words[at] = static_cast<std::uint32_t>((at * 0x01000193U) + 5);
    }

    // Started off a lane boundary, so the run has a head, whole blocks and
    // a tail; and too short to reach a boundary.
    for (const std::size_t before : {0U, 3U}) {
        for (const std::size_t count : {words.size(), std::size_t{2}}) {
            wh::renderer::LaneHash one_by_one;
            wh::renderer::LaneHash at_once;

            for (std::size_t at = 0; at < before; ++at) {
                one_by_one.add(9);
                at_once.add(9);
            }

            for (std::size_t at = 0; at < count; ++at) {
                one_by_one.add(words[at]);
            }

            at_once.add_each(count, [&](std::size_t at) { return words[at]; });
            CHECK(at_once.value() == one_by_one.value());
        }
    }
}

TEST_CASE("the shown hash mixes the size, then each row's hash of its pixels' red, green and blue words", "[frame]") {
    const IndexedFrame frame{.width = 2, .height = 2, .indices = {3, 1, 4, 4}, .palette = ramp()};
    const auto row = [&](std::size_t first) {
        wh::renderer::LaneHash hash;

        for (std::size_t at = first; at < first + 2; ++at) {
            const wh::assets::Rgb& colour = frame.palette.at(frame.indices.at(at));
            hash.add(colour.red | (std::uint32_t{colour.green} << 8U) | (std::uint32_t{colour.blue} << 16U));
        }

        return hash.value();
    };
    wh::renderer::LaneHash expected;
    expected.add(2);
    expected.add(2);

    for (const std::uint64_t hash : {row(0), row(2)}) {
        expected.add(static_cast<std::uint32_t>(hash));
        expected.add(static_cast<std::uint32_t>(hash >> 32U));
    }

    CHECK(wh::renderer::frame_hashes(frame).shown == expected.value());
    // From one pass, what is seen below a row too: from row 0 the shown hash.
    CHECK(wh::renderer::frame_hashes(frame).below == expected.value());
    CHECK(wh::renderer::frame_hashes(frame, 1).below == wh::renderer::shown_below(frame, 1));
    CHECK(wh::renderer::frame_hashes(frame, 1).shown == expected.value());
}

TEST_CASE("what is seen below a row is hashed as the shown hash, of those rows alone", "[frame]") {
    const IndexedFrame frame{.width = 2, .height = 3, .indices = {7, 8, 1, 2, 3, 4}, .palette = ramp()};
    CHECK(wh::renderer::shown_below(frame, 0) == wh::renderer::frame_hashes(frame).shown);
    // Below row 1, the hash of a frame of the last two rows.
    const IndexedFrame lower{.width = 2, .height = 2, .indices = {1, 2, 3, 4}, .palette = ramp()};
    CHECK(wh::renderer::shown_below(frame, 1) == wh::renderer::frame_hashes(lower).shown);
    // The rows above do not count.
    IndexedFrame other_top = frame;
    other_top.indices[0] = 9;
    CHECK(wh::renderer::shown_below(other_top, 1) == wh::renderer::shown_below(frame, 1));
    CHECK(wh::renderer::shown_below(other_top, 0) != wh::renderer::shown_below(frame, 0));
    // A row outside the frame is its edge.
    CHECK(wh::renderer::shown_below(frame, -4) == wh::renderer::shown_below(frame, 0));
    const IndexedFrame none{.width = 2, .height = 0, .indices = {}, .palette = ramp()};
    CHECK(wh::renderer::shown_below(frame, 9) == wh::renderer::frame_hashes(none).shown);
}

TEST_CASE("indices become their palette colours, index 0 see-through when asked", "[frame]") {
    const std::vector<std::uint8_t> pixels{0, 2, 9, 1, 0, 9};
    const ImageView picture{.width = 2, .height = 2, .stride = 3, .pixels = pixels};
    const auto opaque = wh::renderer::to_rgba(picture, ramp());
    CHECK(opaque.width == 2);
    CHECK(opaque.height == 2);
    CHECK(opaque.pixels == std::vector<std::uint8_t>{0, 0, 0, 255, 2, 4, 6, 255, 1, 2, 3, 255, 0, 0, 0, 255});
    const auto keyed = wh::renderer::to_rgba(picture, ramp(), wh::renderer::IndexZero::SEE_THROUGH);
    CHECK(keyed.pixels == std::vector<std::uint8_t>{0, 0, 0, 0, 2, 4, 6, 255, 1, 2, 3, 255, 0, 0, 0, 0});
}

TEST_CASE("the index hash mixes the size, then the indices four to a word", "[frame]") {
    // 19 indices: four whole words and a three-byte tail padded with zeros.
    IndexedFrame frame{.width = 19, .height = 1, .indices = std::vector<std::uint8_t>(19), .palette = ramp()};
    for (std::size_t at = 0; at < frame.indices.size(); ++at) {
        frame.indices[at] = static_cast<std::uint8_t>((at * 37) + 1);
    }

    wh::renderer::LaneHash expected;
    expected.add(19);
    expected.add(1);

    for (std::size_t at = 0; at < frame.indices.size(); at += 4) {
        std::uint32_t word = 0;

        for (std::size_t byte = 0; byte < 4 && at + byte < frame.indices.size(); ++byte) {
            word |= std::uint32_t{frame.indices[at + byte]} << (8U * byte);
        }

        expected.add(word);
    }

    CHECK(wh::renderer::frame_hashes(frame).indices == expected.value());
    // The palette's colours as words.
    wh::renderer::LaneHash palette;
    for (const wh::assets::Rgb& colour : frame.palette) {
        palette.add(colour.red | (std::uint32_t{colour.green} << 8U) | (std::uint32_t{colour.blue} << 16U));
    }

    CHECK(wh::renderer::frame_hashes(frame).palette == palette.value());
}

TEST_CASE("pixels past the buffer's bytes are captured and coloured as index 0", "[frame]") {
    // The second row has two of its three bytes.
    const std::vector<std::uint8_t> back{1, 2, 3, 4, 5};
    const ImageView short_rows{.width = 3, .height = 2, .stride = 3, .pixels = back};
    const IndexedFrame frame = wh::renderer::capture_frame(short_rows, ramp());
    CHECK(frame.indices == std::vector<std::uint8_t>{1, 2, 3, 4, 5, 0});
    const auto colours = wh::renderer::to_rgba(short_rows, ramp());
    CHECK(colours.pixels == std::vector<std::uint8_t>{1, 2, 3,  255, 2, 4,  6,  255, 3, 6, 9, 255,
                                                      4, 8, 12, 255, 5, 10, 15, 255, 0, 0, 0, 255});
}
