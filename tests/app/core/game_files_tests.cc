// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/app/game_files.hh>
#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/program/program_resource.hh>
#include <wh/filesystem/game_folder.hh>

#include <support/builtin_schemes_program.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <expected>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <vector>

using wh::app::check_folder;
using wh::app::find_steam_game;
using wh::app::FolderCheck;
using wh::app::has_game_files;
using wh::app::unread_schemes_text;
using wh::assets::BuiltinSchemesError;
using wh::assets::BuiltinSchemesFailure;
using wh::assets::ProgramError;
using wh::testing::TempFolder;

namespace {

// Why a folder's built-in schemes don't read, as check_folder says.
std::unexpected<BuiltinSchemesFailure> unread(BuiltinSchemesError error,
                                              ProgramError program = ProgramError::NO_SUCH_RESOURCE) {
    // The first built-in's resource is the one that fails.
    return std::unexpected(BuiltinSchemesFailure{.error = error, .program = program, .index = 1});
}

}  // namespace

TEST_CASE("a folder with DATA/Gfx/Gfx.dir in any case holds the game files", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    std::filesystem::create_directories(temp.root() / "data" / "GFX");
    std::ofstream(temp.root() / "data" / "GFX" / "gfx.DIR") << "x";
    CHECK(has_game_files(temp.root()));
}

TEST_CASE("a folder without the game's graphics, or with a folder in their place, doesn't", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    CHECK_FALSE(has_game_files(temp.root()));
    CHECK_FALSE(has_game_files(temp.root() / "missing"));

    std::filesystem::create_directories(temp.root() / "DATA" / "Gfx" / "Gfx.dir");
    CHECK_FALSE(has_game_files(temp.root()));
}

TEST_CASE("no folder holds no game files", "[app]") { CHECK_FALSE(has_game_files({})); }

TEST_CASE(
    "a folder's check finds the game's program, its graphics, its built-in schemes and its recordings, in any "
    "case",
    "[app]") {
    const TempFolder temp("wh-app-core-tests");
    CHECK(check_folder(temp.root()) == FolderCheck{});

    std::ofstream(temp.root() / "wa.EXE") << "x";
    CHECK(check_folder(temp.root()) ==
          FolderCheck{.program = true, .schemes = unread(BuiltinSchemesError::PROGRAM, ProgramError::NOT_PROGRAM)});

    REQUIRE(wh::filesystem::GameFolder(temp.root()).write("wa.EXE", wh::assets::test::builtin_schemes_program()));
    CHECK(check_folder(temp.root()) == FolderCheck{.program = true, .schemes = {}});

    std::filesystem::create_directories(temp.root() / "Data" / "gfx");
    std::ofstream(temp.root() / "Data" / "gfx" / "GFX.dir") << "x";
    std::filesystem::create_directories(temp.root() / "user" / "GAMES");
    std::ofstream(temp.root() / "user" / "GAMES" / "2026-07-03 22.34.53 [Offline] 2-UP, 3-UP.WAgame") << "x";
    std::ofstream(temp.root() / "user" / "GAMES" / "other.wagame") << "x";
    std::ofstream(temp.root() / "user" / "GAMES" / "notes.txt") << "x";
    const FolderCheck check = check_folder(temp.root());
    CHECK(check == FolderCheck{.program = true, .graphics = true, .schemes = {}, .recordings = 2});
    CHECK(check.usable());
}

TEST_CASE("a folder is usable with the game's graphics and built-in schemes, and not with either alone", "[app]") {
    CHECK(FolderCheck{.graphics = true, .schemes = {}}.usable());
    CHECK_FALSE(FolderCheck{.graphics = true}.usable());
    CHECK_FALSE(FolderCheck{.program = true, .schemes = {}}.usable());
}

TEST_CASE("why a folder's built-in schemes don't read is said in the player's words", "[app]") {
    CHECK(unread_schemes_text({.error = BuiltinSchemesError::NO_PROGRAM}) ==
          "The game folder has no WA.exe, which holds the game's built-in schemes.");
    CHECK(unread_schemes_text({.error = BuiltinSchemesError::NOT_SCHEME, .index = 7}) ==
          "Built-in scheme 7 in the game folder's WA.exe isn't one WORMHEAD reads: it needs Worms Armageddon 3.8.1's "
          "WA.exe.");
    for (const ProgramError none : {ProgramError::NO_RESOURCES, ProgramError::NO_SUCH_RESOURCE}) {
        CHECK(unread_schemes_text({.error = BuiltinSchemesError::PROGRAM, .program = none}) ==
              "The game folder's WA.exe holds no built-in schemes: WORMHEAD needs Worms Armageddon 3.8.1's WA.exe.");
    }

    CHECK(unread_schemes_text({.error = BuiltinSchemesError::PROGRAM, .program = ProgramError::NOT_PROGRAM}) ==
          "The game folder's WA.exe doesn't read as a program, so its built-in schemes don't either.");
}

TEST_CASE("a folder's check of a program's folder in its place, of no folder, or of one gone finds nothing", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    std::filesystem::create_directories(temp.root() / "WA.exe");
    CHECK(check_folder(temp.root()) == FolderCheck{});
    CHECK(check_folder({}) == FolderCheck{});
    CHECK(check_folder(temp.root() / "missing") == FolderCheck{});
}

namespace {

// The game installed in Steam's own library under `folder`, with its
// graphics or without.
std::filesystem::path install(const std::filesystem::path& steam, std::string_view folder, bool with_graphics) {
    std::filesystem::create_directories(steam / "steamapps");
    std::ofstream(steam / "steamapps/appmanifest_217200.acf") << "\"AppState\" { \"installdir\" \"" << folder << "\" }";
    const std::filesystem::path game = steam / "steamapps/common" / folder;
    std::filesystem::create_directories(game / "DATA/Gfx");
    if (with_graphics) {
        std::ofstream(game / "DATA/Gfx/Gfx.dir") << "x";
    }

    return game;
}

}  // namespace

TEST_CASE("the game in Steam is the first install with the game's files", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path broken = temp.root() / "Steam";
    const std::filesystem::path steam = temp.root() / "Other Steam";
    install(broken, "Worms Armageddon", false);
    const std::filesystem::path game = install(steam, "WA", true);

    CHECK(find_steam_game(std::vector{broken, steam}) == game);
    CHECK_FALSE(find_steam_game(std::vector{broken}).has_value());
    CHECK_FALSE(find_steam_game({}).has_value());
}
