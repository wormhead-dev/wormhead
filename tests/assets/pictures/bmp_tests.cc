// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::bmp: both readers on plain 8-bit files, WA's 1-bit, 4-bit and
// run-length decoders, its colour table rule, every refusal, and the remap.
#include <wh/assets/pictures/bmp.hh>

#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

using wh::assets::BmpError;
using wh::assets::BmpPicture;
using wh::assets::BmpReader;
using wh::assets::Rgb;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

struct BmpFile {
    std::int32_t width = 1;
    std::int32_t height = 1;
    std::uint16_t bits = 8;
    std::uint32_t colours = 256;              // entries written; colour i is (i, i, i)
    std::optional<std::uint32_t> colours_used{};  // biClrUsed; `colours` when not given
    std::uint32_t compression = 0;
    std::uint32_t info_size = 40;
    std::uint16_t planes = 1;
    std::optional<std::uint32_t> pixel_offset{};
    std::vector<std::vector<std::uint8_t>> rows{};  // top row first, padded to 4 here
    std::optional<Bytes> raw_pixels{};            // written as they are instead

    [[nodiscard]] Bytes build() const {
        Bytes body;

        if (raw_pixels) {
            body = *raw_pixels;
        } else {
            for (const auto& row : std::views::reverse(rows)) {
                body.insert(body.end(), row.begin(), row.end());
                body.resize((body.size() + 3) & ~std::size_t{3});
            }
        }

        BytesBuilder info;
        info.u32(info_size).u32(static_cast<std::uint32_t>(width)).u32(static_cast<std::uint32_t>(height));
        info.u16(planes).u16(bits).u32(compression).u32(static_cast<std::uint32_t>(body.size())).u32(0).u32(0);
        info.u32(colours_used.value_or(colours)).u32(0).zeros(info_size > 40 ? info_size - 40 : 0);
        const auto table_end = static_cast<std::uint32_t>(14 + info.size() + (std::size_t{4} * colours));
        BytesBuilder file;
        file.text("BM")
            .u32(static_cast<std::uint32_t>(table_end + body.size()))
            .u32(0)
            .u32(pixel_offset.value_or(table_end));
        file.bytes(info.get());

        for (std::uint32_t index = 0; index < colours; ++index) {
            const auto level = static_cast<std::uint8_t>(index);
            file.u8(level).u8(level).u8(level).u8(0);
        }

        file.bytes(body);
        return file.take();
    }
};

BmpPicture read(const Bytes& file, BmpReader reader) {
    auto picture = wh::assets::read_bmp(file, reader);
    REQUIRE(picture.has_value());
    return std::move(*picture);
}

BmpError error_of(const Bytes& file, BmpReader reader) {
    const auto picture = wh::assets::read_bmp(file, reader);
    REQUIRE_FALSE(picture.has_value());
    return picture.error();
}

std::array<Rgb, 256> greys() {
    std::array<Rgb, 256> palette{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        const auto level = static_cast<std::uint8_t>(index);
        palette[index] = Rgb{level, level, level};
    }

    return palette;
}

}  // namespace

TEST_CASE("both readers give an 8-bit file's rows top first", "[bmp]") {
    const Bytes file = BmpFile{.width = 3, .height = 2, .rows = {{1, 2, 3}, {4, 5, 6}}}.build();

    for (const auto reader : {BmpReader::WINDOWS, BmpReader::WA}) {
        const BmpPicture picture = read(file, reader);
        CHECK(picture.width == 3);
        CHECK(picture.height == 2);
        CHECK(picture.source_bits == 8);
        CHECK(picture.pixels == Bytes{1, 2, 3, 4, 5, 6});
        CHECK(picture.colour_table.size() == 256);
        CHECK(picture.colour_table[200] == Rgb{200, 200, 200});
        CHECK(picture.trailing_bytes == 0);
    }

    Bytes padded = file;
    padded.push_back(0);
    padded.push_back(0);
    CHECK(read(padded, BmpReader::WINDOWS).trailing_bytes == 2);
}

