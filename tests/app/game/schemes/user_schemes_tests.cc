// SPDX-License-Identifier: GPL-3.0-or-later
// The player's scheme files in the game's User\Schemes: listed, read, saved
// and deleted as WA's scheme box does.
#include <wh/assets/game_files/scheme.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/game/schemes/user_schemes.hh>

#include <support/builtin_schemes_program.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::game::MatchScheme;
using wh::game::SchemeNameError;
using wh::game::user_scheme_name;
using wh::game::UserScheme;
using wh::match_setup::QuickOption;
using wh::match_setup::StepEnds;
using wh::match_setup::StepWay;
using wh::testing::TempFolder;

namespace {

// A game folder of the tests' own, with a User\Schemes.
struct SchemesFolder {
    TempFolder folder{"wh-app-game-tests"};
    std::filesystem::path schemes = folder.root() / "User" / "Schemes";

    SchemesFolder() { std::filesystem::create_directories(schemes); }

    void put(const std::string& name, std::span<const std::uint8_t> bytes) const {
        std::ofstream out(schemes / name, std::ios::binary);
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): a stream writes bytes as characters
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    [[nodiscard]] std::vector<std::uint8_t> bytes_of(const std::string& name) const {
        std::ifstream in(schemes / name, std::ios::binary);
        std::vector<std::uint8_t> bytes;
        std::ranges::transform(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>(),
                               std::back_inserter(bytes), [](char unit) { return static_cast<std::uint8_t>(unit); });
        return bytes;
    }

    [[nodiscard]] std::vector<std::string> files() const {
        std::vector<std::string> names;
        for (const auto& entry : std::filesystem::directory_iterator(schemes)) {
            names.push_back(entry.path().filename().string());
        }

        std::ranges::sort(names);
        return names;
    }
};

// The file WA writes of built-in `index`.
std::vector<std::uint8_t> builtin_file(std::int32_t index) {
    return wh::assets::write_scheme(wh::assets::test::made_builtin_schemes().load(index));
}

std::vector<std::string> names_of(const std::vector<UserScheme>& schemes) {
    std::vector<std::string> names;
    std::ranges::transform(schemes, std::back_inserter(names), &UserScheme::file);
    return names;
}

}  // namespace

TEST_CASE("the player's schemes are the .wsc files, in order ignoring case, less WA's exports of its built-ins",
          "[user-schemes]") {
    const SchemesFolder game;
    for (const char* name :
         {"{{01}} Beginner.wsc", "{{13}} Full Wormage.wsc", "{{00}} Zero.wsc", "{{14}} Past.wsc", "{{1}} Short.wsc",
          "{{0x}} Letters.wsc", "zebra.WSC", "Apple.wsc", "notes.txt", "Apple.wscx"}) {
        game.put(name, builtin_file(1));
    }

    std::filesystem::create_directories(game.schemes / "Folder.wsc");
    const std::vector<UserScheme> schemes = wh::game::read_user_schemes(game.folder.root());
    CHECK(names_of(schemes) ==
          std::vector<std::string>{"Apple", "zebra", "{{00}} Zero", "{{0x}} Letters", "{{14}} Past", "{{1}} Short"});
    for (const UserScheme& scheme : schemes) {
        REQUIRE(scheme.scheme.has_value());
        CHECK(scheme.scheme->builtin() == MatchScheme::CUSTOM);
        CHECK(scheme.scheme->file() == scheme.file);
        CHECK(scheme.scheme->name() == scheme.file);
        CHECK(std::ranges::equal(scheme.scheme->bytes(), wh::assets::test::made_builtin_schemes().load(1).bytes));
    }
}

TEST_CASE("a game folder without schemes has none", "[user-schemes]") {
    const TempFolder folder("wh-app-game-tests");
    CHECK(wh::game::read_user_schemes(folder.root()).empty());
    CHECK(wh::game::read_user_schemes(folder.root() / "not there").empty());
}

