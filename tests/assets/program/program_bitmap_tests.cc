// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::program_bitmap: a bitmap resource found through a made-up
// program's headers and resource tree, each place it can go wrong, and the
// BMP file header put ahead of its bytes.
#include <wh/assets/pictures/bmp.hh>
#include <wh/assets/program/program_bitmap.hh>

#include <support/program_file.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

using wh::assets::program_bitmap;
using wh::assets::ProgramError;

namespace {

using wh::assets::test::PROGRAM_OPTIONAL_AT;
using wh::assets::test::PROGRAM_PE32;
using wh::assets::test::PROGRAM_PE32_PLUS;
using wh::assets::test::PROGRAM_PE_AT;
using wh::assets::test::PROGRAM_SECTION_OFFSET;
using wh::assets::test::PROGRAM_SUBDIRECTORY;
using wh::assets::test::PROGRAM_TYPE_DIRECTORY;
using wh::assets::test::put_u16;
using wh::assets::test::put_u32;

constexpr std::uint32_t ICON_ID = 139;
const std::vector<std::uint8_t> DIB{1, 2, 3, 4, 5, 6, 7, 8};
const wh::assets::test::ProgramLayout LAYOUT{};
const std::uint32_t NAME_DIRECTORY = LAYOUT.name_directory(0);
const std::uint32_t DATA_ENTRY = LAYOUT.data_entry(0);
const std::uint32_t RESOURCE_SIZE_AT = wh::assets::test::program_directory_count_at(PROGRAM_PE32) + 4 + 20;
const std::uint32_t SECTION_OFFSET_AT =
    PROGRAM_OPTIONAL_AT + wh::assets::test::program_optional_size(PROGRAM_PE32) + 20;

wh::assets::test::Bytes program(std::span<const std::uint8_t> data, const wh::assets::test::ProgramMade& made = {}) {
    const std::vector<wh::assets::test::ProgramBitmap> bitmaps{{.id = ICON_ID, .bytes = {data.begin(), data.end()}}};
    return wh::assets::test::program_file(bitmaps, made);
}

}  // namespace

TEST_CASE("a bitmap resource is found by its id through the program's headers and resource tree", "[assets]") {
    const std::uint16_t format = GENERATE(PROGRAM_PE32, PROGRAM_PE32_PLUS);
    const bool named_entry = GENERATE(false, true);
    const auto bytes = program(DIB, {.format = format, .named_entry = named_entry});
    const auto found = program_bitmap(bytes, ICON_ID);
    REQUIRE(found.has_value());
    CHECK(std::vector(found->begin(), found->end()) == DIB);
    const wh::assets::test::ProgramLayout layout{.named_entry = named_entry};
    const std::vector<wh::assets::test::ProgramBitmap> one{{.id = ICON_ID, .bytes = DIB}};
    CHECK(found->data() == bytes.data() + PROGRAM_SECTION_OFFSET + layout.data(0, one));
    CHECK(program_bitmap(bytes, ICON_ID + 1).error() == ProgramError::NO_SUCH_RESOURCE);
}

TEST_CASE("a program whose headers don't read has no bitmap", "[assets]") {
    const auto good = program(DIB);
    CHECK(program_bitmap({}, ICON_ID).error() == ProgramError::NOT_PROGRAM);

    auto not_pe = good;
    not_pe[PROGRAM_PE_AT] = 'X';
    CHECK(program_bitmap(not_pe, ICON_ID).error() == ProgramError::NOT_PROGRAM);

    const std::vector<std::uint8_t> stub(good.begin(), good.begin() + 0x3C);
    CHECK(program_bitmap(stub, ICON_ID).error() == ProgramError::TRUNCATED_HEADER);

    // The stub pointing past the file.
    auto far_stub = good;
    put_u32(far_stub, 0x3C, 0xFFFFFFF0U);
    CHECK(program_bitmap(far_stub, ICON_ID).error() == ProgramError::NOT_PROGRAM);

    // Cut in the file header (at its count of sections, then its optional
    // header's size), the optional header, the directories' count, the
    // resource directory (at its address, then its size) and the section
    // table (at the section's address, its size, then its offset).
    const std::uint32_t table = PROGRAM_OPTIONAL_AT + wh::assets::test::program_optional_size(PROGRAM_PE32);
    const std::size_t cut = GENERATE_COPY(PROGRAM_PE_AT + 6, PROGRAM_PE_AT + 8, PROGRAM_OPTIONAL_AT + 1,
                                          PROGRAM_OPTIONAL_AT + 92, PROGRAM_OPTIONAL_AT + 110,
                                          PROGRAM_OPTIONAL_AT + 116, PROGRAM_OPTIONAL_AT + 120, table + 18, table + 22);
    CAPTURE(cut);
    const std::vector<std::uint8_t> short_header(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(cut));
    CHECK(program_bitmap(short_header, ICON_ID).error() == ProgramError::TRUNCATED_HEADER);
}

