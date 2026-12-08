// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::frontend_frames -- how WA.exe 3.8.1's front end finds the
// frames of its animations: numbered files in a folder and cells along a
// strip picture.
//
// There is no directory scan: the caller gives the count, and the first
// frame that does not load fails the whole set.
#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace wh::assets {

// folder + '\' (unless it ends in one) + prefix + the number with at least
// `digits` digits ("%.6d") + extension, for first, first + step, ...
struct NumberedFrames {
    std::string_view folder{};
    std::string_view prefix{};
    std::uint8_t digits = 6;
    std::int32_t first = 0;
    std::int32_t count = 0;
    std::int32_t step = 1;
    std::string_view extension = ".bmp";
};

[[nodiscard]] std::vector<std::string> numbered_frame_paths(const NumberedFrames& frames);

struct FrameRect {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;

    friend bool operator==(const FrameRect&, const FrameRect&) = default;
};

enum class FrameError : std::uint8_t {
    ZERO_CELL,        // WA.exe divides by zero
    NEGATIVE_SIZE,    // a negative width, height or cell (WA.exe's callers pass a picture's size and a constant)
    TOO_MANY_FRAMES,  // over max_strip_frames (this library's limit)
};

// This library's limit on a strip's frames; WA.exe's longest strips have
// fewer than 200.
inline constexpr std::int32_t MAX_STRIP_FRAMES = 0x10000;

// A strip: cell-wide frames along the longer side, as many as fit.
[[nodiscard]] std::expected<std::vector<FrameRect>, FrameError> strip_frames(std::int32_t width, std::int32_t height,
                                                                             std::int32_t cell);

}  // namespace wh::assets