TEST_CASE("Windows gives each pixel the first colour-table entry of its colour", "[bmp]") {
    Bytes file = BmpFile{.width = 3, .height = 2, .rows = {{1, 2, 3}, {4, 5, 6}}}.build();
    // Entry 5 becomes entry 2's colour, entry 6 entry 1's with another fourth byte.
    constexpr std::size_t ENTRY_5 = 54 + (std::size_t{5} * 4);
    constexpr std::size_t ENTRY_6 = 54 + (std::size_t{6} * 4);
    file[ENTRY_5] = 2;
    file[ENTRY_5 + 1] = 2;
    file[ENTRY_5 + 2] = 2;
    file[ENTRY_6] = 1;
    file[ENTRY_6 + 1] = 1;
    file[ENTRY_6 + 2] = 1;
    file[ENTRY_6 + 3] = 9;
    CHECK(read(file, BmpReader::WINDOWS).pixels == Bytes{1, 2, 3, 4, 2, 1});
    CHECK(read(file, BmpReader::WA).pixels == Bytes{1, 2, 3, 4, 5, 6});
    // A pixel past a short table: Windows' answer is not settled.
    const Bytes past = BmpFile{.colours = 4, .rows = {{5}}}.build();
    CHECK(error_of(past, BmpReader::WINDOWS) == BmpError::PIXEL_PAST_COLOUR_TABLE);
    CHECK(read(past, BmpReader::WA).pixels == Bytes{5});
}

TEST_CASE("a short colour table is only what the file holds", "[bmp]") {
    const BmpPicture picture = read(BmpFile{.colours = 255, .rows = {{7}}}.build(), BmpReader::WA);
    CHECK(picture.colour_table.size() == 255);
    CHECK(picture.colour_table[254] == Rgb{254, 254, 254});
}

TEST_CASE("WA's reader takes the colour table from offset 54 whatever the header's size", "[bmp]") {
    // A 108-byte header: the table really starts at 122, WA reads it at 54.
    const Bytes file = BmpFile{.info_size = 108, .rows = {{0}}}.build();
    const BmpPicture wa = read(file, BmpReader::WA);
    CHECK(wa.colour_table_at_54);
    // 68 header bytes (17 entries) come first, then the real table.
    CHECK(wa.colour_table[18] == Rgb{1, 1, 1});
    const BmpPicture windows = read(file, BmpReader::WINDOWS);
    CHECK(windows.colour_table[18] == Rgb{18, 18, 18});
}

TEST_CASE("WA's reader decodes 1-bit and 4-bit pixels as the index itself", "[bmp]") {
    const BmpPicture one =
        read(BmpFile{.width = 8, .bits = 1, .colours = 2, .raw_pixels = Bytes{0xA5, 0, 0, 0}}.build(), BmpReader::WA);
    CHECK(one.pixels == Bytes{1, 0, 1, 0, 0, 1, 0, 1});
    CHECK(one.source_bits == 1);
    const BmpPicture four = read(
        BmpFile{.width = 3, .bits = 4, .colours = 16, .raw_pixels = Bytes{0x12, 0x30, 0, 0}}.build(), BmpReader::WA);
    CHECK(four.pixels == Bytes{1, 2, 3});
}

TEST_CASE("WA's reader decodes run-length files", "[bmp]") {
    // A run, a literal with its pad byte, end of row; a literal, end of picture.
    const Bytes codes{2, 9, 0, 3, 1, 2, 3, 0, 0, 0, 0, 5, 4, 5, 6, 7, 8, 0, 0, 1};
    const BmpPicture rle8 =
        read(BmpFile{.width = 5, .height = 2, .compression = 1, .raw_pixels = codes}.build(), BmpReader::WA);
    CHECK(rle8.pixels == Bytes{4, 5, 6, 7, 8, 9, 9, 1, 2, 3});
    CHECK_FALSE(rle8.compression_read_as_rle);

    const BmpPicture bitfields =
        read(BmpFile{.width = 5, .height = 2, .compression = 3, .raw_pixels = codes}.build(), BmpReader::WA);
    CHECK(bitfields.compression_read_as_rle);
    CHECK(bitfields.pixels == rle8.pixels);

    // RLE4: two rows of 3; the second row's unset pixel keeps the first row's.
    const Bytes rle4_codes{3, 0x12, 0, 0, 2, 0x45, 0, 1};
    const BmpPicture rle4 = read(
        BmpFile{.width = 3, .height = 2, .bits = 4, .colours = 16, .compression = 2, .raw_pixels = rle4_codes}.build(),
        BmpReader::WA);
    CHECK(rle4.pixels == Bytes{4, 5, 1, 1, 2, 1});
}

