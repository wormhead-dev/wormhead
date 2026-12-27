// SPDX-License-Identifier: GPL-3.0-or-later
// The player's scheme files in the game's User\Schemes: listed, read, saved
// and deleted as WA's scheme box does.
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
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
          "{{0x}} Letters.wsc", "zebra.WSC", "Apple.wsc", "notes.txt", "orphan.wscx"}) {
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

TEST_CASE("a scheme with WORMHEAD rules writes a WA-identical .wsc and a .wscx sidecar, and reads both back",
          "[user-schemes]") {
    const SchemesFolder game;
    const wh::assets::WormheadRules rules{
        .turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS,
        .turn_end = wh::assets::WormheadTurnEndPolicy::IMMEDIATE,
        .fog_of_war = wh::assets::WormheadFogOfWarRule{.radius = 640, .cell_size = 8, .line_of_sight = false},
    };
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    scheme.set_wormhead_rules(rules);

    REQUIRE(wh::game::save_user_scheme(game.folder.root(), "Sim", scheme));
    CHECK(game.files() == std::vector<std::string>{"Sim.wsc", "Sim.wscx"});

    // The .wsc file stays byte-identical to WA 3.8.1's format.
    wh::assets::SchemeBody body;
    std::ranges::copy(scheme.bytes(), body.bytes.begin());
    CHECK(game.bytes_of("Sim.wsc") == wh::assets::write_scheme(body));

    const auto expected_rules = wh::assets::write_wormhead_rules(rules);
    REQUIRE(expected_rules.has_value());
    CHECK(game.bytes_of("Sim.wscx") == *expected_rules);

    const std::vector<UserScheme> schemes = wh::game::read_user_schemes(game.folder.root());
    REQUIRE(schemes.size() == 1);
    REQUIRE(schemes[0].scheme.has_value());
    CHECK(schemes[0].scheme->has_wormhead_rules());
    CHECK(schemes[0].scheme->wormhead_rules() == rules);
    CHECK(*schemes[0].scheme == MatchScheme::from_file("Sim", scheme.bytes(), rules));
}

TEST_CASE("a WA-only scheme writes no .wscx and removes any stale one in any case", "[user-schemes]") {
    const SchemesFolder game;
    const wh::assets::WormheadRules rules{.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS};
    const auto encoded_rules = wh::assets::write_wormhead_rules(rules);
    REQUIRE(encoded_rules.has_value());
    game.put("Mine.wsc", builtin_file(2));
    game.put("mine.WSCX", *encoded_rules);

    const MatchScheme wa_scheme(wh::assets::test::made_builtin_schemes());
    REQUIRE(wh::game::save_user_scheme(game.folder.root(), "Mine", wa_scheme));
    CHECK(game.files() == std::vector<std::string>{"Mine.wsc"});

    const std::vector<UserScheme> schemes = wh::game::read_user_schemes(game.folder.root());
    REQUIRE(schemes.size() == 1);
    REQUIRE(schemes[0].scheme.has_value());
    CHECK_FALSE(schemes[0].scheme->has_wormhead_rules());
}

TEST_CASE("a scheme reads a matching .wscx in any case, and an empty valid rules block means none", "[user-schemes]") {
    const SchemesFolder game;
    const wh::assets::WormheadRules rules{.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS};
    const auto encoded_rules = wh::assets::write_wormhead_rules(rules);
    REQUIRE(encoded_rules.has_value());
    game.put("Upper.wsc", builtin_file(2));
    game.put("UPPER.WSCX", *encoded_rules);
    game.put("Empty.wsc", builtin_file(2));
    game.put("Empty.wscx", std::vector<std::uint8_t>{wh::assets::WORMHEAD_RULES_VERSION});

    const std::vector<UserScheme> schemes = wh::game::read_user_schemes(game.folder.root());
    REQUIRE(schemes.size() == 2);
    CHECK(schemes[0].file == "Empty");
    REQUIRE(schemes[0].scheme.has_value());
    CHECK_FALSE(schemes[0].scheme->has_wormhead_rules());
    CHECK(schemes[1].file == "Upper");
    REQUIRE(schemes[1].scheme.has_value());
    CHECK(schemes[1].scheme->wormhead_rules() == rules);
}

TEST_CASE("an orphan .wscx is never listed and does not count as a user scheme", "[user-schemes]") {
    const SchemesFolder game;
    const auto encoded_rules = wh::assets::write_wormhead_rules(
        wh::assets::WormheadRules{.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS});
    REQUIRE(encoded_rules.has_value());
    game.put("Ghost.wscx", *encoded_rules);

    CHECK(wh::game::read_user_schemes(game.folder.root()).empty());
    CHECK_FALSE(wh::game::has_user_scheme(game.folder.root(), "Ghost"));
}

TEST_CASE("a corrupt or oversized .wscx reports an error instead of dropping the rules", "[user-schemes]") {
    const SchemesFolder game;
    const auto valid = wh::assets::write_wormhead_rules(
        wh::assets::WormheadRules{.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS});
    REQUIRE(valid.has_value());
    std::vector<std::uint8_t> duplicate = *valid;
    duplicate.insert(duplicate.end(), valid->begin() + 1, valid->end());
    std::vector<std::uint8_t> truncated = *valid;
    truncated.pop_back();
    std::vector<std::uint8_t> bad_range = *valid;
    bad_range.at(4) = 9;
    std::vector<std::uint8_t> wrong_length = *valid;
    wrong_length.at(2) = 3;
    wrong_length.pop_back();

    game.put("a.wsc", builtin_file(2));
    game.put("a.wscx", std::vector<std::uint8_t>{});
    game.put("b.wsc", builtin_file(2));
    game.put("b.wscx", std::vector<std::uint8_t>{99});
    game.put("c.wsc", builtin_file(2));
    game.put("c.wscx", std::vector<std::uint8_t>{wh::assets::WORMHEAD_RULES_VERSION, 99, 0});
    game.put("d.wsc", builtin_file(2));
    game.put("d.wscx", duplicate);
    game.put("e.wsc", builtin_file(2));
    game.put("e.wscx", truncated);
    game.put("f.wsc", builtin_file(2));
    game.put("f.wscx", wrong_length);
    game.put("g.wsc", builtin_file(2));
    game.put("g.wscx", bad_range);
    game.put("h.wsc", builtin_file(2));
    game.put("h.wscx", std::vector<std::uint8_t>(5000, wh::assets::WORMHEAD_RULES_VERSION));

    const std::vector<UserScheme> schemes = wh::game::read_user_schemes(game.folder.root());
    REQUIRE(schemes.size() == 8);
    CHECK(schemes[0].scheme.error() == "User\\Schemes\\a.wscx can't be read: it is empty");
    CHECK(schemes[1].scheme.error() == "User\\Schemes\\b.wscx can't be read: it uses an unsupported rules version");
    CHECK(schemes[2].scheme.error() ==
          "User\\Schemes\\c.wscx can't be read: it holds a rule this version doesn't know");
    CHECK(schemes[3].scheme.error() == "User\\Schemes\\d.wscx can't be read: a rule appears in it twice");
    CHECK(schemes[4].scheme.error() == "User\\Schemes\\e.wscx can't be read: it is cut short");
    CHECK(schemes[5].scheme.error() == "User\\Schemes\\f.wscx can't be read: a rule in it has the wrong length");
    CHECK(schemes[6].scheme.error() == "User\\Schemes\\g.wscx can't be read: a rule in it is out of its range");
    CHECK(schemes[7].scheme.error() == "User\\Schemes\\h.wscx can't be read: it is too large");
}

TEST_CASE("invalid WORMHEAD rules fail before writing .wsc, and a failed new .wscx cleans up .wsc", "[user-schemes]") {
    const SchemesFolder game;
    MatchScheme invalid(wh::assets::test::made_builtin_schemes());
    invalid.set_wormhead_rules(wh::assets::WormheadRules{
        .fog_of_war = wh::assets::WormheadFogOfWarRule{.radius = 0, .cell_size = 8, .line_of_sight = true},
    });
    const auto bad = wh::game::save_user_scheme(game.folder.root(), "Bad", invalid);
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error() == "User\\Schemes\\Bad.wscx can't be written: a rule in it is out of its range");
    CHECK(game.files().empty());

    // Invalid rules also leave an existing scheme and its sidecar untouched.
    const auto existing_rules = wh::assets::write_wormhead_rules(
        wh::assets::WormheadRules{.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS});
    REQUIRE(existing_rules.has_value());
    game.put("Keep.wsc", builtin_file(2));
    game.put("Keep.wscx", *existing_rules);
    const auto bad_over = wh::game::save_user_scheme(game.folder.root(), "Keep", invalid);
    REQUIRE_FALSE(bad_over.has_value());
    CHECK(bad_over.error() == "User\\Schemes\\Keep.wscx can't be written: a rule in it is out of its range");
    CHECK(game.bytes_of("Keep.wsc") == builtin_file(2));
    CHECK(game.bytes_of("Keep.wscx") == *existing_rules);

    MatchScheme valid(wh::assets::test::made_builtin_schemes());
    valid.set_wormhead_rules(wh::assets::WormheadRules{.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS});
    std::filesystem::create_directories(game.schemes / "Blocked.wscx.new" / "in the way");
    const auto blocked = wh::game::save_user_scheme(game.folder.root(), "Blocked", valid);
    REQUIRE_FALSE(blocked.has_value());
    CHECK(blocked.error().starts_with("User\\Schemes\\Blocked.wscx "));
    CHECK(game.files() == std::vector<std::string>{"Blocked.wscx.new", "Keep.wsc", "Keep.wscx"});

    // A stale .wscx directory fails deletion cleanly and leaves an existing .wsc intact.
    const std::vector<std::uint8_t> original_wa = builtin_file(1);
    game.put("DirSidecar.wsc", original_wa);
    std::filesystem::create_directories(game.schemes / "DirSidecar.wscx");
    const auto stale_dir = wh::game::save_user_scheme(game.folder.root(), "DirSidecar",
                                                      MatchScheme(wh::assets::test::made_builtin_schemes()));
    REQUIRE_FALSE(stale_dir.has_value());
    CHECK(stale_dir.error().starts_with("User\\Schemes\\DirSidecar.wscx can't be deleted: "));
    CHECK(game.bytes_of("DirSidecar.wsc") == original_wa);
    CHECK(std::filesystem::is_directory(game.schemes / "DirSidecar.wscx"));

    // Overwriting an existing scheme when .wscx.new is blocked preserves both original files.
    const auto old_rules = wh::assets::write_wormhead_rules(
        wh::assets::WormheadRules{.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS});
    REQUIRE(old_rules.has_value());
    const std::vector<std::uint8_t> old_scheme = builtin_file(1);
    game.put("Over.wsc", old_scheme);
    game.put("Over.wscx", *old_rules);
    std::filesystem::create_directories(game.schemes / "Over.wscx.new" / "in the way");
    MatchScheme updated(wh::assets::test::made_builtin_schemes());
    updated.set_wormhead_rules(wh::assets::WormheadRules{
        .fog_of_war = wh::assets::WormheadFogOfWarRule{.radius = 640, .cell_size = 8, .line_of_sight = true},
    });
    const auto blocked_over = wh::game::save_user_scheme(game.folder.root(), "Over", updated);
    REQUIRE_FALSE(blocked_over.has_value());
    CHECK(blocked_over.error().starts_with("User\\Schemes\\Over.wscx "));
    CHECK(game.bytes_of("Over.wsc") == old_scheme);
    CHECK(game.bytes_of("Over.wscx") == *old_rules);

    // An existing .wsc too large to snapshot fails before touching either file.
    const std::vector<std::uint8_t> huge_scheme(5000, 0x42);
    game.put("Huge.wsc", huge_scheme);
    game.put("Huge.wscx", *old_rules);
    const auto huge_over = wh::game::save_user_scheme(game.folder.root(), "Huge", updated);
    REQUIRE_FALSE(huge_over.has_value());
    CHECK(huge_over.error() == "User\\Schemes\\Huge.wsc can't be replaced: the existing file is too large to back up");
    CHECK(game.bytes_of("Huge.wsc") == huge_scheme);
    CHECK(game.bytes_of("Huge.wscx") == *old_rules);
}

