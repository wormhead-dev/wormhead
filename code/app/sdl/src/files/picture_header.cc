// SPDX-License-Identifier: GPL-3.0-or-later
#include <files/picture_header.hh>

#include <wh/sdl/files/picture_file.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace wh::sdl {

namespace {

// A TGA's width and height (little-endian words).
constexpr std::size_t TGA_WIDTH = 12;
constexpr std::size_t TGA_HEIGHT = 14;
// A BMP's info header: its size, then the width and height, as words in
// the old 12-byte header and as signed dwords in every later one.
constexpr std::size_t BMP_INFO_SIZE = 14;
constexpr std::size_t BMP_WIDTH = 18;
constexpr std::uint32_t BMP_CORE_INFO = 12;
constexpr std::size_t BMP_CORE_HEIGHT = 20;
constexpr std::size_t BMP_HEIGHT = 22;
// A PCX's window: its first and last columns and rows, little-endian
// words. SDL_image takes a PCX of maker 10, version 5, encoding 0 or 1.
constexpr std::size_t PCX_VERSION = 1;
constexpr std::size_t PCX_ENCODING = 2;
constexpr std::size_t PCX_X_MIN = 4;
constexpr std::size_t PCX_Y_MIN = 6;
constexpr std::size_t PCX_X_MAX = 8;
constexpr std::size_t PCX_Y_MAX = 10;
constexpr std::uint8_t PCX_MAKER = 10;
constexpr std::uint8_t PCX_PAINTBRUSH = 5;
constexpr std::uint8_t PCX_RUN_LENGTH = 1;
// A PNG's signature, then its IHDR's width and height (big-endian dwords).
constexpr std::array<std::uint8_t, 8> PNG_SIGNATURE{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
constexpr std::size_t PNG_WIDTH = 16;
constexpr std::size_t PNG_HEIGHT = 20;
// A JPEG's markers: each 0xFF and a code; a frame header (SOF) holds the
// height and width after its length and precision.
constexpr std::uint8_t JPEG_MARK = 0xFF;
constexpr std::uint8_t JPEG_START = 0xD8;
constexpr std::uint8_t JPEG_SCAN = 0xDA;
constexpr std::uint8_t JPEG_FRAME_FIRST = 0xC0;
constexpr std::uint8_t JPEG_FRAME_LAST = 0xCF;
// Of 0xC0 to 0xCF, the Huffman and arithmetic tables and JPG extension.
constexpr std::uint8_t JPEG_HUFFMAN = 0xC4;
constexpr std::uint8_t JPEG_EXTENSION = 0xC8;
constexpr std::uint8_t JPEG_ARITHMETIC = 0xCC;
// Markers without a length: TEM and the restarts.
constexpr std::uint8_t JPEG_TEM = 0x01;
constexpr std::uint8_t JPEG_RESTART_FIRST = 0xD0;
constexpr std::uint8_t JPEG_RESTART_LAST = 0xD7;
constexpr std::size_t JPEG_FRAME_HEIGHT = 3;
constexpr std::size_t JPEG_FRAME_WIDTH = 5;
constexpr std::size_t JPEG_FRAME_BYTES = 7;

constexpr unsigned BYTE_BITS = 8;

std::optional<std::uint32_t> little(std::span<const std::uint8_t> bytes, std::size_t at, std::size_t count) {
    if (at + count > bytes.size()) {
        return std::nullopt;
    }
    std::uint32_t value = 0;
    for (std::size_t byte = count; byte-- > 0;) {
        value = (value << BYTE_BITS) | bytes[at + byte];
    }
    return value;
}

std::optional<std::uint32_t> big(std::span<const std::uint8_t> bytes, std::size_t at, std::size_t count) {
    if (at + count > bytes.size()) {
        return std::nullopt;
    }
    std::uint32_t value = 0;
    for (std::size_t byte = 0; byte < count; ++byte) {
        value = (value << BYTE_BITS) | bytes[at + byte];
    }
    return value;
}

std::optional<std::uint64_t> area(std::optional<std::uint64_t> width, std::optional<std::uint64_t> height) {
    if (!width || !height) {
        return std::nullopt;
    }
    return *width * *height;
}

std::optional<std::uint64_t> tga_pixels(std::span<const std::uint8_t> bytes) {
    return area(little(bytes, TGA_WIDTH, 2), little(bytes, TGA_HEIGHT, 2));
}

// A signed dword's size, whichever way its rows run.
std::optional<std::uint64_t> magnitude(std::optional<std::uint32_t> value) {
    if (!value) {
        return std::nullopt;
    }
    const auto signed_value = static_cast<std::int64_t>(static_cast<std::int32_t>(*value));
    return static_cast<std::uint64_t>(signed_value < 0 ? -signed_value : signed_value);
}

std::optional<std::uint64_t> bmp_pixels(std::span<const std::uint8_t> bytes) {
    const auto info = little(bytes, BMP_INFO_SIZE, 4);
    if (info == BMP_CORE_INFO) {
        return area(little(bytes, BMP_WIDTH, 2), little(bytes, BMP_CORE_HEIGHT, 2));
    }
    return area(magnitude(little(bytes, BMP_WIDTH, 4)), magnitude(little(bytes, BMP_HEIGHT, 4)));
}

// Columns or rows from first to last: none when the last is before the
// first, which SDL_image refuses.
std::optional<std::uint64_t> span_of(std::optional<std::uint32_t> first, std::optional<std::uint32_t> last) {
    if (!first || !last || *last < *first) {
        return std::nullopt;
    }
    return std::uint64_t{*last - *first} + 1;
}

std::optional<std::uint64_t> pcx_pixels(std::span<const std::uint8_t> bytes) {
    return area(span_of(little(bytes, PCX_X_MIN, 2), little(bytes, PCX_X_MAX, 2)),
                span_of(little(bytes, PCX_Y_MIN, 2), little(bytes, PCX_Y_MAX, 2)));
}

bool frame_marker(std::uint8_t code) {
    return code >= JPEG_FRAME_FIRST && code <= JPEG_FRAME_LAST && code != JPEG_HUFFMAN && code != JPEG_EXTENSION &&
           code != JPEG_ARITHMETIC;
}

bool standalone_marker(std::uint8_t code) {
    return code == JPEG_START || code == JPEG_TEM || (code >= JPEG_RESTART_FIRST && code <= JPEG_RESTART_LAST);
}

// The first frame header's size, walking the markers from the start; none
// once the scan begins without one, as a decoder needs the frame first.
std::optional<std::uint64_t> jpg_pixels(std::span<const std::uint8_t> bytes) {
    std::size_t at = 2;
    while (at + 1 < bytes.size()) {
        if (bytes[at] != JPEG_MARK) {
            return std::nullopt;
        }
        const std::uint8_t code = bytes[at + 1];
        if (code == JPEG_MARK) {
            ++at;  // fill bytes before a marker
            continue;
        }
        at += 2;
        if (standalone_marker(code)) {
            continue;
        }
        if (code == JPEG_SCAN) {
            return std::nullopt;
        }
        if (frame_marker(code)) {
            if (at + JPEG_FRAME_BYTES > bytes.size()) {
                return std::nullopt;
            }
            return area(big(bytes, at + JPEG_FRAME_WIDTH, 2), big(bytes, at + JPEG_FRAME_HEIGHT, 2));
        }
        const auto length = big(bytes, at, 2);
        if (!length) {
            return std::nullopt;
        }
        at += *length;
    }
    return std::nullopt;
}

bool starts_with(std::span<const std::uint8_t> bytes, std::span<const std::uint8_t> magic) {
    return bytes.size() >= magic.size() && std::ranges::equal(bytes.first(magic.size()), magic);
}

bool is_pcx(std::span<const std::uint8_t> bytes) {
    return bytes.size() > PCX_ENCODING && bytes[0] == PCX_MAKER && bytes[PCX_VERSION] == PCX_PAINTBRUSH &&
           bytes[PCX_ENCODING] <= PCX_RUN_LENGTH;
}

}  // namespace

std::optional<std::uint64_t> header_pixels(std::span<const std::uint8_t> bytes, PictureType type) {
    constexpr std::array<std::uint8_t, 2> BMP_MAGIC{'B', 'M'};
    constexpr std::array<std::uint8_t, 2> JPG_MAGIC{JPEG_MARK, JPEG_START};
    if (type == PictureType::TGA) {
        return tga_pixels(bytes);
    }
    if (starts_with(bytes, BMP_MAGIC)) {
        return bmp_pixels(bytes);
    }
    if (starts_with(bytes, JPG_MAGIC)) {
        return jpg_pixels(bytes);
    }
    if (is_pcx(bytes)) {
        return pcx_pixels(bytes);
    }
    if (starts_with(bytes, PNG_SIGNATURE)) {
        return area(big(bytes, PNG_WIDTH, 4), big(bytes, PNG_HEIGHT, 4));
    }
    return std::nullopt;
}

}  // namespace wh::sdl
