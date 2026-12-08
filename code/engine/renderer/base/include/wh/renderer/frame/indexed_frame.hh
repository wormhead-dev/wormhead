// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::IndexedFrame -- what a frame is before it is shown: the back
// buffer's palette indices and the palette after the fade, as WA.exe's display
// driver holds them when it presents (the 8-bit back buffer and the driver's
// palette). These are compared with WA.exe's, and RGB follows from them through
// to_rgba, the one place indices become colours.
#pragma once

#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/image_view.hh>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::renderer {

struct IndexedFrame {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::vector<std::uint8_t> indices{};  // row by row, width wide
    Palette palette{};

    [[nodiscard]] ImageView view() const {
        return {.width = width, .height = height, .stride = width, .pixels = indices};
    }
};

// The frame from a back buffer whose rows are `stride` apart, and the palette.
[[nodiscard]] IndexedFrame capture_frame(const ImageView& back_buffer, const Palette& palette);

// The frame hashes' mix: the words in turn over eight 32-bit lanes, each
// lane taking its word by xxHash32's round (add the word times one prime,
// rotate left 13, multiply by another), then the lanes and the count of
// words folded into 64 bits, each xored in and multiplied by an odd
// constant. A round is a bijection of its lane, so one changed word always
// changes the hash. The lanes are 32 bits because the frame check runs on
// 32-bit x86, where a 64-bit multiply is three: a 1280 by 720 frame's
// colours hash in about half a millisecond, where FNV-1a over their bytes
// took about six.
class LaneHash {
public:
    void add(std::uint32_t word) {
        std::uint32_t& lane = lanes_[count_ % LANE_COUNT];
        lane = round(lane, word);
        ++count_;
    }

    // words(0) to words(count - 1), as add takes them one by one, eight at a
    // time with the lanes held apart from the object.
    template <typename Words>
    void add_each(std::size_t count, const Words& words) {
        std::size_t at = 0;
        for (; at < count && count_ % LANE_COUNT != 0; ++at) {
            add(words(at));
        }

        std::array<std::uint32_t, LANE_COUNT> lanes = lanes_;
        const std::size_t whole = (count - at) / LANE_COUNT * LANE_COUNT;
        for (const std::size_t end = at + whole; at != end; at += LANE_COUNT) {
            for (std::size_t lane = 0; lane < LANE_COUNT; ++lane) {
                lanes[lane] = round(lanes[lane], words(at + lane));
            }
        }

        lanes_ = lanes;
        count_ += whole;

        for (; at < count; ++at) {
            add(words(at));
        }
    }

    [[nodiscard]] std::uint64_t value() const;

private:
    static constexpr std::size_t LANE_COUNT = 8;
    static constexpr std::uint32_t ROUND_PRIME = 0x9E3779B1U;
    static constexpr std::uint32_t WORD_PRIME = 0x85EBCA77U;
    static constexpr std::int32_t ROUND_ROTATION = 13;

    static std::uint32_t round(std::uint32_t lane, std::uint32_t word) {
        return std::rotl(lane + (word * WORD_PRIME), ROUND_ROTATION) * ROUND_PRIME;
    }

    std::array<std::uint32_t, LANE_COUNT> lanes_{1, 2, 3, 4, 5, 6, 7, 8};
    std::uint64_t count_ = 0;
};

// Hashes of a frame (LaneHash), apart so a difference says whether pixels or
// colours diverged: its width and height, then its indices four to a word
// (the first in the low byte, the last word padded with zeros); its
// palette's 256 colours, one word each (red, green and blue from the low
// byte); and what is seen (shown_below from row 0). The last is the one to
// compare with a frame whose palette was filled another way: WA.exe's
// palette keeps colours in entries no pixel of a match frame reads, and a
// black frame is black whichever indices it holds. `below` is what is seen
// from row `below_top` down, from the same pass over the pixels.
struct FrameHashes {
    std::uint64_t indices = 0;
    std::uint64_t palette = 0;
    std::uint64_t shown = 0;
    std::uint64_t below = 0;

    friend bool operator==(const FrameHashes&, const FrameHashes&) = default;
};

[[nodiscard]] FrameHashes frame_hashes(const IndexedFrame& frame, std::int32_t below_top = 0);

// What is seen from row `top` down: each row's colours hashed apart (a LaneHash
// of its pixels' palette words, red, green and blue from the low byte), then
// the width, the count of those rows and each of their hashes (low word first).
// From row 0 it is the shown hash; the rows' own hashes let both come from one
// pass. The frame check hashes a match frame apart from the rows its chat
// panel's band holds at the top, which the frame keeps out of the view. `top`
// is kept within the frame.
[[nodiscard]] std::uint64_t shown_below(const IndexedFrame& frame, std::int32_t top);

// A picture in 8-bit red, green, blue and alpha, row by row.
struct RgbaImage {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::vector<std::uint8_t> pixels{};  // four bytes a pixel
};

// Whether index 0 is see-through (a colour-keyed picture) or a colour.
enum class IndexZero : std::uint8_t {
    COLOUR,
    SEE_THROUGH,
};

// Each index's palette colour, alpha 255; alpha 0 for index 0 when it is
// see-through.
[[nodiscard]] RgbaImage to_rgba(const ImageView& indices, const Palette& palette,
                                IndexZero index_zero = IndexZero::COLOUR);

}  // namespace wh::renderer
