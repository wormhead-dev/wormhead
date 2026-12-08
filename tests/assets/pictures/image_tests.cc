// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::read_image: both depths, the palette mapping, descriptions,
// alignment, compressed pixels, short rows and every error.
#include <wh/assets/pictures/image.hh>

#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::assets::Image;
using wh::assets::ImageError;
using wh::assets::PaletteRegistry;
using wh::assets::PixelAlignment;
using wh::assets::Rgb;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

constexpr std::uint16_t DEPTH8 = 8;
constexpr std::uint16_t DEPTH1 = 1;
constexpr std::uint16_t COMPRESSED = 0x4000;
constexpr std::uint16_t PALETTE = 0x8000;

const Rgb RED{200, 0, 0};
const Rgb GREEN{0, 200, 0};
const Rgb BLUE{0, 0, 200};

// The header up to and including the flags; the length is patched by finish().
BytesBuilder header(std::uint16_t flags) {
    BytesBuilder builder;
    builder.u32(wh::assets::IMAGE_MAGIC).u32(0).u16(flags);
    return builder;
}

Bytes finish(BytesBuilder builder) {
    const auto size = static_cast<std::uint32_t>(builder.size());
    return builder.patch_u32(4, size).take();
}

Image read(const Bytes& file, PaletteRegistry& registry, PixelAlignment alignment = PixelAlignment::NONE,
           std::size_t expected_size = 0) {
    const auto read = wh::assets::read_image(file, registry, alignment);
    REQUIRE(read.has_value());
    CHECK(read->size == (expected_size == 0 ? file.size() : expected_size));
    return read->image;
}

void check_error(const Bytes& file, ImageError error, PixelAlignment alignment = PixelAlignment::NONE) {
    PaletteRegistry registry(1, 254);
    const auto read = wh::assets::read_image(file, registry, alignment);
    REQUIRE_FALSE(read.has_value());
    CHECK(read.error() == error);
}

}  // namespace

TEST_CASE("an 8-bit picture with a palette maps its pixels to registry indices", "[image]") {
    PaletteRegistry registry(1, 254);
    REQUIRE(registry.find_or_add(BLUE) == 1);  // loaded earlier: blue keeps index 1
    BytesBuilder file = header(DEPTH8 | PALETTE);
    file.u16(3).rgb(RED).rgb(GREEN).rgb(BLUE);
    file.u16(3).u16(2);
    file.bytes({0, 1, 2}).bytes({3, 2, 1});
    const Image image = read(finish(std::move(file)), registry);
    CHECK(image.bits_per_pixel == 8);
    CHECK(image.width == 3);
    CHECK(image.height == 2);
    CHECK(image.stride == 4);
    CHECK(image.has_palette());
    CHECK_FALSE(image.compressed());
    CHECK(image.palette == std::vector<Rgb>{RED, GREEN, BLUE});
    CHECK(image.pixels.size() == (std::size_t{4} * 2) + wh::assets::IMAGE_SLACK);
    // red and green were new: 2 and 3; file value v is colour v - 1.
    CHECK(Bytes(image.pixels.begin(), image.pixels.begin() + 8) == Bytes{0, 2, 3, 0, 1, 3, 2, 0});
    CHECK(image.pixel(1, 0) == 2);
    CHECK(image.pixel(0, 1) == 1);
    CHECK(image.pixel(-1, 0) == 0);
    CHECK(image.pixel(0, -1) == 0);
    CHECK(image.pixel(3, 0) == 0);
    CHECK(image.pixel(0, 2) == 0);
    CHECK(image.row(1).size() == 4);
    CHECK(registry.added().size() == 3);
}

TEST_CASE("a file pixel above the colour count maps to 0", "[image]") {
    PaletteRegistry registry(1, 254);
    BytesBuilder file = header(DEPTH8 | PALETTE);
    file.u16(1).rgb(RED).u16(4).u16(1).bytes({1, 2, 200, 255});
    const Image image = read(finish(std::move(file)), registry);
    CHECK(Bytes(image.pixels.begin(), image.pixels.begin() + 4) == Bytes{1, 0, 0, 0});
}

TEST_CASE("an 8-bit picture without a palette keeps its pixels", "[image]") {
    PaletteRegistry registry(1, 254);
    BytesBuilder file = header(DEPTH8);
    file.u16(2).u16(1).bytes({7, 9});
    const Image image = read(finish(std::move(file)), registry);
    CHECK(image.pixel(0, 0) == 7);
    CHECK(image.pixel(1, 0) == 9);
    CHECK(image.palette.empty());
    CHECK(registry.added().empty());
}

TEST_CASE("1-bit rows hold pixel x in bit x & 7", "[image]") {
    PaletteRegistry registry(1, 254);
    BytesBuilder file = header(DEPTH1);
    file.u16(10).u16(2).bytes({0b0000'0101, 0b0000'0010}).bytes({0x00, 0x01});
    const Image image = read(finish(std::move(file)), registry);
    CHECK(image.bits_per_pixel == 1);
    CHECK(image.stride == 4);
    CHECK(image.pixel(0, 0) == 1);
    CHECK(image.pixel(1, 0) == 0);
    CHECK(image.pixel(2, 0) == 1);
    CHECK(image.pixel(9, 0) == 1);
    CHECK(image.pixel(8, 1) == 1);
    CHECK(image.pixel(0, 1) == 0);
    CHECK(image.pixel(9, 1) == 0);
}