TEST_CASE("run-length data past the picture is refused", "[bmp]") {
    CHECK(error_of(BmpFile{.width = 2, .compression = 1, .raw_pixels = Bytes{3, 1, 0, 1}}.build(), BmpReader::WA) ==
          BmpError::RLE_RUN_PAST_ROW);
    CHECK(error_of(BmpFile{.width = 2, .height = 2, .compression = 1, .raw_pixels = Bytes{2, 1, 0, 2, 5, 5}}.build(),
                   BmpReader::WA) == BmpError::UNWRITTEN_PIXELS);
    CHECK(error_of(BmpFile{.width = 2, .compression = 1, .raw_pixels = Bytes{2, 1, 0}}.build(), BmpReader::WA) ==
          BmpError::TRUNCATED_PIXELS);
    CHECK(error_of(BmpFile{.width = 2, .height = 2, .compression = 1, .raw_pixels = Bytes{2, 1, 0, 0}}.build(),
                   BmpReader::WA) == BmpError::TRUNCATED_PIXELS);
    // Far more pixels than codes can set.
    CHECK(error_of(BmpFile{.width = 4000, .height = 4000, .compression = 1, .raw_pixels = Bytes{0, 1}}.build(),
                   BmpReader::WA) == BmpError::UNWRITTEN_PIXELS);
}

TEST_CASE("the delta code ends the picture", "[bmp]") {
    const BmpPicture picture =
        read(BmpFile{.width = 2, .compression = 1, .raw_pixels = Bytes{2, 7, 0, 2, 1, 1}}.build(), BmpReader::WA);
    CHECK(picture.rle_delta_ends_picture);
    CHECK(picture.pixels == Bytes{7, 7});
}

TEST_CASE("each reader refuses what it cannot read safely", "[bmp]") {
    const Bytes good = BmpFile{.rows = {{0}}}.build();
    Bytes not_bmp = good;
    not_bmp[0] = 'X';
    CHECK(error_of(not_bmp, BmpReader::WA) == BmpError::NOT_BMP);
    CHECK(error_of(Bytes(good.begin(), good.begin() + 53), BmpReader::WINDOWS) == BmpError::TRUNCATED_HEADER);
    CHECK(error_of(BmpFile{.info_size = 12, .rows = {{0}}}.build(), BmpReader::WA) == BmpError::UNSUPPORTED_HEADER);
    CHECK(error_of(BmpFile{.info_size = 52, .rows = {{0}}}.build(), BmpReader::WINDOWS) ==
          BmpError::UNSUPPORTED_HEADER);
    CHECK(read(BmpFile{.info_size = 52, .rows = {{0}}}.build(), BmpReader::WA).colour_table_at_54);

    const Bytes one_bit = BmpFile{.width = 8, .bits = 1, .colours = 2, .raw_pixels = Bytes{0, 0, 0, 0}}.build();
    CHECK(error_of(one_bit, BmpReader::WINDOWS) == BmpError::NOT_8_BIT);
    const Bytes true_colour =
        BmpFile{.bits = 24, .colours = 0, .colours_used = 0U, .raw_pixels = Bytes{0, 0, 0, 0}}.build();
    CHECK(error_of(true_colour, BmpReader::WA) == BmpError::NOT_PALETTED);
    CHECK(error_of(BmpFile{.bits = 16, .colours = 0, .colours_used = 0U, .raw_pixels = Bytes{0, 0, 0, 0}}.build(),
                   BmpReader::WA) == BmpError::UNSUPPORTED_BIT_DEPTH);
    CHECK(error_of(BmpFile{.compression = 1, .raw_pixels = Bytes{1, 0, 0, 1}}.build(), BmpReader::WINDOWS) ==
          BmpError::UNSUPPORTED_COMPRESSION);

    for (const auto reader : {BmpReader::WINDOWS, BmpReader::WA}) {
        CHECK(error_of(BmpFile{.height = -1, .raw_pixels = Bytes{0, 0, 0, 0}}.build(), reader) ==
              BmpError::TOP_DOWN_UNSUPPORTED);
        CHECK(error_of(BmpFile{.width = 0, .raw_pixels = Bytes{}}.build(), reader) == BmpError::EMPTY_IMAGE);
        CHECK(error_of(BmpFile{.colours = 257, .rows = {{0}}}.build(), reader) == BmpError::TOO_MANY_COLOURS);
        CHECK(error_of(BmpFile{.width = 4, .height = 2, .raw_pixels = Bytes{0, 0, 0, 0}}.build(), reader) ==
              BmpError::TRUNCATED_PIXELS);
    }

    Bytes short_table = BmpFile{.rows = {{0}}}.build();
    short_table.resize(54 + 100);
    CHECK(error_of(short_table, BmpReader::WA) == BmpError::TRUNCATED_HEADER);
}

