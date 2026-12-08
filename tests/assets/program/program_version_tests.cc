// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::program_version: a made-up program's file version, read from
// the VS_VERSION_INFO block of its version resource, and each part of the
// block that can be wrong.
#include <wh/assets/program/program_version.hh>

#include <support/program_file.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::assets::program_version;
using wh::assets::ProgramError;
using wh::assets::ProgramVersion;
using wh::assets::test::Bytes;
using wh::assets::test::put_u16;
using wh::assets::test::put_u32;

namespace {

using wh::assets::test::PROGRAM_FIXED_INFO_AT;
using wh::assets::test::PROGRAM_FIXED_INFO_SIGNATURE;
using wh::assets::test::PROGRAM_FIXED_INFO_SIZE;
using wh::assets::test::PROGRAM_VERSION_KEY;
using wh::assets::test::PROGRAM_VERSION_KEY_AT;

// A made-up file version, 3.8.1.2.
constexpr std::uint32_t FILE_VERSION_HIGH = 0x00030008U;
constexpr std::uint32_t FILE_VERSION_LOW = 0x00010002U;

Bytes version_info() { return wh::assets::test::program_version_info(FILE_VERSION_HIGH, FILE_VERSION_LOW); }

Bytes program(const Bytes& info, std::uint32_t id = wh::assets::VERSION_RESOURCE_ID) {
    return wh::assets::test::program_with_version(info, id);
}

}  // namespace

TEST_CASE("a program's file version is the fixed file info's, not its product version", "[assets]") {
    const auto version = program_version(program(version_info()));
    REQUIRE(version.has_value());
    CHECK(*version == ProgramVersion{.major = 3, .minor = 8, .build = 1, .revision = 2});
}

TEST_CASE("a program without a version resource has no version", "[assets]") {
    CHECK(program_version({}).error() == ProgramError::NOT_PROGRAM);
    // Its version under another id, and a bitmap of id 1 in place of it.
    CHECK(program_version(program(version_info(), 2)).error() == ProgramError::NO_SUCH_RESOURCE);
    const std::vector<wh::assets::test::ProgramBitmap> bitmap{{.id = 1, .bytes = version_info()}};
    CHECK(program_version(wh::assets::test::program_file(bitmap)).error() == ProgramError::NO_SUCH_RESOURCE);
}

TEST_CASE("a version resource that isn't a VS_VERSION_INFO with its fixed file info has no version", "[assets]") {
    // Cut short of the fixed file info's end.
    Bytes cut = version_info();
    cut.resize(PROGRAM_FIXED_INFO_AT + PROGRAM_FIXED_INFO_SIZE - 1);
    CHECK(program_version(program(cut)).error() == ProgramError::BAD_VERSION_INFO);

    // A value too short to be the fixed file info.
    Bytes short_value = version_info();
    put_u16(short_value, 2, PROGRAM_FIXED_INFO_SIZE - 1);
    CHECK(program_version(program(short_value)).error() == ProgramError::BAD_VERSION_INFO);

    // Another key, and the key run on past its terminator.
    Bytes other_key = version_info();
    put_u16(other_key, PROGRAM_VERSION_KEY_AT, 'X');
    CHECK(program_version(program(other_key)).error() == ProgramError::BAD_VERSION_INFO);
    Bytes unterminated = version_info();
    put_u16(unterminated, PROGRAM_VERSION_KEY_AT + (PROGRAM_VERSION_KEY.size() * 2), 'X');
    CHECK(program_version(program(unterminated)).error() == ProgramError::BAD_VERSION_INFO);

    // A fixed file info with another signature.
    Bytes unsigned_info = version_info();
    put_u32(unsigned_info, PROGRAM_FIXED_INFO_AT, PROGRAM_FIXED_INFO_SIGNATURE + 1);
    CHECK(program_version(program(unsigned_info)).error() == ProgramError::BAD_VERSION_INFO);
}
