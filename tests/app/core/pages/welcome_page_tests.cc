// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/welcome_page.hh>
#include <pages/welcome_shown.hh>

#include <wh/app/game_files.hh>
#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/program/program_resource.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/utils/utf8.hh>

#include <support/builtin_schemes_program.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <string>
#include <tuple>

using wh::app::FolderCheck;
using wh::app::FolderSource;
using wh::app::welcome_answer;
using wh::app::welcome_values;
using wh::app::WelcomeAnswer;
using wh::app::WelcomeShown;
using wh::assets::BuiltinSchemesError;
using wh::assets::BuiltinSchemesFailure;
using wh::rmlui::PageValue;
using wh::rmlui::PageValues;
using wh::testing::TempFolder;

namespace {

const std::filesystem::path FOLDER("C:/Games/Worms Armageddon");

}  // namespace

TEST_CASE("with no folder found, the Welcome page says so and offers to choose the folder", "[app]") {
    CHECK(welcome_values(WelcomeShown{}) == PageValues{{"has_folder", false},
                                                       {"folder", std::string()},
                                                       {"source", std::string("STEAM")},
                                                       {"card_title", std::string("Not found on this PC")},
                                                       {"has_program", false},
                                                       {"has_graphics", false},
                                                       {"has_schemes", false},
                                                       {"unread_schemes", std::string()},
                                                       {"recordings", std::string("0 recordings")},
                                                       {"usable", false},
                                                       {"choose_label", std::string("CHOOSE THE FOLDER")},
                                                       {"choose_hint", std::string("Choose the folder")},
                                                       {"missed", std::string()}});
}

TEST_CASE("a folder Steam has, with the game, is usable, and another can be chosen in its place", "[app]") {
    const PageValues values =
        welcome_values({.folder = FOLDER,
                        .source = FolderSource::STEAM,
                        .check = {.program = true, .graphics = true, .schemes = {}, .recordings = 214}});
    CHECK(values == PageValues{{"has_folder", true},
                               {"folder", wh::utils::utf8_text(FOLDER)},
                               {"source", std::string("STEAM")},
                               {"card_title", std::string("Found on this PC")},
                               {"has_program", true},
                               {"has_graphics", true},
                               {"has_schemes", true},
                               {"unread_schemes", std::string()},
                               {"recordings", std::string("214 recordings")},
                               {"usable", true},
                               {"choose_label", std::string("CHOOSE ANOTHER FOLDER")},
                               {"choose_hint", std::string("Choose another folder")},
                               {"missed", std::string()}});
}

TEST_CASE("a folder chosen says whether it is the game's, and is usable with the game's graphics and built-in schemes",
          "[app]") {
    const auto [check, title, usable] = GENERATE(
        std::tuple(FolderCheck{.program = true, .graphics = true, .schemes = {}}, "The folder you chose", true),
        std::tuple(FolderCheck{.program = true, .graphics = true}, "WORMHEAD can't use the folder you chose", false),
        std::tuple(FolderCheck{.graphics = true}, "WORMHEAD can't use the folder you chose", false),
        std::tuple(FolderCheck{.program = true, .schemes = {}}, "The folder you chose has no game files", false),
        std::tuple(FolderCheck{}, "The folder you chose has no game files", false));
    CAPTURE(title);
    const PageValues values = welcome_values({.folder = FOLDER, .source = FolderSource::CHOSEN, .check = check});
    CHECK(values.at("source") == PageValue{std::string("CHOSEN")});
    CHECK(values.at("card_title") == PageValue{std::string(title)});
    CHECK(values.at("usable") == PageValue{usable});
    CHECK(values.at("has_program") == PageValue{check.program});
    CHECK(values.at("has_graphics") == PageValue{check.graphics});
    CHECK(values.at("has_schemes") == PageValue{check.schemes.has_value()});
}

TEST_CASE("a folder with the game's graphics whose built-in schemes don't read says why, and isn't usable", "[app]") {
    const FolderCheck check{
        .program = true,
        .graphics = true,
        .schemes = std::unexpected(BuiltinSchemesFailure{.error = BuiltinSchemesError::NOT_SCHEME, .index = 4})};
    const WelcomeShown shown =
        GENERATE_COPY(WelcomeShown{.folder = FOLDER, .check = check},
                      WelcomeShown{.folder = FOLDER, .source = FolderSource::CHOSEN, .check = check});
    const PageValues values = welcome_values(shown);
    CHECK(values.at("usable") == PageValue{false});
    CHECK(values.at("has_schemes") == PageValue{false});
    CHECK(values.at("unread_schemes") == PageValue{wh::app::unread_schemes_text(check.schemes.error())});

    // Without the graphics the card says so, and not why the schemes don't read.
    const PageValues bare = welcome_values({.folder = FOLDER, .source = FolderSource::CHOSEN, .check = {}});
    CHECK(bare.at("unread_schemes") == PageValue{std::string()});
}

