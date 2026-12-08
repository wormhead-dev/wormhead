// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::read_editor_img and read_editor_dat: the Map editor's .img
// and .dat pictures, their palettes, both .dat layouts, both rle forms, and
// every refusal.
#include <wh/assets/maps/land.hh>
#include <wh/assets/pictures/editor_picture.hh>
#include <wh/assets/pictures/image.hh>

#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <vector>

using wh::assets::EditorPictureError;
using wh::assets::read_editor_dat;
using wh::assets::read_editor_img;
using wh::assets::Rgb;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

constexpr std::uint16_t RAW = 0x8008;
constexpr std::uint16_t PACKED = 0xC008;

std::vector<Rgb> colours(std::size_t count) {
    std::vector<Rgb> list;
    list.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        list.push_back(Rgb{.red = static_cast<std::uint8_t>(index + 1), .green = 2, .blue = 3});
    }
    return list;
}

BytesBuilder& add_palette(BytesBuilder& file, const std::vector<Rgb>& list) {
    file.u16(static_cast<std::uint16_t>(list.size()));
    for (const Rgb& colour : list) {
        file.rgb(colour);
    }
    return file;
}

// An .img: the header, the palette, the size, 4-aligned, then `pixels`;
// the length is the file's.
Bytes img(std::uint16_t flags, std::uint16_t width, std::uint16_t height, const Bytes& pixels,
          const std::vector<Rgb>& list = colours(3)) {
    BytesBuilder file;
    file.u32(wh::assets::IMAGE_MAGIC).u32(0).u16(flags);
    if ((flags & 0x8000) != 0) {
        add_palette(file, list);
    }
    file.u16(width).u16(height).align4().bytes(pixels);
    file.patch_u32(4, static_cast<std::uint32_t>(file.size()));
    return file.take();
}

// The art blob of a .dat, unaligned.
Bytes art(std::uint16_t flags, std::uint16_t width, std::uint16_t height, const std::vector<Rgb>& list = colours(2)) {
    BytesBuilder blob;
    blob.u32(wh::assets::IMAGE_MAGIC).u32(0).u16(flags);
    if ((flags & 0x8000) != 0) {
        add_palette(blob, list);
    }
    blob.u16(width).u16(height);
    return blob.take();
}

// A current-layout .dat header with `count` entries.
BytesBuilder dat(std::uint32_t magic, std::uint32_t width, std::uint32_t height, std::uint32_t count = 2) {
    BytesBuilder file;
    file.u32(magic).u32(0).u32(width).u32(height).u32(1).u32(25).u32(18).u32(count).zeros(8 * std::size_t{count});
    return file;
}

}  // namespace

TEST_CASE("an .img loads with its palette from entry 1 and its rows after the 4-byte alignment", "[editor_picture]") {
    const auto picture = read_editor_img(img(RAW, 4, 2, {1, 2, 3, 0, 0, 3, 2, 1}));
    REQUIRE(picture.has_value());
    CHECK(picture.value().width == 4);
    CHECK(picture.value().height == 2);
    CHECK(picture.value().palette_count == 4);
    CHECK(picture.value().palette[0] == Rgb{});
    CHECK(picture.value().palette[1] == Rgb{.red = 1, .green = 2, .blue = 3});
    CHECK(picture.value().palette[3] == Rgb{.red = 3, .green = 2, .blue = 3});
    CHECK(picture.value().pixels == Bytes{1, 2, 3, 0, 0, 3, 2, 1});
}

TEST_CASE("an .img keeps 64 colours, counts them all, and reads past the flags' high bits", "[editor_picture]") {
    const auto picture = read_editor_img(img(RAW | 0x0100, 4, 1, {64, 65, 70, 0}, colours(70)));
    REQUIRE(picture.has_value());
    CHECK(picture.value().palette_count == 71);
    CHECK(picture.value().palette[64] == Rgb{.red = 64, .green = 2, .blue = 3});
    CHECK(picture.value().palette[65] == Rgb{});
    CHECK(picture.value().palette[70] == Rgb{});
}

