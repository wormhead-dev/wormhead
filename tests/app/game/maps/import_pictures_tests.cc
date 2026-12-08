// SPDX-License-Identifier: GPL-3.0-or-later
// The pictures in the game's User\Import: listed as WA's Import lists them,
// and read by their extensions.
#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/pictures/rgb_picture.hh>
#include <wh/game/maps/import_pictures.hh>

#include <support/paletted_bmp.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <span>
#include <string>
#include <vector>

using wh::assets::Rgb;
using wh::assets::RgbPicture;
using wh::testing::TempFolder;

namespace {

// A game folder of the tests' own, with a User\Import.
struct ImportFolder {
    TempFolder folder{"wh-app-game-tests"};
    std::filesystem::path pictures = folder.root() / "User" / "Import";

    ImportFolder() { std::filesystem::create_directories(pictures); }

    void put(const std::filesystem::path& name, std::span<const std::uint8_t> bytes) const {
        std::ofstream out(pictures / name, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
};

// A 3 x 2 BMP, red but its top left pixel, green.
constexpr Rgb RED{.red = 200, .green = 10, .blue = 10};
constexpr Rgb GREEN{.red = 10, .green = 200, .blue = 10};

std::vector<std::uint8_t> small_bmp() {
    std::array<Rgb, wh::assets::test::PALETTED_BMP_COLOURS> table{};
    table[1] = RED;
    table[2] = GREEN;
    return wh::assets::test::paletted_bmp(3, 2, table, 1, 2);
}

}  // namespace

TEST_CASE("Import lists User\\Import's .bmp, .jpg, .pcx and .tga files, in byte order", "[game]") {
    const ImportFolder folder;
    const std::vector<std::uint8_t> bytes{1};
    for (const char* name : {"b.BMP", "a.jpg", "Z.pcx", "c.tga", "d.png", "e.bmp.txt", "f.Tga"}) {
        folder.put(name, bytes);
    }
    std::filesystem::create_directories(folder.pictures / "g.bmp");
    std::filesystem::create_directories(folder.pictures / "Deeper");
    folder.put("Deeper/h.bmp", bytes);

    CHECK(wh::game::import_pictures(folder.folder.root()) ==
          std::vector<std::string>{"Z.pcx", "a.jpg", "b.BMP", "c.tga", "f.Tga"});

    // Without the folder, there is none.
    const TempFolder empty("wh-app-game-tests");
    CHECK(wh::game::import_pictures(empty.root()).empty());
}

TEST_CASE("an imported picture reads to its pixels, or says why not", "[game]") {
    const ImportFolder folder;
    folder.put("Small.BMP", small_bmp());
    const auto picture = wh::game::read_import_picture(folder.folder.root(), "Small.BMP");
    REQUIRE(picture);
    CHECK(*picture == RgbPicture{.width = 3, .height = 2, .pixels = {GREEN, RED, RED, RED, RED, RED}});

    CHECK(wh::game::read_import_picture(folder.folder.root(), "Missing.bmp").error() ==
          "User\\Import\\Missing.bmp can't be read");
    // Only the four types are read, whatever the file holds.
    folder.put("Small.png", small_bmp());
    CHECK(wh::game::read_import_picture(folder.folder.root(), "Small.png").error() ==
          "User\\Import\\Small.png can't be read");

    folder.put("Junk.tga", std::vector<std::uint8_t>{1, 2, 3});
    const auto junk = wh::game::read_import_picture(folder.folder.root(), "Junk.tga");
    REQUIRE_FALSE(junk);
    CHECK(junk.error().starts_with("User\\Import\\Junk.tga can't be imported: "));
}