TEST_CASE("deleting a scheme removes its .wscx sidecar in any case, and keeps .wsc when .wscx fails",
          "[user-schemes]") {
    const SchemesFolder game;
    const auto encoded_rules = wh::assets::write_wormhead_rules(
        wh::assets::WormheadRules{.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS});
    REQUIRE(encoded_rules.has_value());
    game.put("Sim.wsc", builtin_file(2));
    game.put("SIM.WSCX", *encoded_rules);
    game.put("Other.wsc", builtin_file(2));
    game.put("Other.wscx", *encoded_rules);

    REQUIRE(wh::game::delete_user_scheme(game.folder.root(), "sim"));
    CHECK(game.files() == std::vector<std::string>{"Other.wsc", "Other.wscx"});

    game.put("Blocked.wsc", builtin_file(2));
    std::filesystem::create_directories(game.schemes / "Blocked.wscx");
    const auto blocked = wh::game::delete_user_scheme(game.folder.root(), "Blocked");
    REQUIRE_FALSE(blocked.has_value());
    CHECK(blocked.error().starts_with("User\\Schemes\\Blocked.wscx can't be deleted: "));
    CHECK(wh::game::has_user_scheme(game.folder.root(), "Blocked"));
    CHECK(game.bytes_of("Blocked.wsc") == builtin_file(2));
    CHECK(std::filesystem::is_directory(game.schemes / "Blocked.wscx"));

#if defined(_WIN32)
    // A failed .wsc delete restores the moved .wscx intact even when .wscx.new
    // is blocked and the first backup slot (.wh-del-0.tmp) is already taken.
    game.put("Locked.wsc", builtin_file(2));
    game.put("Locked.wscx", *encoded_rules);
    game.put(".wh-del-0.tmp", builtin_file(1));
    std::filesystem::create_directories(game.schemes / "Locked.wscx.new");
    {
        std::ifstream held(game.schemes / "Locked.wsc", std::ios::binary);
        REQUIRE(held.is_open());
        const auto locked = wh::game::delete_user_scheme(game.folder.root(), "Locked");
        REQUIRE_FALSE(locked.has_value());
        CHECK(locked.error().starts_with("User\\Schemes\\Locked.wsc "));
    }
    CHECK(game.bytes_of("Locked.wsc") == builtin_file(2));
    CHECK(game.bytes_of("Locked.wscx") == *encoded_rules);
    CHECK(game.bytes_of(".wh-del-0.tmp") == builtin_file(1));
    CHECK(std::filesystem::is_directory(game.schemes / "Locked.wscx.new"));
    CHECK_FALSE(std::filesystem::exists(game.schemes / ".wh-del-1.tmp"));
#else
    // Deleting a scheme whose .wscx is a symlink to a directory removes the
    // symlink and leaves the target directory intact.
    const std::filesystem::path target_dir = game.folder.root() / "TargetRulesDir";
    std::filesystem::create_directories(target_dir);
    std::ofstream(target_dir / "keep.txt") << "keep";
    game.put("DirLink.wsc", builtin_file(2));
    std::filesystem::create_symlink(target_dir, game.schemes / "DirLink.wscx");
    REQUIRE(wh::game::delete_user_scheme(game.folder.root(), "DirLink"));
    CHECK_FALSE(wh::game::has_user_scheme(game.folder.root(), "DirLink"));
    CHECK_FALSE(std::filesystem::is_symlink(game.schemes / "DirLink.wscx"));
    CHECK(std::filesystem::is_regular_file(target_dir / "keep.txt"));

    // A long scheme name (247 + 5 = 252 bytes) deletes cleanly using a short
    // bounded backup name rather than appending ".del" past 255 bytes.
    const std::string long_name(247, 'a');
    game.put(long_name + ".wsc", builtin_file(2));
    game.put(long_name + ".wscx", *encoded_rules);
    game.put(".wh-del-0.tmp", builtin_file(1));
    std::error_code probe_error;
    const bool case_sensitive = !std::filesystem::exists(game.schemes / ".WH-DEL-0.TMP", probe_error);
    if (case_sensitive) {
        game.put(".WH-DEL-0.TMP", builtin_file(3));
    }
    REQUIRE(wh::game::delete_user_scheme(game.folder.root(), long_name));
    CHECK_FALSE(wh::game::has_user_scheme(game.folder.root(), long_name));
    CHECK_FALSE(std::filesystem::exists(game.schemes / (long_name + ".wscx")));
    CHECK(game.bytes_of(".wh-del-0.tmp") == builtin_file(1));
    if (case_sensitive) {
        CHECK(game.bytes_of(".WH-DEL-0.TMP") == builtin_file(3));
    }
    CHECK_FALSE(std::filesystem::exists(game.schemes / ".wh-del-1.tmp"));

    // Existing POSIX scheme files containing ':' can still be deleted.
    game.put("Mine:Local.wsc", builtin_file(2));
    game.put("Mine:Local.wscx", *encoded_rules);
    REQUIRE(wh::game::delete_user_scheme(game.folder.root(), "Mine:Local"));
    CHECK_FALSE(wh::game::has_user_scheme(game.folder.root(), "Mine:Local"));
    CHECK_FALSE(std::filesystem::exists(game.schemes / "Mine:Local.wscx"));
#endif
}