TEST_CASE("a program that is neither PE32 nor PE32+, or keeps no resources, has no bitmap", "[assets]") {
    auto rom = program(DIB);
    put_u16(rom, PROGRAM_OPTIONAL_AT, 0x107);
    CHECK(program_bitmap(rom, ICON_ID).error() == ProgramError::UNSUPPORTED_FORMAT);

    auto two_directories = program(DIB);
    put_u32(two_directories, PROGRAM_OPTIONAL_AT + 92, 2);
    CHECK(program_bitmap(two_directories, ICON_ID).error() == ProgramError::NO_RESOURCES);

    auto empty = program(DIB);
    put_u32(empty, RESOURCE_SIZE_AT, 0);
    CHECK(program_bitmap(empty, ICON_ID).error() == ProgramError::NO_RESOURCES);

    // The resources past the section, or ahead of it.
    const std::uint32_t address = GENERATE(0x9000U, 0x800U);
    auto elsewhere = program(DIB);
    put_u32(elsewhere, RESOURCE_SIZE_AT - 4, address);
    CHECK(program_bitmap(elsewhere, ICON_ID).error() == ProgramError::NO_RESOURCES);

    // The section says its bytes are past the file's end.
    auto past_end = program(DIB);
    put_u32(past_end, SECTION_OFFSET_AT, 0x10000);
    CHECK(program_bitmap(past_end, ICON_ID).error() == ProgramError::NO_RESOURCES);

    // A section table that runs past the file.
    auto many_sections = program(DIB);
    put_u16(many_sections, PROGRAM_PE_AT + 4 + 2, 0x400);
    CHECK(program_bitmap(many_sections, ICON_ID).error() == ProgramError::TRUNCATED_HEADER);
}

TEST_CASE("a resource tree that doesn't hold together has no bitmap", "[assets]") {
    const std::uint32_t root = PROGRAM_SECTION_OFFSET;

    auto no_bitmaps = program(DIB);
    put_u32(no_bitmaps, root + 16, 3);
    CHECK(program_bitmap(no_bitmaps, ICON_ID).error() == ProgramError::NO_SUCH_RESOURCE);

    // A type that is data, not a directory of ids.
    auto flat_type = program(DIB);
    put_u32(flat_type, root + 20, PROGRAM_TYPE_DIRECTORY);
    CHECK(program_bitmap(flat_type, ICON_ID).error() == ProgramError::BAD_RESOURCE_TREE);

    // Entries counted past the resources' end.
    auto counted_past = program(DIB);
    put_u16(counted_past, root + 14, 0x100);
    put_u32(counted_past, root + 16, 7);
    CHECK(program_bitmap(counted_past, ICON_ID).error() == ProgramError::BAD_RESOURCE_TREE);

    // A directory past the resources' end, or whose count of ids is cut by
    // it.
    const std::uint32_t tree_size =
        LAYOUT.data(1, std::vector<wh::assets::test::ProgramBitmap>{{.id = ICON_ID, .bytes = DIB}});
    const std::uint32_t directory = GENERATE_COPY(0x7000U, tree_size - 15);
    auto far_directory = program(DIB);
    put_u32(far_directory, root + 20, PROGRAM_SUBDIRECTORY | directory);
    CHECK(program_bitmap(far_directory, ICON_ID).error() == ProgramError::BAD_RESOURCE_TREE);

    // Eleven named entries ahead of the one id: the id's entry starts four
    // bytes before the resources' end, so its offset is past it.
    const std::vector<std::uint8_t> twelve(12, 0);
    const std::uint32_t twelve_size =
        LAYOUT.data(1, std::vector<wh::assets::test::ProgramBitmap>{{.id = ICON_ID, .bytes = twelve}});
    auto cut_entry = program(twelve);
    put_u16(cut_entry, root + 12, (twelve_size - 4 - 16) / 8);
    CHECK(program_bitmap(cut_entry, ICON_ID).error() == ProgramError::BAD_RESOURCE_TREE);

    // An id whose languages are none.
    auto no_language = program(DIB);
    put_u16(no_language, root + NAME_DIRECTORY + 14, 0);
    CHECK(program_bitmap(no_language, ICON_ID).error() == ProgramError::BAD_RESOURCE_TREE);

    // A language that is another directory, not the data.
    auto deeper = program(DIB);
    put_u32(deeper, root + NAME_DIRECTORY + 20, PROGRAM_SUBDIRECTORY | DATA_ENTRY);
    CHECK(program_bitmap(deeper, ICON_ID).error() == ProgramError::BAD_RESOURCE_TREE);

    // A data entry past the resources' end, or whose size is past it.
    const std::uint32_t entry = GENERATE_COPY(0x7000U, tree_size - 4);
    auto far_entry = program(DIB);
    put_u32(far_entry, root + NAME_DIRECTORY + 20, entry);
    CHECK(program_bitmap(far_entry, ICON_ID).error() == ProgramError::BAD_RESOURCE_TREE);

    auto far_data = program(DIB);
    put_u32(far_data, root + DATA_ENTRY, 0x9000);
    CHECK(program_bitmap(far_data, ICON_ID).error() == ProgramError::DATA_OUTSIDE_FILE);

    auto long_data = program(DIB);
    put_u32(long_data, root + DATA_ENTRY + 4, 0x1000);
    CHECK(program_bitmap(long_data, ICON_ID).error() == ProgramError::DATA_OUTSIDE_FILE);
}