TEST_CASE("a 1-bit picture with a palette adds its colours and keeps its bits", "[image]") {
    PaletteRegistry registry(1, 254);
    BytesBuilder file = header(DEPTH1 | PALETTE);
    file.u16(1).rgb(GREEN).u16(8).u16(1).u8(0xFF);
    const Image image = read(finish(std::move(file)), registry);
    CHECK(image.pixels[0] == 0xFF);
    CHECK(registry.added().size() == 1);
}

TEST_CASE("flags with a description bit start a description", "[image]") {
    PaletteRegistry registry(1, 254);
    BytesBuilder file;
    file.u32(wh::assets::IMAGE_MAGIC).u32(0).text("Hi!").u8(0).u16(DEPTH8).u16(1).u16(1).u8(4);
    const Image image = read(finish(std::move(file)), registry);
    CHECK(image.description == "Hi!");
    CHECK(image.flags == DEPTH8);
    CHECK(image.pixel(0, 0) == 4);
}

TEST_CASE("dword alignment skips to a multiple of 4 before the pixels", "[image]") {
    PaletteRegistry registry(1, 254);
    // 10 header bytes + 2 + 3 colour bytes + 4 size bytes = 19, then one pad byte.
    BytesBuilder file = header(DEPTH8 | PALETTE);
    file.u16(1).rgb(RED).u16(1).u16(1).u8(0xEE).u8(1);
    const Bytes bytes = finish(std::move(file));
    CHECK(read(bytes, registry, PixelAlignment::DWORD).pixel(0, 0) == 1);
    // Without alignment the pad byte is the pixel.
    PaletteRegistry other(1, 254);
    CHECK(read(bytes, other, PixelAlignment::NONE, bytes.size() - 1).pixel(0, 0) == 0);
}

TEST_CASE("compressed pixels fill the rows stride and all, through the palette", "[image]") {
    PaletteRegistry registry(1, 254);
    BytesBuilder file = header(DEPTH8 | COMPRESSED | PALETTE);
    file.u16(2).rgb(RED).rgb(GREEN).u16(3).u16(2);
    // Row 0: 1 2 1 and a pad byte, then 2 and a copy of three 2s, which
    // runs into row 1's pad byte: the stream fills the padding too.
    file.bytes({0x01, 0x02, 0x01, 0x00, 0x02, 0x88, 0x00, 0x80, 0x00}).u8(0x99);
    const Bytes bytes = finish(std::move(file));
    const Image image = read(bytes, registry);
    CHECK(image.compressed());
    CHECK(Bytes(image.pixels.begin(), image.pixels.begin() + 8) == Bytes{1, 2, 1, 0, 2, 2, 2, 2});
    CHECK(image.pixel(2, 1) == 2);
}

TEST_CASE("compressed pixels may spill into the slack", "[image]") {
    PaletteRegistry registry(1, 254);
    BytesBuilder file = header(DEPTH8 | COMPRESSED | PALETTE);
    file.u16(1).rgb(RED).u16(4).u16(1);
    // One pixel and a long copy of 0x12 + 18 = 36: one past the 4 + 32
    // allocated bytes overflows.
    file.bytes({0x01, 0x80, 0x01, 0x12, 0x80, 0x00});
    check_error(finish(std::move(file)), ImageError::PIXELS_OVERFLOW);
    BytesBuilder fits = header(DEPTH8 | COMPRESSED | PALETTE);
    fits.u16(1).rgb(RED).u16(4).u16(1).bytes({0x01, 0x80, 0x01, 0x11, 0x80, 0x00});
    const Image image = read(finish(std::move(fits)), registry);
    CHECK(image.pixels.back() == 1);
}

TEST_CASE("rows past the end of the input stay 0", "[image]") {
    // The masks.img of GfxC-1.0.dir loses its last byte this way.
    PaletteRegistry registry(1, 254);
    BytesBuilder file = header(DEPTH8);
    file.u16(2).u16(2).bytes({1, 2, 3});
    const Bytes bytes = finish(std::move(file));
    const Image image = read(bytes, registry);
    CHECK(Bytes(image.pixels.begin(), image.pixels.begin() + 8) == Bytes{1, 2, 0, 0, 3, 0, 0, 0});
}

TEST_CASE("an empty picture without a palette reads", "[image]") {
    PaletteRegistry registry(1, 254);
    const Image image = read(finish(header(DEPTH8).u16(0).u16(5)), registry);
    CHECK(image.stride == 0);
    CHECK(image.pixels.size() == wh::assets::IMAGE_SLACK);
}