TEST_CASE("an .img's pixel past its colours counts up to it, and short rows are 0", "[editor_picture]") {
    Bytes file = img(RAW, 4, 2, {1, 9, 0, 0, 2});
    const auto picture = read_editor_img(file);
    REQUIRE(picture.has_value());
    CHECK(picture.value().palette_count == 10);
    CHECK(picture.value().pixels == Bytes{1, 9, 0, 0, 2, 0, 0, 0});
}

TEST_CASE("a compressed .img decodes through 0 and its first colours, up to its length", "[editor_picture]") {
    // Literals 1, 2, a copy of 3 from 2 back, then the end; the stream fills
    // 5 of 6 pixels, and the last stays 0. The length cuts off a trailing byte.
    Bytes file = img(PACKED, 3, 2, {1, 2, 0x88, 1, 0x80, 0, 0x7F});
    BytesBuilder patched;
    patched.bytes(file).patch_u32(4, static_cast<std::uint32_t>(file.size() - 1));
    const auto picture = read_editor_img(patched.take());
    REQUIRE(picture.has_value());
    CHECK(picture.value().pixels == Bytes{1, 2, 1, 2, 1, 0});

    SECTION("a length past the file or inside the header reads to the file's end or nothing") {
        BytesBuilder far;
        far.bytes(file).patch_u32(4, 0xFFFF'FFFF);
        CHECK(read_editor_img(far.take()).has_value());

        BytesBuilder near;
        near.bytes(file).patch_u32(4, 3);
        CHECK(read_editor_img(near.take()) == std::unexpected(EditorPictureError::BAD_COMPRESSION));
    }
}

TEST_CASE("a compressed .img refuses a colour WA.exe's table leaves unset", "[editor_picture]") {
    CHECK(read_editor_img(img(PACKED, 4, 1, {1, 4, 0x80, 0})) == std::unexpected(EditorPictureError::UNMAPPED_COLOUR));
    const auto last = read_editor_img(img(PACKED, 4, 1, {64, 0x80, 0}, colours(64)));
    REQUIRE(last.has_value());
    CHECK(last.value().pixels == Bytes{64, 0, 0, 0});
    CHECK(read_editor_img(img(PACKED, 4, 1, {65, 0x80, 0}, colours(70))) ==
          std::unexpected(EditorPictureError::UNMAPPED_COLOUR));
}

TEST_CASE("an .img WA.exe refuses with message 1256 is refused", "[editor_picture]") {
    Bytes bad_magic = img(RAW, 4, 1, {0, 0, 0, 0});
    bad_magic[3] = 0x1B;
    CHECK(read_editor_img(bad_magic) == std::unexpected(EditorPictureError::BAD_MAGIC));
    CHECK(read_editor_img(img(0x8001, 4, 1, {0})) == std::unexpected(EditorPictureError::UNSUPPORTED_BIT_DEPTH));
    CHECK(read_editor_img(img(0x800A, 4, 1, {0})) == std::unexpected(EditorPictureError::UNSUPPORTED_BIT_DEPTH));
    // The whole low byte counts, not only its low bits.
    CHECK(read_editor_img(img(0x8018, 4, 1, {0})) == std::unexpected(EditorPictureError::UNSUPPORTED_BIT_DEPTH));
    CHECK(read_editor_img(img(0x8088, 4, 1, {0})) == std::unexpected(EditorPictureError::UNSUPPORTED_BIT_DEPTH));
}

TEST_CASE("an .img the game reads wrongly is refused", "[editor_picture]") {
    const Bytes good = img(RAW, 4, 1, {0, 0, 0, 0});
    CHECK(read_editor_img(Bytes{}) == std::unexpected(EditorPictureError::TRUNCATED_HEADER));
    // Cut in the length, the flags, the count of colours, the colours, the
    // width and the height.
    for (const std::ptrdiff_t cut : {6, 9, 11, 14, 21, 23}) {
        CAPTURE(cut);
        CHECK(read_editor_img(Bytes(good.begin(), good.begin() + cut)) ==
              std::unexpected(EditorPictureError::TRUNCATED_HEADER));
    }

    CHECK(read_editor_img(img(0x0008, 4, 1, {0, 0, 0, 0})) == std::unexpected(EditorPictureError::NO_PALETTE));
    CHECK(read_editor_img(img(RAW, 4, 1, {0}, colours(256))) == std::unexpected(EditorPictureError::PALETTE_TOO_LARGE));
    CHECK(read_editor_img(img(RAW, 4, 1, {0}, colours(255))).has_value());
    CHECK(read_editor_img(img(RAW, 0, 1, {})) == std::unexpected(EditorPictureError::EMPTY));
    CHECK(read_editor_img(img(RAW, 4, 0, {})) == std::unexpected(EditorPictureError::EMPTY));
    CHECK(read_editor_img(img(RAW, 8, 8, {}), 63) == std::unexpected(EditorPictureError::TOO_LARGE));
    CHECK(read_editor_img(img(RAW, 6, 1, {0, 0, 0, 0, 0, 0})) == std::unexpected(EditorPictureError::UNALIGNED_WIDTH));
    CHECK(read_editor_img(img(PACKED, 6, 1, {1, 0x80, 0})).has_value());
    CHECK(read_editor_img(img(PACKED, 4, 1, {1, 2})) == std::unexpected(EditorPictureError::BAD_COMPRESSION));
}

TEST_CASE("a .dat loads its art in the current layout", "[editor_picture]") {
    BytesBuilder file = dat(wh::assets::LAND_MAGIC, 3, 2);
    file.bytes(art(0x8008, 3, 2)).bytes({1, 0, 2, 2, 0, 1}).zeros(5);
    const auto picture = read_editor_dat(file.take());
    REQUIRE(picture.has_value());
    CHECK(picture.value().width == 3);
    CHECK(picture.value().height == 2);
    CHECK(picture.value().palette_count == 3);
    CHECK(picture.value().palette[2] == Rgb{.red = 2, .green = 2, .blue = 3});
    CHECK(picture.value().pixels == Bytes{1, 0, 2, 2, 0, 1});
}

TEST_CASE("a .dat keeps all its colours", "[editor_picture]") {
    BytesBuilder file = dat(wh::assets::LAND_MAGIC, 1, 1);
    file.bytes(art(0x8008, 1, 1, colours(200))).u8(200);
    const auto picture = read_editor_dat(file.take());
    REQUIRE(picture.has_value());
    CHECK(picture.value().palette_count == 201);
    CHECK(picture.value().palette[200] == Rgb{.red = 200, .green = 2, .blue = 3});
}

TEST_CASE("an older .dat has its count at +20 and its flags a byte later", "[editor_picture]") {
    const auto older = [](std::uint32_t count) {
        BytesBuilder file;
        file.u32(wh::assets::LAND_MAGIC).u32(0).u32(2).u32(1).u32(1).u32(count).zeros(std::size_t{8} * count).u32(0);
        Bytes blob = art(0x8008, 2, 1);
        // The flags sit one byte further on.
        blob.insert(blob.begin() + 8, 0xEE);
        file.bytes(blob).bytes({2, 1});
        return read_editor_dat(file.take());
    };
    for (const std::uint32_t count : {12U, 32U}) {
        const auto picture = older(count);
        REQUIRE(picture.has_value());
        CHECK(picture.value().pixels == Bytes{2, 1});
    }

    SECTION("a count of 12 to 32 at +20 without the art behind it is the current layout") {
        BytesBuilder current = dat(wh::assets::LAND_MAGIC, 2, 1, 1);
        current.patch_u32(20, 12);
        current.bytes(art(0x8008, 2, 1)).bytes({1, 1});
        CHECK(read_editor_dat(current.take()).has_value());

        // 33 at +20 with the art's magic where 32 or 33 entries would end:
        // still the current layout, whose art is further on.
        BytesBuilder too_many = dat(wh::assets::LAND_MAGIC, 2, 1, 40);
        too_many.patch_u32(20, 33)
            .patch_u32(28 + (8 * 32), wh::assets::IMAGE_MAGIC)
            .patch_u32(28 + (8 * 33), wh::assets::IMAGE_MAGIC);
        too_many.bytes(art(0x8008, 2, 1)).bytes({1, 1});
        const auto current_art = read_editor_dat(too_many.take());
        REQUIRE(current_art.has_value());
        CHECK(current_art.value().pixels == Bytes{1, 1});
    }

    SECTION("an LND\\x1B file is always the current layout, whatever +20 holds") {
        BytesBuilder packed = dat(wh::assets::LAND_RLE_MAGIC, 2, 1, 13);
        packed.patch_u32(20, 12).patch_u32(28 + (8 * 12), wh::assets::IMAGE_MAGIC);
        packed.bytes(art(0xC008, 2, 1)).align4().bytes({2, 1, 1, 0xFF, 0, 0});
        const auto current_art = read_editor_dat(packed.take());
        REQUIRE(current_art.has_value());
        CHECK(current_art.value().pixels == Bytes{1, 1});
    }
}

TEST_CASE("a compressed .dat decodes its runs and copies from the 4-byte alignment", "[editor_picture]") {
    BytesBuilder file = dat(wh::assets::LAND_RLE_MAGIC, 4, 2);
    file.bytes(art(0xC008, 4, 2));
    // Padding the decoder must skip, not read as a run.
    while (file.size() % 4 != 0) {
        file.u8(0xEE);
    }
    // A run of two bytes, a copy of 4 from 2 back, a run of two, the end;
    // then a byte past the end the decoder never reads.
    file.bytes({2, 1, 2, 0xFF, 0, 2, 4, 2, 2, 0, 0xFF, 0, 0, 9});
    const auto picture = read_editor_dat(file.take());
    REQUIRE(picture.has_value());
    CHECK(picture.value().pixels == Bytes{1, 2, 1, 2, 1, 2, 2, 0});
}

TEST_CASE("a .dat WA.exe refuses with message 1256 is refused", "[editor_picture]") {
    BytesBuilder bad_magic = dat(0x1C444E4C, 2, 1);
    CHECK(read_editor_dat(bad_magic.take()) == std::unexpected(EditorPictureError::BAD_MAGIC));
    CHECK(read_editor_dat(Bytes(23)) == std::unexpected(EditorPictureError::TRUNCATED_HEADER));
    CHECK(read_editor_dat(dat(wh::assets::LAND_MAGIC, 2, 1).take()) ==
          std::unexpected(EditorPictureError::MISSING_ART));

    BytesBuilder short_count;
    short_count.u32(wh::assets::LAND_MAGIC).zeros(26);
    CHECK(read_editor_dat(short_count.take()) == std::unexpected(EditorPictureError::TRUNCATED_HEADER));
    BytesBuilder huge_count = dat(wh::assets::LAND_MAGIC, 2, 1, 0);
    huge_count.patch_u32(28, 0xFFFF'FFFF).bytes(art(0x8008, 2, 1)).zeros(2);
    CHECK(read_editor_dat(huge_count.take()) == std::unexpected(EditorPictureError::MISSING_ART));

    BytesBuilder wrong_art = dat(wh::assets::LAND_MAGIC, 2, 1);
    wrong_art.u32(0).zeros(12);
    CHECK(read_editor_dat(wrong_art.take()) == std::unexpected(EditorPictureError::MISSING_ART));

    BytesBuilder mismatch = dat(wh::assets::LAND_MAGIC, 2, 1);
    mismatch.bytes(art(0x8008, 2, 2)).zeros(4);
    CHECK(read_editor_dat(mismatch.take()) == std::unexpected(EditorPictureError::SIZE_MISMATCH));
    BytesBuilder wide = dat(wh::assets::LAND_MAGIC, 0x1'0002, 1);
    wide.bytes(art(0x8008, 2, 1)).zeros(4);
    CHECK(read_editor_dat(wide.take()) == std::unexpected(EditorPictureError::SIZE_MISMATCH));

    BytesBuilder short_pixels = dat(wh::assets::LAND_MAGIC, 2, 2);
    short_pixels.bytes(art(0x8008, 2, 2)).bytes({1, 1, 1});
    CHECK(read_editor_dat(short_pixels.take()) == std::unexpected(EditorPictureError::TRUNCATED_PIXELS));
}

TEST_CASE("a .dat whose rle doesn't fill its picture exactly is refused", "[editor_picture]") {
    const auto packed = [](const Bytes& stream) {
        BytesBuilder file = dat(wh::assets::LAND_RLE_MAGIC, 2, 2);
        file.bytes(art(0xC008, 2, 2)).align4().bytes(stream);
        return read_editor_dat(file.take());
    };
    CHECK(packed({4, 1, 1, 1, 1, 0xFF, 0, 0}).has_value());
    const std::vector<Bytes> bad{
        {},                               // no code at all
        {4, 1, 1},                        // a run past the stream
        {5, 1, 1, 1, 1, 1, 0xFF, 0, 0},   // a run past the picture
        {4, 1, 1, 1, 1, 0xFF, 0},         // an end cut short
        {3, 1, 1, 1, 0xFF, 0, 0},         // the end before the picture is full
        {1, 1, 0xFF, 0, 1},               // a copy without its length
        {1, 1, 0xFF, 0, 2, 1, 0xFF, 0, 0},  // a copy from before the first pixel
        {1, 1, 0xFF, 0, 1, 4, 0xFF, 0, 0},  // a copy past the picture
    };
    for (const Bytes& stream : bad) {
        CHECK(packed(stream) == std::unexpected(EditorPictureError::BAD_COMPRESSION));
    }
}

TEST_CASE("a .dat the game reads wrongly is refused", "[editor_picture]") {
    const auto with_art = [](const Bytes& blob, std::uint32_t width = 2, std::uint32_t height = 1,
                             std::uint32_t magic = wh::assets::LAND_MAGIC) {
        BytesBuilder file = dat(magic, width, height);
        file.bytes(blob);
        return read_editor_dat(file.take());
    };
    const Bytes blob = art(0x8008, 2, 1);
    CHECK(with_art(Bytes(blob.begin(), blob.begin() + 9)) == std::unexpected(EditorPictureError::TRUNCATED_HEADER));
    CHECK(with_art(Bytes(blob.begin(), blob.begin() + 14)) == std::unexpected(EditorPictureError::TRUNCATED_HEADER));
    CHECK(with_art(Bytes(blob.begin(), blob.begin() + 18)) == std::unexpected(EditorPictureError::TRUNCATED_HEADER));
    CHECK(with_art(Bytes(blob.begin(), blob.begin() + 20)) == std::unexpected(EditorPictureError::TRUNCATED_HEADER));
    CHECK(with_art(art(0x0008, 2, 1)) == std::unexpected(EditorPictureError::NO_PALETTE));
    CHECK(with_art(art(0x8008, 2, 1, colours(256))) == std::unexpected(EditorPictureError::PALETTE_TOO_LARGE));
    CHECK(with_art(art(0x8008, 0, 1), 0, 1) == std::unexpected(EditorPictureError::EMPTY));

    Bytes large = art(0x8008, 8, 8);
    large.resize(large.size() + 64);
    BytesBuilder big = dat(wh::assets::LAND_MAGIC, 8, 8);
    big.bytes(large);
    CHECK(read_editor_dat(big.take(), 63) == std::unexpected(EditorPictureError::TOO_LARGE));

    CHECK(with_art(art(0x8008, 2, 1), 2, 1, wh::assets::LAND_RLE_MAGIC) ==
          std::unexpected(EditorPictureError::UNCOMPRESSED_RLE_LAND));
}