TEST_CASE("aliased .wsc and .wscx siblings are refused on read, save and delete", "[user-schemes]") {
    const SchemesFolder game;
    const std::vector<std::uint8_t> original = builtin_file(2);
    game.put("Alias.wsc", original);
    std::error_code linked;
    std::filesystem::create_hard_link(game.schemes / "Alias.wsc", game.schemes / "Alias.wscx", linked);
    REQUIRE_FALSE(linked);

    const std::vector<UserScheme> listed = wh::game::read_user_schemes(game.folder.root());
    REQUIRE(listed.size() == 1);
    REQUIRE_FALSE(listed[0].scheme.has_value());
    CHECK(listed[0].scheme.error() == "User\\Schemes\\Alias.wsc and User\\Schemes\\Alias.wscx refer to the same file");

    MatchScheme updated(wh::assets::test::made_builtin_schemes());
    updated.set_wormhead_rules(wh::assets::WormheadRules{.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS});
    const auto saved = wh::game::save_user_scheme(game.folder.root(), "Alias", updated);
    REQUIRE_FALSE(saved.has_value());
    CHECK(saved.error() == "User\\Schemes\\Alias.wsc and User\\Schemes\\Alias.wscx refer to the same file");
    CHECK(game.bytes_of("Alias.wsc") == original);

    const auto deleted = wh::game::delete_user_scheme(game.folder.root(), "Alias");
    REQUIRE_FALSE(deleted.has_value());
    CHECK(deleted.error() == "User\\Schemes\\Alias.wsc and User\\Schemes\\Alias.wscx refer to the same file");
    CHECK(game.bytes_of("Alias.wsc") == original);
    CHECK(game.bytes_of("Alias.wscx") == original);

    // A staging .new path aliased to the scheme or sidecar is also refused.
    game.put("Staged.wsc", original);
    std::filesystem::create_hard_link(game.schemes / "Staged.wsc", game.schemes / "Staged.wscx.new", linked);
    REQUIRE_FALSE(linked);
    const auto staged = wh::game::save_user_scheme(game.folder.root(), "Staged", updated);
    REQUIRE_FALSE(staged.has_value());
    CHECK(staged.error() == "User\\Schemes\\Staged.wsc staging file refers to an existing scheme or rules file");
    CHECK(game.bytes_of("Staged.wsc") == original);
}

