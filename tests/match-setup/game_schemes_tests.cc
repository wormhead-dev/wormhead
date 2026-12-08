// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::game_builtin_schemes on game folders these tests write:
// the made-up WA.exe's built-ins read (support/builtin_schemes_program.hh),
// and why none read from a folder without a WA.exe or with one that isn't a
// program.
#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/program/program_resource.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/match_setup/game_schemes.hh>

#include <support/builtin_schemes_program.hh>
#include <support/bytes_builder.hh>
#include <support/synthetic_game.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using wh::assets::BuiltinSchemesError;
using wh::assets::BuiltinSchemesFailure;
using wh::assets::SchemeOption;
using wh::match_setup::game_builtin_schemes;
using wh::match_setup::test::SyntheticGame;

TEST_CASE("a game folder's built-in schemes are read from its WA.exe", "[match-setup]") {
    const SyntheticGame game;
    const auto schemes = game_builtin_schemes(game.folder());
    REQUIRE(schemes.has_value());
    // Each made-up built-in holds its index as its hot-seat delay.
    constexpr std::int32_t BUILTIN = 3;
    CHECK(schemes.value().load(BUILTIN).option(SchemeOption::HOT_SEAT_DELAY) == BUILTIN);
    CHECK(schemes.value().load(BUILTIN).option(SchemeOption::TURN_TIME) == wh::assets::test::MADE_TURN_TIME);
}

TEST_CASE("a game folder without a WA.exe, or with one that isn't a program, says why it has no built-in schemes",
          "[match-setup]") {
    const wh::testing::TempFolder empty("wh-match-setup-tests");
    const auto none = game_builtin_schemes(wh::filesystem::GameFolder(empty.root()));
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error() == BuiltinSchemesFailure{.error = BuiltinSchemesError::NO_PROGRAM});

    const SyntheticGame game;
    game.write(wh::match_setup::GAME_PROGRAM_FILE, wh::assets::test::Bytes{'M', 'Z'});
    const auto spoilt = game_builtin_schemes(game.folder());
    REQUIRE_FALSE(spoilt.has_value());
    CHECK(spoilt.error().error == BuiltinSchemesError::PROGRAM);
    CHECK(spoilt.error().program == wh::assets::ProgramError::TRUNCATED_HEADER);
}
