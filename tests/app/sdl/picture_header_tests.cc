// SPDX-License-Identifier: GPL-3.0-or-later
// wh::sdl::header_pixels: the size a picture file's header claims, read as
// SDL_image will read the file, before it is decoded.
#include <files/picture_header.hh>

#include <wh/sdl/files/picture_file.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <vector>

using wh::sdl::header_pixels;
using wh::sdl::PictureType;

namespace {

using Bytes = std::vector<std::uint8_t>;

// One byte of a header: its place and its value. An aggregate rather than a
// std::pair, whose converting constructor makes MSVC warn on every literal.
struct HeaderByte {
    std::size_t at;
    std::uint8_t value;
};

// `size` bytes of 0 with `bytes` set.
Bytes header(std::size_t size, std::initializer_list<HeaderByte> set) {
    Bytes bytes(size, 0);
    for (const HeaderByte& byte : set) {
        bytes[byte.at] = byte.value;
    }
    return bytes;
}

}  // namespace

TEST_CASE("a TGA's header gives its width and height, whatever its first bytes", "[sdl]") {
    // 0x4001 x 0x4000, beginning "BM" as a BMP would.
    const Bytes tga = header(18, {{0, 'B'}, {1, 'M'}, {12, 0x01}, {13, 0x40}, {15, 0x40}});
    CHECK(header_pixels(tga, PictureType::TGA) == std::uint64_t{0x4001} * 0x4000);
    CHECK_FALSE(header_pixels(Bytes(15, 0), PictureType::TGA).has_value());
}

TEST_CASE("a BMP's header gives its width and height, either way its rows run, in the old header too", "[sdl]") {
    // 300 x -200: rows from the top.
    Bytes bmp = header(26, {{0, 'B'}, {1, 'M'}, {14, 40}, {18, 0x2C}, {19, 0x01}});
    const std::int32_t up = -200;
    const auto rows = static_cast<std::uint32_t>(up);
    for (std::size_t byte = 0; byte < 4; ++byte) {
        bmp[22 + byte] = static_cast<std::uint8_t>(rows >> (8U * byte));
    }
    CHECK(header_pixels(bmp, PictureType::BMP) == std::uint64_t{300} * 200);
    // Given as a JPG or a PCX, it is still a BMP.
    CHECK(header_pixels(bmp, PictureType::JPG) == std::uint64_t{300} * 200);

    const Bytes core = header(22, {{0, 'B'}, {1, 'M'}, {14, 12}, {18, 7}, {20, 5}});
    CHECK(header_pixels(core, PictureType::BMP) == 35U);
    CHECK_FALSE(header_pixels(header(25, {{0, 'B'}, {1, 'M'}, {14, 40}}), PictureType::BMP).has_value());
    CHECK_FALSE(header_pixels(header(20, {{0, 'B'}, {1, 'M'}, {14, 12}}), PictureType::BMP).has_value());
}

TEST_CASE("a PCX's header gives its window, from its first to its last column and row", "[sdl]") {
    // Columns 10 to 109, rows 0 to 9, run-length.
    const Bytes pcx = header(12, {{0, 10}, {1, 5}, {2, 1}, {4, 10}, {8, 109}, {10, 9}});
    CHECK(header_pixels(pcx, PictureType::PCX) == 1000U);
    // Uncompressed too.
    CHECK(header_pixels(header(12, {{0, 10}, {1, 5}, {2, 0}, {8, 1}, {10, 1}}), PictureType::BMP) == 4U);
    // The last column before the first, and the last row: no size.
    CHECK_FALSE(header_pixels(header(12, {{0, 10}, {1, 5}, {2, 1}, {4, 10}, {8, 9}}), PictureType::PCX).has_value());
    CHECK_FALSE(header_pixels(header(12, {{0, 10}, {1, 5}, {2, 1}, {6, 2}, {10, 1}}), PictureType::PCX).has_value());
    CHECK_FALSE(header_pixels(header(10, {{0, 10}, {1, 5}, {2, 1}}), PictureType::PCX).has_value());
    CHECK_FALSE(header_pixels(header(5, {{0, 10}, {1, 5}, {2, 1}}), PictureType::PCX).has_value());
    // Not maker 10, version 5 and encoding 0 or 1: not a PCX.
    CHECK_FALSE(header_pixels(header(12, {{0, 10}, {1, 5}, {2, 2}, {8, 1}}), PictureType::PCX).has_value());
    CHECK_FALSE(header_pixels(header(12, {{0, 10}, {1, 4}, {8, 1}}), PictureType::PCX).has_value());
    CHECK_FALSE(header_pixels(header(12, {{0, 11}, {1, 5}, {8, 1}}), PictureType::PCX).has_value());
    CHECK_FALSE(header_pixels(Bytes{10, 5}, PictureType::PCX).has_value());
}