TEST_CASE("the remap keeps a picture already in the screen palette", "[bmp]") {
    const BmpPicture picture = read(BmpFile{.width = 2, .rows = {{3, 250}}}.build(), BmpReader::WA);
    const auto palette = greys();
    CHECK_FALSE(wh::assets::remap_table(picture.colour_table, palette).has_value());
    CHECK(wh::assets::remap_pixels(picture, palette) == picture.pixels);
}

TEST_CASE("the remap picks the first nearest colour by |dR| + 1.2|dG| + 0.8|dB|", "[bmp]") {
    std::array<Rgb, 256> target{};
    target.fill(Rgb{20, 20, 20});
    target[0] = Rgb{10, 10, 10};
    const auto table = wh::assets::remap_table(greys(), target);
    REQUIRE(table.has_value());
    CHECK(table.value()[0] == 0);    // 30 against 60
    CHECK(table.value()[255] == 1);  // 705 against 735, and 1 is the first of the equal ones

    // Blue weighs least: from (0, 10, 0), (0, 0, 13) is 22 away and (12, 0, 0) 24.
    target.fill(Rgb{255, 255, 255});
    target[5] = Rgb{12, 0, 0};   // 12 + 12 = 24
    target[6] = Rgb{0, 0, 13};   // 12 + 10.4 = 22
    const std::array<Rgb, 1> source{{{0, 10, 0}}};
    CHECK(wh::assets::remap_table(source, target).value()[0] == 6);

    BmpPicture short_table = read(BmpFile{.colours = 2, .rows = {{1}}}.build(), BmpReader::WA);
    CHECK(wh::assets::remap_pixels(short_table, greys()).has_value());
    short_table.pixels[0] = 2;
    CHECK(wh::assets::remap_pixels(short_table, greys()).error() == wh::assets::RemapError::UNINITIALISED_COLOUR_USED);
}

TEST_CASE("WA's RLE4 decoder: literals, the delta code, cuts, overruns and unset columns", "[bmp]") {
    const auto rle4 = [](std::int32_t width, std::int32_t height, Bytes codes) {
        return BmpFile{.width = width,
                       .height = height,
                       .bits = 4,
                       .colours = 16,
                       .compression = 2,
                       .raw_pixels = std::move(codes)}
            .build();
    };
    // A literal of 5 (3 bytes and a pad byte) and one of 3 (2 bytes, no pad).
    CHECK(read(rle4(8, 1, {0, 5, 0x12, 0x34, 0x50, 0, 0, 3, 0x67, 0x80, 0, 1}), BmpReader::WA).pixels ==
          Bytes{1, 2, 3, 4, 5, 6, 7, 8});
    // The delta code returns before its row is copied, so that row stays unset.
    CHECK(error_of(rle4(2, 2, {2, 0x11, 0, 0, 0, 2}), BmpReader::WA) == BmpError::UNWRITTEN_PIXELS);
    CHECK(error_of(rle4(2, 1, {2}), BmpReader::WA) == BmpError::TRUNCATED_PIXELS);               // inside a code
    CHECK(error_of(rle4(2, 2, {2, 0x11, 0, 0}), BmpReader::WA) == BmpError::TRUNCATED_PIXELS);   // before a code
    CHECK(error_of(rle4(8, 1, {0, 5, 0x12}), BmpReader::WA) == BmpError::TRUNCATED_PIXELS);      // inside a literal
    // Past the 4 * width + 28 scratch row: a run, then a literal.
    CHECK(error_of(rle4(1, 1, {33, 0x11, 0, 1}), BmpReader::WA) == BmpError::RLE_RUN_PAST_ROW);
    Bytes long_literal{0, 33};
    long_literal.insert(long_literal.end(), 17, 0x11);
    long_literal.insert(long_literal.end(), {0, 0, 1});
    CHECK(error_of(rle4(1, 1, long_literal), BmpReader::WA) == BmpError::RLE_RUN_PAST_ROW);
    // A column no row sets.
    CHECK(error_of(rle4(2, 1, {1, 0x10, 0, 1}), BmpReader::WA) == BmpError::UNWRITTEN_PIXELS);
    // Every row ended by 00 00 and no end of picture.
    CHECK(read(rle4(1, 2, {1, 0x10, 0, 0, 1, 0x20, 0, 0}), BmpReader::WA).pixels == Bytes{2, 1});
}