TEST_CASE("a bitmap resource reads as a BMP file once its file header is put ahead of it", "[assets]") {
    // 2 x 2, 8 bits, two colours used: the table is 8 bytes, then the rows
    // of four bytes each, bottom row first.
    std::vector<std::uint8_t> dib(40, 0);
    put_u32(dib, 0, 40);
    put_u32(dib, 4, 2);
    put_u32(dib, 8, 2);
    put_u16(dib, 12, 1);
    put_u16(dib, 14, 8);
    put_u32(dib, 32, 2);
    for (const std::uint8_t byte :
         std::initializer_list<std::uint8_t>{0x00, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00}) {
        dib.push_back(byte);
    }

    for (const std::uint8_t byte : std::initializer_list<std::uint8_t>{0, 1, 0, 0, 1, 0, 0, 0}) {
        dib.push_back(byte);
    }

    const auto file = wh::assets::bmp_file_of(dib);
    REQUIRE(file.size() == wh::assets::BMP_FILE_HEADER_SIZE + dib.size());
    CHECK(file[0] == 'B');
    CHECK(file[1] == 'M');
    CHECK(file[2] == file.size());
    CHECK(file[10] == wh::assets::BMP_FILE_HEADER_SIZE + 40 + 8);
    const auto read = wh::assets::read_bmp(file, wh::assets::BmpReader::WA);
    REQUIRE(read.has_value());
    CHECK(read->width == 2);
    CHECK(read->pixels == std::vector<std::uint8_t>{1, 0, 0, 1});
    CHECK(read->colour_table.size() == 2);

    // With no count of colours used, an 8-bit picture's table is 256 long,
    // but the pixels never start past the bytes.
    put_u32(dib, 32, 0);
    CHECK(wh::assets::bmp_file_of(dib)[10] == wh::assets::BMP_FILE_HEADER_SIZE + dib.size());
    dib.resize(dib.size() + 1024);
    const auto whole_table = wh::assets::bmp_file_of(dib);
    CHECK(whole_table[10] == 0x36);
    CHECK(whole_table[11] == 0x04);

    // A 24-bit picture has no table.
    put_u16(dib, 14, 24);
    CHECK(wh::assets::bmp_file_of(dib)[10] == wh::assets::BMP_FILE_HEADER_SIZE + 40);

    // A 32-bit one with BI_BITFIELDS has its red, green and blue masks
    // between its info header and its pixels.
    put_u16(dib, 14, 32);
    put_u32(dib, 16, 3);
    CHECK(wh::assets::bmp_file_of(dib)[10] == wh::assets::BMP_FILE_HEADER_SIZE + 40 + 12);
    // Past a larger header, the masks are in it.
    put_u32(dib, 0, 56);
    CHECK(wh::assets::bmp_file_of(dib)[10] == wh::assets::BMP_FILE_HEADER_SIZE + 56);

    // Bytes too short for an info header, cut before its size, its bits a
    // pixel, its count of colours used, or its end: the pixels would start
    // past them.
    const std::size_t length = GENERATE(std::size_t{3}, std::size_t{4}, std::size_t{16}, std::size_t{36});
    CAPTURE(length);
    const std::vector<std::uint8_t> stub(dib.begin(), dib.begin() + static_cast<std::ptrdiff_t>(length));
    const auto short_file = wh::assets::bmp_file_of(stub);
    CHECK(short_file.size() == wh::assets::BMP_FILE_HEADER_SIZE + length);
    CHECK(short_file[10] == wh::assets::BMP_FILE_HEADER_SIZE + length);
}
