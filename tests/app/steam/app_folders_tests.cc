// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/steam/app_folders.hh>
#include <wh/utils/utf8.hh>

#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

using wh::steam::app_folders;
using wh::testing::TempFolder;

namespace {

constexpr std::uint32_t APP_ID = 217200;
constexpr std::string_view MANIFEST = "steamapps/appmanifest_217200.acf";

void write(const std::filesystem::path& file, std::string_view text) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

// Steam's text is UTF-8, with the path's backslashes doubled.
std::string escaped(const std::filesystem::path& path) {
    std::string text;
    for (const char letter : wh::utils::utf8_text(path)) {
        if (letter == '\\') {
            text += '\\';
        }

        text += letter;
    }

    return text;
}

void list_libraries(const std::filesystem::path& steam, const std::vector<std::filesystem::path>& libraries) {
    std::string text = "\"libraryfolders\"\n{\n";
    for (std::size_t at = 0; at < libraries.size(); ++at) {
        text += std::format("\t\"{}\"\n\t{{\n\t\t\"path\"\t\t\"{}\"\n\t}}\n", at, escaped(libraries[at]));
    }

    write(steam / "steamapps/libraryfolders.vdf", text + "}\n");
}

// The app installed in `library` under `folder`.
std::filesystem::path install(const std::filesystem::path& library, std::string_view folder) {
    write(library / MANIFEST,
          std::format("\"AppState\"\n{{\n\t\"appid\"\t\t\"217200\"\n\t\"installdir\"\t\t\"{}\"\n}}\n", folder));
    const std::filesystem::path app = library / "steamapps/common" / folder;
    std::filesystem::create_directories(app);
    return app;
}

using Folders = std::vector<std::filesystem::path>;

}  // namespace

TEST_CASE("the app is found in the Steam folder's own library", "[app]") {
    const TempFolder temp("wh-app-steam-tests");
    const std::filesystem::path steam = temp.root() / "Steam";
    const std::filesystem::path game = install(steam, "Worms Armageddon");
    const Folders folders{steam};
    CHECK(app_folders(folders, APP_ID) == Folders{game});
}

TEST_CASE("the app is found in another library libraryfolders.vdf lists, by its UTF-8 path", "[app]") {
    const TempFolder temp("wh-app-steam-tests");
    const std::filesystem::path steam = temp.root() / "Steam";
    const std::filesystem::path library = temp.root() / std::filesystem::path(u8"Gry \u0142");
    list_libraries(steam, {steam, library});
    const std::filesystem::path game = install(library, "WA");
    const Folders folders{temp.root() / "no Steam here", steam};
    CHECK(app_folders(folders, APP_ID) == Folders{game});
}

TEST_CASE("a list from before 2021 names its libraries by number", "[app]") {
    const TempFolder temp("wh-app-steam-tests");
    const std::filesystem::path steam = temp.root() / "Steam";
    const std::filesystem::path library = temp.root() / "SteamLibrary";
    write(steam / "steamapps/libraryfolders.vdf",
          std::format("\"LibraryFolders\"\n{{\n\t\"TimeNextStatsReport\"\t\t\"1\"\n\t\"1\"\t\t\"{}\"\n}}\n",
                      escaped(library)));
    const std::filesystem::path game = install(library, "Worms Armageddon");
    const Folders folders{steam};
    CHECK(app_folders(folders, APP_ID) == Folders{game});
}

TEST_CASE("every install is found, the Steam folder's own first", "[app]") {
    const TempFolder temp("wh-app-steam-tests");
    const std::filesystem::path steam = temp.root() / "Steam";
    const std::filesystem::path library = temp.root() / "SteamLibrary";
    list_libraries(steam, {library});
    const std::filesystem::path first = install(steam, "Worms Armageddon");
    const std::filesystem::path second = install(library, "Worms Armageddon");
    const Folders folders{steam};
    CHECK(app_folders(folders, APP_ID) == Folders{first, second});
    CHECK(app_folders(folders, APP_ID + 1).empty());
}

TEST_CASE("nothing is found without an install, or with broken or empty files", "[app]") {
    const TempFolder temp("wh-app-steam-tests");
    const std::filesystem::path steam = temp.root() / "Steam";
    const Folders folders{steam};

    SECTION("no Steam folder") {
        CHECK(app_folders({}, APP_ID).empty());
        CHECK(app_folders(folders, APP_ID).empty());
    }

    SECTION("a broken library list and no manifest") {
        write(steam / "steamapps/libraryfolders.vdf", "\"libraryfolders\" {");
        CHECK(app_folders(folders, APP_ID).empty());
    }

    SECTION("a broken manifest") {
        write(steam / MANIFEST, "\"AppState\" { \"installdir\" ");
        CHECK(app_folders(folders, APP_ID).empty());
    }

    SECTION("a manifest without an install folder") {
        write(steam / MANIFEST, "\"AppState\" { \"appid\" \"217200\" }");
        CHECK(app_folders(folders, APP_ID).empty());
    }

    SECTION("an install folder that isn't there") {
        write(steam / MANIFEST, "\"AppState\" { \"installdir\" \"Worms Armageddon\" }");
        CHECK(app_folders(folders, APP_ID).empty());
    }
}