TEST_CASE("a scheme file WA wouldn't load is listed with why it can't be read", "[user-schemes]") {
    const SchemesFolder game;
    std::vector<std::uint8_t> trailing = builtin_file(2);
    trailing.push_back(0);
    std::vector<std::uint8_t> bad_magic = builtin_file(2);
    bad_magic[0] = 'X';
    std::vector<std::uint8_t> newer = builtin_file(2);
    newer[4] = 4;
    const std::vector<std::uint8_t> short_file(3, 0);
    std::vector<std::uint8_t> out_of_range = builtin_file(17);
    out_of_range.resize(5 + wh::assets::SCHEME_BODY_SIZE, 0xFF);
    out_of_range[4] = 3;
    game.put("a.wsc", trailing);
    game.put("b.wsc", bad_magic);
    game.put("c.wsc", newer);
    game.put("d.wsc", short_file);
    game.put("e.wsc", out_of_range);

    const std::vector<UserScheme> schemes = wh::game::read_user_schemes(game.folder.root());
    REQUIRE(schemes.size() == 5);
    CHECK(schemes[0].scheme.error() == "User\\Schemes\\a.wsc can't be read: it holds more than a scheme");
    CHECK(schemes[1].scheme.error() == "User\\Schemes\\b.wsc can't be read: it isn't a scheme file");
    CHECK(schemes[2].scheme.error() == "User\\Schemes\\c.wsc can't be read: a newer version of the game wrote it");
    CHECK(schemes[3].scheme.error() == "User\\Schemes\\d.wsc can't be read: it is cut short");
    CHECK(schemes[4].scheme.error() == "User\\Schemes\\e.wsc can't be read: an option in it is out of its range");
}

TEST_CASE("a name typed loses the spaces at either end and a last .wsc, as WA's Save takes it", "[user-schemes]") {
    CHECK(user_scheme_name("Mine") == "Mine");
    CHECK(user_scheme_name("  My scheme  ") == "My scheme");
    CHECK(user_scheme_name("Mine.WSC") == "Mine");
    CHECK(user_scheme_name(" Mine.wsc ") == "Mine");
    CHECK(user_scheme_name("Mine.wsc.wsc") == "Mine.wsc");
    CHECK(user_scheme_name("v1.2 (pro) #3 & co!") == "v1.2 (pro) #3 & co!");
    CHECK(user_scheme_name("{{14}} Past") == "{{14}} Past");
    CHECK(user_scheme_name("{{00}}") == "{{00}}");
    CHECK(user_scheme_name(std::string(wh::game::MOST_SCHEME_NAME, 'x')) ==
          std::string(wh::game::MOST_SCHEME_NAME, 'x'));
    // ".wsc" follows the name, so a dot or a space last is no name's end on
    // disk, which Windows would drop.
    CHECK(user_scheme_name("Mine.") == "Mine.");
    CHECK(user_scheme_name("Mine .wsc") == "Mine ");
}

TEST_CASE("a name typed is in the system's narrow encoding, or refused when it can't be", "[user-schemes]") {
    // "Zażółć": in UTF-8 everywhere but Windows, else in its code page if
    // that holds the letters, as WA names the file.
    constexpr std::string_view POLISH = "Za\xC5\xBC\xC3\xB3\xC5\x82\xC4\x87";
    const auto narrow = wh::filesystem::narrow_file_name(POLISH);
    if (narrow) {
        CHECK(user_scheme_name(std::format(" {}.wsc ", POLISH)) == *narrow);
    } else {
        CHECK(user_scheme_name(POLISH) == std::unexpected(SchemeNameError::CODE_PAGE));
    }
#if !defined(_WIN32)
    CHECK(user_scheme_name(POLISH) == std::string(POLISH));
#endif

    // Characters, not bytes, count to the most a name takes.
    std::string most;
    for (std::size_t letter = 0; letter < wh::game::MOST_SCHEME_NAME; ++letter) {
        most += "\xC3\xA9";
    }
    CHECK(user_scheme_name(most) != std::unexpected(SchemeNameError::TOO_LONG));
    CHECK(user_scheme_name(most + "\xC3\xA9") == std::unexpected(SchemeNameError::TOO_LONG));
}

