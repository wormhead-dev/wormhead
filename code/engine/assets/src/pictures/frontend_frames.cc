// SPDX-License-Identifier: GPL-3.0-or-later
// Numbered frame folders (the folder, "\\" and the caller's "%.6d.bmp"-style
// format) and strip slicing.
#include <wh/assets/pictures/frontend_frames.hh>

namespace wh::assets {

namespace {

constexpr char SEPARATOR = '\\';

// printf's "%.Nd": at least N digits, the sign in front.
std::string padded_number(std::int64_t value, std::uint8_t digits) {
    std::string number = std::to_string(value < 0 ? -value : value);
    if (number.size() < digits) {
        number.insert(0, digits - number.size(), '0');
    }

    return value < 0 ? "-" + number : number;
}

}  // namespace

std::vector<std::string> numbered_frame_paths(const NumberedFrames& frames) {
    std::string base(frames.folder);
    if (base.empty() || base.back() != SEPARATOR) {
        base.push_back(SEPARATOR);
    }

    base += frames.prefix;
    std::vector<std::string> paths;

    for (std::int32_t index = 0; index < frames.count; ++index) {
        const std::int64_t number = std::int64_t{frames.first} + std::int64_t{index} * frames.step;
        paths.push_back(base + padded_number(number, frames.digits) + std::string(frames.extension));
    }

    return paths;
}

std::expected<std::vector<FrameRect>, FrameError> strip_frames(std::int32_t width, std::int32_t height,
                                                               std::int32_t cell) {
    if (cell == 0) {
        return std::unexpected(FrameError::ZERO_CELL);
    }

    if (width < 0 || height < 0 || cell < 0) {
        return std::unexpected(FrameError::NEGATIVE_SIZE);
    }

    const bool across = width > height;
    const std::int32_t count = (across ? width : height) / cell;
    if (count > MAX_STRIP_FRAMES) {
        return std::unexpected(FrameError::TOO_MANY_FRAMES);
    }

    std::vector<FrameRect> frames;
    frames.reserve(static_cast<std::size_t>(count));

    for (std::int32_t index = 0; index < count; ++index) {
        frames.push_back(across ? FrameRect{index * cell, 0, cell, height} : FrameRect{0, index * cell, width, cell});
    }

    return frames;
}

}  // namespace wh::assets
