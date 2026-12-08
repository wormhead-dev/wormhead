// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::BuiltinSchemes: the built-in schemes read from a made-up
// program's SCHEMES resources, and what stops the read.
#include <wh/assets/game_files/builtin_schemes.hh>

#include <support/builtin_schemes_program.hh>
#include <support/program_file.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

using wh::assets::BuiltinSchemes;
using wh::assets::BuiltinSchemesError;
using wh::assets::SchemeOption;
namespace made = wh::assets::test;

namespace {

constexpr std::size_t UTILITIES = wh::assets::SCHEME_WEAPONS_OFFSET + (std::size_t{4} * 39);

std::uint8_t hot_seat_delay(const wh::assets::SchemeBody& body) {
    return body.bytes[std::to_underlying(SchemeOption::HOT_SEAT_DELAY)];
}

}  // namespace

TEST_CASE("the built-ins are the program's SCHEMES resources, by index", "[builtin_schemes]") {
    const auto read = BuiltinSchemes::read(made::builtin_schemes_program());
    REQUIRE(read.has_value());

    for (std::int32_t index = 1; index <= 17; ++index) {
        const auto file = read->file(index);
        CHECK(std::ranges::equal(file, made::made_builtin_scheme_file(index)));
        CHECK(hot_seat_delay(read->load(index)) == index);
    }

    // Outside 1-17 the game takes Intermediate.
    CHECK(std::ranges::equal(read->file(0), read->file(2)));
    CHECK(std::ranges::equal(read->file(18), read->file(2)));
}

TEST_CASE("a built-in loads without super weapons, and without utilities except the 17th", "[builtin_schemes]") {
    const BuiltinSchemes& schemes = made::made_builtin_schemes();
    const auto third = schemes.load(3);
    CHECK(third.bytes[UTILITIES] == 0);
    CHECK(third.bytes[wh::assets::SCHEME_SUPER_WEAPONS_OFFSET] == 0);
    CHECK(std::ranges::equal(third.extended(), wh::assets::default_extended_options()));
    CHECK(schemes.load(17).bytes[UTILITIES] != 0);
    // A version 1 built-in reads its shorter body.
    CHECK(hot_seat_delay(schemes.load(4)) == 4);
}

TEST_CASE("a program without the built-ins, or with a resource that is no scheme, doesn't read", "[builtin_schemes]") {
    const auto none =
        BuiltinSchemes::read(made::program_file(std::vector<made::ProgramBitmap>{{.id = 1, .bytes = {1}}}));
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error().error == BuiltinSchemesError::PROGRAM);
    CHECK(none.error().program == wh::assets::ProgramError::NO_SUCH_RESOURCE);
    CHECK(none.error().index == 1);

    std::vector<made::ProgramBitmap> resources;
    for (const auto& builtin : wh::assets::builtin_schemes()) {
        auto file = made::made_builtin_scheme_file(builtin.index);
        if (builtin.index == 6) {
            file[4] = 3;
        }

        resources.push_back({.id = builtin.resource_id, .bytes = file});
    }

    const auto bad = BuiltinSchemes::read(made::program_file(resources, {.type_name = "SCHEMES"}));
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().error == BuiltinSchemesError::NOT_SCHEME);
    CHECK(bad.error().index == 6);
}

TEST_CASE("only \"SCHM\" and a whole version 1 or 2 body can be a built-in", "[builtin_schemes]") {
    auto v2 = made::made_builtin_scheme_file(2);
    auto v1 = made::made_builtin_scheme_file(4);
    CHECK(wh::assets::is_builtin_scheme_file(v2));
    CHECK(wh::assets::is_builtin_scheme_file(v1));

    // A version that doesn't match the body's size, or neither version.
    v2[4] = 1;
    CHECK_FALSE(wh::assets::is_builtin_scheme_file(v2));
    v1[4] = 2;
    CHECK_FALSE(wh::assets::is_builtin_scheme_file(v1));
    v1[4] = 0;
    CHECK_FALSE(wh::assets::is_builtin_scheme_file(v1));

    // A padded or cut body, another magic, a header alone.
    auto padded = made::made_builtin_scheme_file(2);
    padded.push_back(0);
    CHECK_FALSE(wh::assets::is_builtin_scheme_file(padded));
    padded.resize(padded.size() - 2);
    CHECK_FALSE(wh::assets::is_builtin_scheme_file(padded));
    auto other = made::made_builtin_scheme_file(2);
    other[0] = 'X';
    CHECK_FALSE(wh::assets::is_builtin_scheme_file(other));
    other.resize(made::MADE_SCHEME_HEADER);
    other[0] = 'S';
    CHECK_FALSE(wh::assets::is_builtin_scheme_file(other));
}