TEST_CASE("a name Windows can't hold, or the game would list as a built-in, is refused", "[user-schemes]") {
    const auto [typed, error] = GENERATE(table<std::string_view, SchemeNameError>({
        {"", SchemeNameError::EMPTY},
        {"   ", SchemeNameError::EMPTY},
        {".wsc", SchemeNameError::EMPTY},
        {" .WSC ", SchemeNameError::EMPTY},
        {"a/b", SchemeNameError::CHARACTER},
        {"a\\b", SchemeNameError::CHARACTER},
        {"C:x", SchemeNameError::CHARACTER},
        {"what?", SchemeNameError::CHARACTER},
        {"star*", SchemeNameError::CHARACTER},
        {"\"quoted\"", SchemeNameError::CHARACTER},
        {"<less>", SchemeNameError::CHARACTER},
        {"a|b", SchemeNameError::CHARACTER},
        {"tab\there", SchemeNameError::CHARACTER},
        {"\x7F", SchemeNameError::CHARACTER},
        {"bell\x07", SchemeNameError::CHARACTER},
        {"\xFF", SchemeNameError::CODE_PAGE},
        {"N\xC3", SchemeNameError::CODE_PAGE},
        {"con", SchemeNameError::DEVICE},
        {"NUL.txt", SchemeNameError::DEVICE},
        {"Com7", SchemeNameError::DEVICE},
        {"lpt1", SchemeNameError::DEVICE},
        {"{{01}} Beginner", SchemeNameError::BUILTIN},
        {"{{13}}", SchemeNameError::BUILTIN},
    }));
    CAPTURE(typed);
    CHECK(user_scheme_name(typed) == std::unexpected(error));
    CHECK(user_scheme_name(std::string(wh::game::MOST_SCHEME_NAME + 1, 'x')) ==
          std::unexpected(SchemeNameError::TOO_LONG));
}

TEST_CASE("a scheme saves as WA's Save writes it, and reads back as the file's", "[user-schemes]") {
    const SchemesFolder game;
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    scheme.step_quick_option(QuickOption::TURN_TIME, StepWay::UP, StepEnds::WRAP);
    CHECK_FALSE(wh::game::has_user_scheme(game.folder.root(), "Mine"));
    REQUIRE(wh::game::save_user_scheme(game.folder.root(), "Mine", scheme));
    CHECK(wh::game::has_user_scheme(game.folder.root(), "MINE"));

    wh::assets::SchemeBody body;
    std::ranges::copy(scheme.bytes(), body.bytes.begin());
    // Intermediate's body ends at its weapons: a version 1 file.
    CHECK(game.bytes_of("Mine.wsc") == wh::assets::write_scheme(body));
    CHECK(game.bytes_of("Mine.wsc").size() == 5 + 0xD8);

    const std::vector<UserScheme> schemes = wh::game::read_user_schemes(game.folder.root());
    REQUIRE(schemes.size() == 1);
    REQUIRE(schemes[0].scheme.has_value());
    CHECK(std::ranges::equal(schemes[0].scheme->bytes(), scheme.bytes()));
    CHECK(*schemes[0].scheme == MatchScheme::from_file("Mine", scheme.bytes()));
}

TEST_CASE("a scheme saved over a file of its name in any case replaces it, and keeps its name", "[user-schemes]") {
    const SchemesFolder game;
    game.put("mine.WSC", builtin_file(1));
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    scheme.switch_super_weapons();
    REQUIRE(wh::game::save_user_scheme(game.folder.root(), "Mine", scheme));
    CHECK(game.files() == std::vector<std::string>{"mine.WSC"});
    wh::assets::SchemeBody body;
    std::ranges::copy(scheme.bytes(), body.bytes.begin());
    CHECK(game.bytes_of("mine.WSC") == wh::assets::write_scheme(body));
}

TEST_CASE("a scheme that can't be saved says why, and the file before stays", "[user-schemes]") {
    const SchemesFolder game;
    game.put("Mine.wsc", builtin_file(1));
    std::filesystem::create_directories(game.schemes / "Mine.wsc.new" / "in the way");
    const auto over =
        wh::game::save_user_scheme(game.folder.root(), "Mine", MatchScheme(wh::assets::test::made_builtin_schemes()));
    REQUIRE_FALSE(over.has_value());
    CHECK(over.error().starts_with("User\\Schemes\\Mine.wsc "));
    CHECK(game.bytes_of("Mine.wsc") == builtin_file(1));

    // No folder for the schemes can be made where a file is.
    const TempFolder blocked("wh-app-game-tests");
    std::filesystem::create_directories(blocked.root() / "User");
    std::ofstream(blocked.root() / "User" / "Schemes") << "in the way";
    CHECK(wh::game::save_user_scheme(blocked.root(), "Mine", MatchScheme(wh::assets::test::made_builtin_schemes()))
              .error()
              .starts_with("User\\Schemes\\Mine.wsc can't be written: "));
}