TEST_CASE("multiple case variants of .wscx are rejected on read, save and delete", "[user-schemes]") {
    const SchemesFolder game;
    const auto encoded_rules = wh::assets::write_wormhead_rules(
        wh::assets::WormheadRules{.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS});
    REQUIRE(encoded_rules.has_value());
    const std::vector<std::uint8_t> original = builtin_file(2);
    game.put("Dup.wsc", original);
    game.put("Dup.wscx", *encoded_rules);
    std::error_code error;
    if (std::filesystem::exists(game.schemes / "DUP.WSCX", error)) {
        SKIP("filesystem is case-insensitive");
    }

    game.put("DUP.WSCX", *encoded_rules);
    const std::vector<UserScheme> listed = wh::game::read_user_schemes(game.folder.root());
    REQUIRE(listed.size() == 1);
    REQUIRE_FALSE(listed[0].scheme.has_value());
    CHECK(listed[0].scheme.error().starts_with("User\\Schemes\\Dup.wscx has more than one matching file: "));

    const auto saved =
        wh::game::save_user_scheme(game.folder.root(), "Dup", MatchScheme(wh::assets::test::made_builtin_schemes()));
    REQUIRE_FALSE(saved.has_value());
    CHECK(saved.error().starts_with("User\\Schemes\\Dup.wscx has more than one matching file: "));
    CHECK(game.bytes_of("Dup.wsc") == original);

    const auto deleted = wh::game::delete_user_scheme(game.folder.root(), "Dup");
    REQUIRE_FALSE(deleted.has_value());
    CHECK(deleted.error().starts_with("User\\Schemes\\Dup.wscx has more than one matching file: "));
    CHECK(game.files() == std::vector<std::string>{"DUP.WSCX", "Dup.wsc", "Dup.wscx"});

    // Ambiguous .wsc case variants are also rejected on delete.
    game.put("Two.wsc", original);
    game.put("TWO.WSC", original);
    const auto deleted_two = wh::game::delete_user_scheme(game.folder.root(), "Two");
    REQUIRE_FALSE(deleted_two.has_value());
    CHECK(deleted_two.error().starts_with("User\\Schemes\\Two.wsc has more than one matching file: "));
    CHECK(game.bytes_of("Two.wsc") == original);
    CHECK(game.bytes_of("TWO.WSC") == original);
}
