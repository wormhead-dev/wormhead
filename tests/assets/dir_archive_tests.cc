// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::DirArchive: the name hash, lookups with alternatives and case,
// record ranges, and every damaged table.
#include <wh/assets/dir_archive.hh>

#include <support/archive_builder.hh>
#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using wh::assets::ArchiveError;
using wh::assets::DirArchive;
using wh::assets::LookupError;
using wh::assets::test::archive_bytes;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

constexpr std::size_t HEADS_SIZE = std::size_t{1024} * 4;

DirArchive open(Bytes file) {
    auto archive = DirArchive::open(std::move(file));
    REQUIRE(archive.has_value());
    return std::move(*archive);
}

void check_open_error(Bytes file, ArchiveError error) {
    const auto archive = DirArchive::open(std::move(file));
    REQUIRE_FALSE(archive.has_value());
    CHECK(archive.error() == error);
}

// A table with no entries, `extra` bytes after the heads.
BytesBuilder empty_archive(std::size_t extra = 0) {
    BytesBuilder file;
    file.u32(wh::assets::DIR_MAGIC).u32(0).u32(12).u32(0).zeros(HEADS_SIZE + extra);
    file.patch_u32(4, static_cast<std::uint32_t>(file.size()));
    return file;
}

// Position in the file of the head of `bucket` in an empty_archive().
std::size_t head_at(std::uint16_t bucket) { return 12 + 4 + 4 * std::size_t{bucket}; }

}  // namespace

TEST_CASE("the name hash rotates ten bits and adds each byte", "[dir_archive]") {
    // Values from the retail archives' own bucket placement.
    CHECK(wh::assets::dir_name_hash("") == 0);
    CHECK(wh::assets::dir_name_hash("a") == 97);
    CHECK(wh::assets::dir_name_hash("masks.img") == 857);
    CHECK(wh::assets::dir_name_hash("wwalk.spr") == 942);
    CHECK(wh::assets::dir_name_hash("missile.spr") == 503);
    CHECK(wh::assets::dir_name_hash("\xFF\xFF\xFF\xFF") == 756);
}

TEST_CASE("a lookup finds a record in any case and returns its bytes", "[dir_archive]") {
    const DirArchive archive = open(archive_bytes({{"a.img", {1, 2, 3}}, {"masks.img", {9}}, {"wwalk.spr", {}}}));
    CHECK(archive.entries().size() == 3);
    // Records at 12 and 16 (aligned), the empty one at 20, the table after.
    CHECK(archive.table_offset() == 20);
    CHECK(archive.declared_size() == 20 + 4 + 4096 + 3 * 12 + 6 + 10 + 10);
    CHECK(archive.find("a.img")->offset == 12);
    const auto found = archive.find("MaSkS.IMG");
    REQUIRE(found.has_value());
    CHECK(found->name == "masks.img");
    CHECK(found->bucket == 857);
    CHECK(found->size == 1);
    const auto bytes = archive.record(*found);
    REQUIRE(bytes.has_value());
    CHECK(Bytes(bytes->begin(), bytes->end()) == Bytes{9});
    const auto empty = archive.find("wwalk.spr");
    REQUIRE(empty.has_value());
    CHECK(archive.record(*empty)->empty());
    CHECK(archive.find("missing.spr").error() == LookupError::NOT_FOUND);
}

TEST_CASE("entries list bucket by bucket, each chain in link order", "[dir_archive]") {
    // "a" hashes to 97; "masks.img" to 857.
    const DirArchive archive = open(archive_bytes({{"masks.img", {}}, {"a", {}}, {"a", {5}}}));
    REQUIRE(archive.entries().size() == 3);
    CHECK(archive.entries()[0].name == "a");
    CHECK(archive.entries()[0].size == 0);
    CHECK(archive.entries()[1].name == "a");
    CHECK(archive.entries()[2].name == "masks.img");
    // The first match in its chain wins.
    CHECK(archive.find("a")->size == 0);
}

TEST_CASE("alternatives are tried in order", "[dir_archive]") {
    const DirArchive archive = open(archive_bytes({{"b.spr", {1}}, {"c.spr", {2, 2}}}));
    CHECK(archive.find("x.spr|C.SPR|b.spr")->name == "c.spr");
    CHECK(archive.find("|b.spr")->name == "b.spr");
    CHECK(archive.find("x.spr|y.spr").error() == LookupError::NOT_FOUND);
    CHECK(archive.find("b.spr|").has_value());
}

