// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::program_resource: a resource found by its type and its id in
// a made-up program, as a view into the program's bytes. The walk's ways to
// go wrong are in program_bitmap_tests.cc, through the bitmap reader.
#include <wh/assets/program/program_resource.hh>

#include <support/program_file.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using wh::assets::program_resource;
using wh::assets::ProgramError;

namespace {

constexpr std::uint32_t OTHER_TYPE = 10;  // RT_RCDATA
constexpr std::uint32_t ID = 139;
const std::vector<std::uint8_t> DATA{9, 8, 7, 6, 5};

}  // namespace

TEST_CASE("a resource is found by its type and its id, as a view into the program", "[assets]") {
    const std::vector<wh::assets::test::ProgramBitmap> resources{{.id = ID, .bytes = DATA}};
    const auto bytes = wh::assets::test::program_file(resources, {.type = OTHER_TYPE});
    const auto found = program_resource(bytes, OTHER_TYPE, ID);
    REQUIRE(found.has_value());
    CHECK(std::vector(found->begin(), found->end()) == DATA);
    CHECK(found->data() >= bytes.data());
    CHECK(found->data() + found->size() <= bytes.data() + bytes.size());

    // The same id under another type, and another id of the same type.
    CHECK(program_resource(bytes, wh::assets::test::PROGRAM_BITMAP_TYPE, ID).error() == ProgramError::NO_SUCH_RESOURCE);
    CHECK(program_resource(bytes, OTHER_TYPE, ID + 1).error() == ProgramError::NO_SUCH_RESOURCE);
}

TEST_CASE("a resource is found by its type's name, letters in either case", "[assets]") {
    const std::vector<wh::assets::test::ProgramBitmap> resources{{.id = ID, .bytes = DATA}};
    const auto bytes = wh::assets::test::program_file(resources, {.type_name = "SCHEMES"});
    const auto found = program_resource(bytes, "SCHEMES", ID);
    REQUIRE(found.has_value());
    CHECK(std::vector(found->begin(), found->end()) == DATA);
    CHECK(program_resource(bytes, "Schemes", ID).has_value());

    // Another name, a longer one, one past the ASCII letters, and the type's
    // place asked by number.
    CHECK(program_resource(bytes, "SCHEMEZ", ID).error() == ProgramError::NO_SUCH_RESOURCE);
    CHECK(program_resource(bytes, "SCHEMESX", ID).error() == ProgramError::NO_SUCH_RESOURCE);
    CHECK(program_resource(bytes, OTHER_TYPE, ID).error() == ProgramError::NO_SUCH_RESOURCE);
    CHECK(program_resource(bytes, "SCHEMES", ID + 1).error() == ProgramError::NO_SUCH_RESOURCE);

    // A program whose types are all numbered has no named type.
    const auto numbered = wh::assets::test::program_file(resources, {.type = OTHER_TYPE});
    CHECK(program_resource(numbered, "SCHEMES", ID).error() == ProgramError::NO_SUCH_RESOURCE);
}

TEST_CASE("a type's name must be a string inside the resource tree", "[assets]") {
    using wh::assets::test::put_u16;
    using wh::assets::test::put_u32;
    constexpr std::uint32_t TREE = wh::assets::test::PROGRAM_SECTION_OFFSET;
    constexpr std::uint32_t NAME_ENTRY = TREE + 16;
    constexpr std::uint32_t NAMED = 0x80000000U;
    const std::vector<wh::assets::test::ProgramBitmap> resources{{.id = ID, .bytes = DATA}};
    const auto made = wh::assets::test::program_file(resources, {.type_name = "SCHEMES"});
    const std::uint32_t name_at = wh::assets::test::ProgramLayout{}.data(1, resources);

    // A unit past ASCII in the name.
    auto wide = made;
    put_u16(wide, TREE + name_at + 2, 0x0153);
    CHECK(program_resource(wide, "SCHEMES", ID).error() == ProgramError::NO_SUCH_RESOURCE);

    // A named entry that holds a number instead of a string's place.
    auto unnamed = made;
    put_u32(unnamed, NAME_ENTRY, OTHER_TYPE);
    CHECK(program_resource(unnamed, "SCHEMES", ID).error() == ProgramError::BAD_RESOURCE_TREE);

    // A string that starts past the tree, and one that runs past its end.
    auto outside = made;
    put_u32(outside, NAME_ENTRY, NAMED | 0xFFFFU);
    CHECK(program_resource(outside, "SCHEMES", ID).error() == ProgramError::BAD_RESOURCE_TREE);
    auto cut = made;
    REQUIRE(made.size() > std::size_t{TREE} + 4);
    // The string's place in the tree: its last four bytes.
    const std::size_t last = made.size() - TREE - 4;
    put_u32(cut, NAME_ENTRY, NAMED | static_cast<std::uint32_t>(last));
    put_u16(cut, TREE + last, 7);
    put_u16(cut, TREE + last + 2, 'S');
    CHECK(program_resource(cut, "SCHEMES", ID).error() == ProgramError::BAD_RESOURCE_TREE);
}