#if !defined(_WIN32)
TEST_CASE("a new scheme file that can't be finished is no file, and says why", "[user-schemes]") {
    const SchemesFolder game;
    // A disk that fills up: the bytes never all land.
    std::filesystem::create_symlink("/dev/full", game.schemes / "Mine.wsc.new");
    CHECK(wh::game::save_user_scheme(game.folder.root(), "Mine", MatchScheme(wh::assets::test::made_builtin_schemes()))
              .error() == "the disk User\\Schemes\\Mine.wsc is on is full");
    CHECK(game.files().empty());
}
#endif

TEST_CASE("a scheme saves by a name in the system's narrow encoding, and reads back by it", "[user-schemes]") {
    // Names in letters of the common code pages, in UTF-8: Western (1252),
    // Central European (1250), Cyrillic (1251), Greek (1253), Turkish (1254),
    // Baltic (1257) and Japanese (932). The first the system's holds saves.
    constexpr std::array<std::string_view, 7> NAMES{
        "Ren\xC3\xA9",
        "Za\xC5\xBC\xC3\xB3\xC5\x82\xC4\x87",
        "\xD0\xA7\xD0\xB5\xD1\x80\xD0\xB2\xD1\x8C",
        "\xCE\xA3\xCE\xBA\xCF\x8E\xCE\xBB\xCE\xB7\xCE\xBA\xCE\xB1\xCF\x82",
        "Solucan \xC4\x9F",
        "Kirm\xC4\x93ns",
        "\xE3\x83\xAF\xE3\x83\xBC\xE3\x83\xA0",
    };
    const auto held = std::ranges::find_if(
        NAMES, [](std::string_view name) { return wh::filesystem::narrow_file_name(name).has_value(); });
    if (held == NAMES.end()) {
        SKIP("the system's code page holds none of the letters tried");
    }

    const std::string_view name = *held;
    CAPTURE(name);
    const SchemesFolder game;
    const std::string narrow = wh::filesystem::narrow_file_name(name).value_or(std::string());
    REQUIRE(wh::game::user_scheme_name(std::format("{}.wsc", name)) == narrow);
    REQUIRE(
        wh::game::save_user_scheme(game.folder.root(), narrow, MatchScheme(wh::assets::test::made_builtin_schemes())));
    CHECK(wh::game::has_user_scheme(game.folder.root(), narrow));
    const std::vector<UserScheme> schemes = wh::game::read_user_schemes(game.folder.root());
    REQUIRE(schemes.size() == 1);
    CHECK(schemes[0].file == narrow);
    REQUIRE(schemes[0].scheme.has_value());
    CHECK(schemes[0].scheme->name() == name);
    REQUIRE(wh::game::delete_user_scheme(game.folder.root(), narrow));
    CHECK(game.files().empty());
}

TEST_CASE("a scheme saved where there is no Schemes folder yet makes it", "[user-schemes]") {
    const TempFolder folder("wh-app-game-tests");
    REQUIRE(wh::game::save_user_scheme(folder.root(), "Mine", MatchScheme(wh::assets::test::made_builtin_schemes())));
    CHECK(wh::game::read_user_schemes(folder.root()).size() == 1);
}

TEST_CASE("a scheme file deleted is gone, by its name in any case", "[user-schemes]") {
    const SchemesFolder game;
    game.put("Mine.wsc", builtin_file(1));
    game.put("Other.wsc", builtin_file(1));
    REQUIRE(wh::game::delete_user_scheme(game.folder.root(), "mine"));
    CHECK(game.files() == std::vector<std::string>{"Other.wsc"});
    CHECK(wh::game::delete_user_scheme(game.folder.root(), "Mine").error() ==
          "User\\Schemes\\Mine.wsc isn't there any more");

    std::filesystem::create_directories(game.schemes / "Folder.wsc");
    CHECK(wh::game::delete_user_scheme(game.folder.root(), "Folder")
              .error()
              .starts_with("User\\Schemes\\Folder.wsc can't be deleted: "));
    CHECK(std::filesystem::is_directory(game.schemes / "Folder.wsc"));
}