TEST_CASE("a PNG's header gives its width and height", "[sdl]") {
    const Bytes png = header(24, {{0, 0x89},
                                  {1, 'P'},
                                  {2, 'N'},
                                  {3, 'G'},
                                  {4, '\r'},
                                  {5, '\n'},
                                  {6, 0x1A},
                                  {7, '\n'},
                                  {17, 0x01},
                                  {18, 0x00},
                                  {19, 0x00},
                                  {23, 0x20}});
    CHECK(header_pixels(png, PictureType::BMP) == std::uint64_t{0x10000} * 0x20);
    CHECK_FALSE(header_pixels(Bytes(png.begin(), png.begin() + 23), PictureType::BMP).has_value());
}

TEST_CASE("a JPG's first frame header gives its width and height", "[sdl]") {
    // Start, a fill byte, an APP0 of 4 bytes, a restart, a Huffman table of
    // 3 bytes, then a baseline frame of 640 x 480.
    const Bytes jpg{0xFF, 0xD8, 0xFF, 0xFF, 0xE0, 0x00, 0x04, 0x4A, 0x46, 0xFF, 0xD0, 0xFF, 0xC4,
                    0x00, 0x03, 0x00, 0xFF, 0xC0, 0x00, 0x11, 0x08, 0x01, 0xE0, 0x02, 0x80};
    CHECK(header_pixels(jpg, PictureType::JPG) == std::uint64_t{640} * 480);
    CHECK(header_pixels(jpg, PictureType::PCX) == std::uint64_t{640} * 480);
    // Progressive frames count; the extension and arithmetic tables don't.
    CHECK(header_pixels(Bytes{0xFF, 0xD8, 0xFF, 0xC2, 0x00, 0x11, 0x08, 0x00, 0x02, 0x00, 0x03}, PictureType::JPG) ==
          6U);
    for (const std::uint8_t table : {std::uint8_t{0xC8}, std::uint8_t{0xCC}}) {
        CHECK(header_pixels(
                  Bytes{0xFF, 0xD8, 0xFF, table, 0x00, 0x02, 0xFF, 0xC1, 0x00, 0x11, 0x08, 0x00, 0x02, 0x00, 0x05},
                  PictureType::JPG) == 10U);
    }
    // A second start and a reserved marker of 2 bytes come before it too.
    CHECK(header_pixels(Bytes{0xFF, 0xD8, 0xFF, 0xD8, 0xFF, 0x02, 0x00, 0x02, 0xFF, 0xC0, 0x00, 0x11, 0x08, 0x00, 0x03,
                              0x00, 0x03},
                        PictureType::JPG) == 9U);
    // TEM stands alone.
    CHECK(header_pixels(Bytes{0xFF, 0xD8, 0xFF, 0x01, 0xFF, 0xCF, 0x00, 0x11, 0x08, 0x00, 0x01, 0x00, 0x01},
                        PictureType::JPG) == 1U);

    // No size: the scan before a frame, a byte that isn't a marker, a frame
    // or a length cut short, or no frame at all.
    CHECK_FALSE(header_pixels(Bytes{0xFF, 0xD8, 0xFF, 0xDA, 0x00, 0x02}, PictureType::JPG).has_value());
    CHECK_FALSE(header_pixels(Bytes{0xFF, 0xD8, 0x12, 0x34}, PictureType::JPG).has_value());
    CHECK_FALSE(header_pixels(Bytes{0xFF, 0xD8, 0xFF, 0xC0, 0x00, 0x11, 0x08, 0x01}, PictureType::JPG).has_value());
    CHECK_FALSE(header_pixels(Bytes{0xFF, 0xD8, 0xFF, 0xE0, 0x00}, PictureType::JPG).has_value());
    CHECK_FALSE(header_pixels(Bytes{0xFF, 0xD8}, PictureType::JPG).has_value());
}

TEST_CASE("bytes of no format SDL_image reads here give no size", "[sdl]") {
    CHECK_FALSE(header_pixels(Bytes{1, 2, 3, 4}, PictureType::BMP).has_value());
    CHECK_FALSE(header_pixels(Bytes{}, PictureType::JPG).has_value());
}