TEST_CASE("one recording is counted as one", "[app]") {
    const std::size_t count = GENERATE(1U, 2U);
    const PageValues values = welcome_values({.folder = FOLDER, .check = {.graphics = true, .recordings = count}});
    CHECK(values.at("recordings") == PageValue{std::string(count == 1 ? "1 recording" : "2 recordings")});
}

TEST_CASE("a folder chosen on the Welcome page with the game's graphics and built-in schemes leaves it", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    std::filesystem::create_directories(temp.root() / "DATA" / "Gfx");
    std::ofstream(temp.root() / "DATA" / "Gfx" / "Gfx.dir") << "x";
    REQUIRE(wh::filesystem::GameFolder(temp.root()).write("WA.exe", wh::assets::test::builtin_schemes_program()));
    const WelcomeShown shown =
        GENERATE(WelcomeShown{}, WelcomeShown{.folder = FOLDER, .check = {.graphics = true, .schemes = {}}});
    CHECK(welcome_answer(shown, temp.root()).leave);
}

TEST_CASE(
    "a folder chosen with the game's graphics whose WA.exe has no built-in schemes doesn't leave the page, and "
    "the page says why",
    "[app]") {
    const TempFolder temp("wh-app-core-tests");
    std::filesystem::create_directories(temp.root() / "DATA" / "Gfx");
    std::ofstream(temp.root() / "DATA" / "Gfx" / "Gfx.dir") << "x";
    std::ofstream(temp.root() / "WA.exe") << "x";
    const WelcomeShown found{.folder = FOLDER, .check = {.program = true, .graphics = true, .schemes = {}}};
    const WelcomeAnswer answer = welcome_answer(found, temp.root());
    CHECK_FALSE(answer.leave);
    CHECK(answer.shown.folder == FOLDER);
    CHECK(answer.shown.missed == temp.root());
    CHECK(welcome_values(answer.shown).at("missed") ==
          PageValue{wh::utils::utf8_text(temp.root()) + " can't be used. " +
                    wh::app::unread_schemes_text(
                        {.error = BuiltinSchemesError::PROGRAM, .program = wh::assets::ProgramError::NOT_PROGRAM})});

    const WelcomeAnswer alone = welcome_answer(WelcomeShown{}, temp.root());
    CHECK_FALSE(alone.leave);
    CHECK(welcome_values(alone.shown).at("card_title") ==
          PageValue{std::string("WORMHEAD can't use the folder you chose")});
}

TEST_CASE("a folder chosen without the game doesn't take a usable folder's place, and the page says it missed",
          "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const WelcomeShown found{.folder = FOLDER,
                             .check = {.program = true, .graphics = true, .schemes = {}, .recordings = 3}};
    const WelcomeAnswer answer = welcome_answer(found, temp.root());
    CHECK_FALSE(answer.leave);
    WelcomeShown kept = found;
    kept.missed = temp.root();
    kept.missed_check = FolderCheck{};
    CHECK(answer.shown == kept);
    CHECK(welcome_values(answer.shown).at("missed") ==
          PageValue{wh::utils::utf8_text(temp.root()) + " has no game files."});
    CHECK(welcome_values(answer.shown).at("usable") == PageValue{true});
}

TEST_CASE("with no usable folder shown, a folder chosen without the game is shown with what it lacks", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    std::ofstream(temp.root() / "WA.exe") << "x";
    const WelcomeShown shown = GENERATE(
        WelcomeShown{}, WelcomeShown{.folder = FOLDER, .source = FolderSource::CHOSEN, .check = {.program = true}});
    const WelcomeAnswer answer = welcome_answer(shown, temp.root());
    CHECK_FALSE(answer.leave);
    const FolderCheck lacking{
        .program = true,
        .schemes = std::unexpected(BuiltinSchemesFailure{
            .error = BuiltinSchemesError::PROGRAM, .program = wh::assets::ProgramError::NOT_PROGRAM, .index = 1})};
    CHECK(answer.shown == WelcomeShown{.folder = temp.root(), .source = FolderSource::CHOSEN, .check = lacking});
}