TEST_CASE("WA's RLE8 decoder: even literals, overruns, cuts, no end code", "[bmp]") {
    const auto rle8 = [](std::int32_t width, std::int32_t height, Bytes codes) {
        return BmpFile{.width = width, .height = height, .compression = 1, .raw_pixels = std::move(codes)}.build();
    };
    CHECK(read(rle8(4, 1, {0, 4, 1, 2, 3, 4, 0, 1}), BmpReader::WA).pixels == Bytes{1, 2, 3, 4});
    CHECK(error_of(rle8(3, 1, {0, 5, 1, 2, 3, 4, 5, 0}), BmpReader::WA) == BmpError::RLE_RUN_PAST_ROW);
    CHECK(error_of(rle8(8, 1, {0, 6, 1, 2}), BmpReader::WA) == BmpError::TRUNCATED_PIXELS);
    CHECK(read(rle8(1, 2, {1, 7, 0, 0, 1, 8, 0, 0}), BmpReader::WA).pixels == Bytes{8, 7});
}

TEST_CASE("the headers' other refusals and defaults", "[bmp]") {
    CHECK(error_of(Bytes{'B'}, BmpReader::WINDOWS) == BmpError::NOT_BMP);
    Bytes not_bm = BmpFile{.rows = {{0}}}.build();
    not_bm[1] = 'X';
    CHECK(error_of(not_bm, BmpReader::WA) == BmpError::NOT_BMP);
    CHECK(error_of(BmpFile{.planes = 2, .rows = {{0}}}.build(), BmpReader::WINDOWS) == BmpError::UNSUPPORTED_HEADER);

    for (const auto reader : {BmpReader::WINDOWS, BmpReader::WA}) {
        CHECK(error_of(BmpFile{.height = 0, .raw_pixels = Bytes{}}.build(), reader) == BmpError::EMPTY_IMAGE);
    }

    // biClrUsed 0: 256 entries for Windows, 1 << bits for WA.
    const Bytes every_colour = BmpFile{.colours = 256, .colours_used = 0U, .rows = {{9}}}.build();
    CHECK(read(every_colour, BmpReader::WINDOWS).colour_table.size() == 256);
    CHECK(read(every_colour, BmpReader::WA).colour_table.size() == 256);
    Bytes short_table = BmpFile{.rows = {{0}}}.build();
    short_table.resize(54 + 100);
    CHECK(error_of(short_table, BmpReader::WINDOWS) == BmpError::TRUNCATED_HEADER);
    // bfOffBits 0: Windows reads the pixels right after the table.
    CHECK(read(BmpFile{.pixel_offset = 0U, .rows = {{5}}}.build(), BmpReader::WINDOWS).pixels == Bytes{5});
}

TEST_CASE("WA's reader: colour counts, depths, offsets and lengths", "[bmp]") {
    // A count with bit 31 set copies no colours.
    CHECK(read(BmpFile{.colours = 0, .colours_used = 0x80000000U, .rows = {{3}}}.build(), BmpReader::WA)
              .colour_table.empty());
    CHECK(error_of(BmpFile{.bits = 32, .colours = 0, .colours_used = 0U, .raw_pixels = Bytes{0, 0, 0, 0}}.build(),
                   BmpReader::WA) == BmpError::NOT_PALETTED);
    CHECK(error_of(BmpFile{.pixel_offset = 10000U, .rows = {{0}}}.build(), BmpReader::WA) ==
          BmpError::TRUNCATED_PIXELS);
    // A 1-bit file is never run-length decoded, whatever its compression says.
    CHECK(
        read(BmpFile{.width = 8, .bits = 1, .colours = 2, .compression = 1, .raw_pixels = Bytes{0xA5, 0, 0, 0}}.build(),
             BmpReader::WA)
            .pixels == Bytes{1, 0, 1, 0, 0, 1, 0, 1});
    CHECK(error_of(BmpFile{.width = 100, .height = 100, .raw_pixels = Bytes{1}}.build(), BmpReader::WA) ==
          BmpError::TRUNCATED_PIXELS);
    Bytes trailing = BmpFile{.rows = {{0}}}.build();
    trailing.push_back(1);
    trailing.push_back(2);
    CHECK(read(trailing, BmpReader::WA).trailing_bytes == 2);
    // Past this library's pixel limit, with codes enough to pass the count check.
    const Bytes codes(131200, 0);
    CHECK(error_of(BmpFile{.width = 4097, .height = 4096, .compression = 1, .raw_pixels = codes}.build(),
                   BmpReader::WA) == BmpError::TOO_LARGE);
}