TEST_CASE("the colours are added before a later failure", "[image]") {
    PaletteRegistry registry(1, 254);
    BytesBuilder file = header(DEPTH8 | PALETTE);
    file.u16(2).rgb(RED).rgb(GREEN).u16(1);
    const auto failed = wh::assets::read_image(finish(std::move(file)), registry, PixelAlignment::NONE);
    REQUIRE_FALSE(failed.has_value());
    CHECK(registry.added().size() == 2);
}

TEST_CASE("every malformed picture fails with its reason", "[image]") {
    check_error({}, ImageError::TRUNCATED_HEADER);
    check_error(BytesBuilder().u32(wh::assets::IMAGE_MAGIC).get(), ImageError::TRUNCATED_HEADER);
    check_error(BytesBuilder().u32(wh::assets::IMAGE_MAGIC).u32(0).u8(8).get(), ImageError::TRUNCATED_HEADER);
    check_error(BytesBuilder().u32(0x1A525053).u32(0).get(), ImageError::BAD_MAGIC);
    check_error(BytesBuilder().u32(wh::assets::IMAGE_MAGIC).u32(0).text("abc").get(),
                ImageError::UNTERMINATED_DESCRIPTION);
    check_error(BytesBuilder().u32(wh::assets::IMAGE_MAGIC).u32(0).text("abc").u8(0).u8(8).get(),
                ImageError::TRUNCATED_HEADER);
    check_error(header(DEPTH8 | PALETTE).get(), ImageError::TRUNCATED_PALETTE);
    check_error(header(DEPTH8 | PALETTE).u16(2).rgb(RED).get(), ImageError::TRUNCATED_PALETTE);
    check_error(header(DEPTH8 | PALETTE).u16(255).zeros(765).u16(1).u16(1).get(), ImageError::PALETTE_TOO_LARGE);
    check_error(header(DEPTH8).get(), ImageError::TRUNCATED_HEADER);
    check_error(header(DEPTH8).u16(1).get(), ImageError::TRUNCATED_HEADER);
    // Only depths 0, 1, 8 and 9 leave the description bits clear.
    check_error(header(9).u16(1).u16(1).u8(0).get(), ImageError::UNSUPPORTED_BIT_DEPTH);
    check_error(header(0).u16(1).u16(1).u8(0).get(), ImageError::UNSUPPORTED_BIT_DEPTH);
    check_error(header(DEPTH8).u16(0xFFFF).u16(0xFFFF).get(), ImageError::TOO_LARGE);
    {
        // A caller's own limit: four bytes of rows pass four, not three.
        PaletteRegistry limited(1, 254);
        const Bytes four = header(DEPTH8).u16(4).u16(1).bytes({1, 2, 3, 4}).get();
        CHECK(wh::assets::read_image(four, limited, PixelAlignment::NONE, 3).error() == ImageError::TOO_LARGE);
        CHECK(wh::assets::read_image(four, limited, PixelAlignment::NONE, 4).has_value());
    }

    check_error(header(DEPTH8 | PALETTE).u16(1).rgb(RED).u16(0).u16(1).get(), ImageError::EMPTY_REMAPPED_IMAGE);
    check_error(header(DEPTH8 | PALETTE).u16(1).rgb(RED).u16(1).u16(0).get(), ImageError::EMPTY_REMAPPED_IMAGE);
    // 14 bytes; the alignment wants 16.
    check_error(header(DEPTH8).u16(1).u16(1).get(), ImageError::TRUNCATED_HEADER, PixelAlignment::DWORD);
    check_error(finish(header(DEPTH8 | COMPRESSED).u16(1).u16(1).bytes({0x01, 0x80, 0x00})),
                ImageError::COMPRESSED_WITHOUT_PALETTE);
    check_error(header(DEPTH8 | COMPRESSED | PALETTE).u16(0).u16(1).u16(1).bytes({0x80, 0x00}).patch_u32(4, 3).get(),
                ImageError::LENGTH_INSIDE_HEADER);
    check_error(finish(header(DEPTH8 | COMPRESSED | PALETTE).u16(0).u16(1).u16(1).u8(0x01)),
                ImageError::TRUNCATED_PIXELS);
    check_error(finish(header(DEPTH8 | COMPRESSED | PALETTE).u16(0).u16(1).u16(1).bytes({0x88, 0x00, 0x80, 0x00})),
                ImageError::PIXEL_COPY_BEFORE_START);
}

TEST_CASE("compressed pixels larger than the game takes fail", "[image]") {
    BytesBuilder file = header(DEPTH8 | COMPRESSED | PALETTE);
    file.u16(0).u16(1).u16(1).zeros(wh::assets::MAX_COMPRESSED_PIXELS + 1);
    check_error(finish(std::move(file)), ImageError::COMPRESSED_TOO_LARGE);
}

TEST_CASE("a length past the input reads the compressed pixels up to its end", "[image]") {
    PaletteRegistry registry(1, 254);
    BytesBuilder file = header(DEPTH8 | COMPRESSED | PALETTE);
    file.u16(1).rgb(RED).u16(1).u16(1).bytes({0x01, 0x80, 0x00});
    const Bytes bytes = file.patch_u32(4, 1000).take();
    CHECK(read(bytes, registry).pixel(0, 0) == 1);
}