TEST_CASE("a lookup stops at a NUL and refuses over 255 bytes from the current alternative", "[dir_archive]") {
    const DirArchive archive = open(archive_bytes({{"b.spr", {1}}}));
    using namespace std::string_view_literals;
    CHECK(archive.find("b.spr\0zzz"sv).has_value());
    CHECK(archive.find(std::string(255, 'q')).error() == LookupError::NOT_FOUND);
    CHECK(archive.find(std::string(256, 'q')).error() == LookupError::NAME_TOO_LONG);
    // strcpy_s copies the whole rest of the string, so a long later
    // alternative fails the lookup before the first is tried.
    CHECK(archive.find("b.spr|" + std::string(250, 'q')).error() == LookupError::NAME_TOO_LONG);
    CHECK(archive.find(std::string(300, 'q') + "|b.spr").error() == LookupError::NAME_TOO_LONG);
    CHECK(archive.find("q|" + std::string(240, 'q') + "|b.spr")->name == "b.spr");
}

TEST_CASE("a name stored with capitals is never found", "[dir_archive]") {
    const DirArchive archive = open(archive_bytes({{"Upper.img", {1}}}));
    CHECK(archive.entries()[0].name == "Upper.img");
    CHECK(archive.find("Upper.img").error() == LookupError::NOT_FOUND);
}

TEST_CASE("bytes past the declared size are not part of the table", "[dir_archive]") {
    Bytes file = archive_bytes({{"b.spr", {1}}});
    file.insert(file.end(), {0xAA, 0xBB});
    CHECK(open(file).find("b.spr").has_value());
    CHECK(open(empty_archive(5).take()).entries().empty());
}

TEST_CASE("a record outside the file fails", "[dir_archive]") {
    Bytes file = archive_bytes({{"b.spr", {1, 2}}});
    const DirArchive archive = open(file);
    DirArchive::Entry entry = *archive.find("b.spr");
    entry.size = static_cast<std::uint32_t>(file.size());
    CHECK(archive.record(entry).error() == wh::assets::RecordError::OUTSIDE_FILE);
    entry.offset = 0xFFFFFFFF;
    entry.size = 2;
    CHECK(archive.record(entry).error() == wh::assets::RecordError::OUTSIDE_FILE);
}

TEST_CASE("a damaged header or table fails to open", "[dir_archive]") {
    check_open_error({}, ArchiveError::TRUNCATED_HEADER);
    check_open_error(BytesBuilder().u32(wh::assets::DIR_MAGIC).u16(0).take(), ArchiveError::TRUNCATED_HEADER);
    check_open_error(BytesBuilder().u32(wh::assets::DIR_MAGIC).u32(0).u16(0).take(), ArchiveError::TRUNCATED_HEADER);
    check_open_error(empty_archive().patch_u32(0, 0x1A474D49).take(), ArchiveError::BAD_MAGIC);
    check_open_error(empty_archive().patch_u32(4, 100000).take(), ArchiveError::TABLE_OUT_OF_FILE);
    check_open_error(empty_archive().patch_u32(8, 0xFFFFFFFF).take(), ArchiveError::TABLE_OUT_OF_FILE);
    check_open_error(empty_archive().patch_u32(4, 12 + 4 + HEADS_SIZE - 1).take(), ArchiveError::TABLE_TOO_SMALL);
}

TEST_CASE("links outside the entries, unterminated names and loops fail to open", "[dir_archive]") {
    // A link into the heads.
    check_open_error(empty_archive(32).patch_u32(head_at(3), 8).take(), ArchiveError::ENTRY_OUT_OF_TABLE);
    // A link whose entry would not fit.
    check_open_error(empty_archive(12).patch_u32(head_at(3), 4 + HEADS_SIZE).take(), ArchiveError::ENTRY_OUT_OF_TABLE);
    // An entry whose name runs to the end.
    BytesBuilder unterminated = empty_archive();
    unterminated.u32(0).u32(0).u32(0).text("abc");
    unterminated.patch_u32(4, static_cast<std::uint32_t>(unterminated.size())).patch_u32(head_at(5), 4 + HEADS_SIZE);
    check_open_error(unterminated.take(), ArchiveError::UNTERMINATED_NAME);
    // An entry linking to itself.
    BytesBuilder loop = empty_archive();
    loop.u32(4 + HEADS_SIZE).u32(0).u32(0).text("a").u8(0);
    loop.patch_u32(4, static_cast<std::uint32_t>(loop.size())).patch_u32(head_at(97), 4 + HEADS_SIZE);
    check_open_error(loop.take(), ArchiveError::ENTRY_REACHED_TWICE);
    // Two buckets sharing one entry.
    BytesBuilder shared = empty_archive();
    shared.u32(0).u32(0).u32(0).text("a").u8(0);
    shared.patch_u32(4, static_cast<std::uint32_t>(shared.size()));
    shared.patch_u32(head_at(1), 4 + HEADS_SIZE).patch_u32(head_at(2), 4 + HEADS_SIZE);
    check_open_error(shared.take(), ArchiveError::ENTRY_REACHED_TWICE);
}
