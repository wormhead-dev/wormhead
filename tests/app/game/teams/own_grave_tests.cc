// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/team.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/own_grave.hh>

#include <support/bytes_builder.hh>
#include <support/paletted_bmp.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

using wh::assets::Rgb;
using wh::assets::test::Bytes;
using wh::assets::test::paletted_bmp;
using wh::filesystem::GameFolder;
using wh::game::own_graves;
using wh::testing::TempFolder;

namespace {

constexpr auto GRAVE_WIDTH = static_cast<std::int32_t>(wh::assets::GravePicture::WIDTH);
constexpr auto GRAVE_HEIGHT = static_cast<std::int32_t>(wh::assets::GravePicture::HEIGHT);
constexpr std::size_t COLOURS = 256;

// A palette of 256 different colours.
std::array<Rgb, COLOURS> palette() {
    std::array<Rgb, COLOURS> colours{};
    for (std::size_t index = 0; index < COLOURS; ++index) {
        const auto level = static_cast<std::uint8_t>(index);
        colours[index] = Rgb{.red = level, .green = static_cast<std::uint8_t>(0xFF - level), .blue = 0};
    }

    return colours;
}

// A file of User\Graves that reads as a grave, at `width` by `height`.
Bytes grave_file(std::int32_t width = GRAVE_WIDTH, std::int32_t height = GRAVE_HEIGHT) {
    return paletted_bmp(width, height, palette(), 2, 4);
}

std::vector<std::string> names_of(const std::vector<wh::game::OwnGrave>& graves) {
    std::vector<std::string> names;
    names.reserve(graves.size());
    for (const auto& grave : graves) {
        names.push_back(grave.name);
    }

    return names;
}

}  // namespace

TEST_CASE("the editor lists User\\Graves's graves by name, in order ignoring case", "[own-grave]") {
    const TempFolder root("wh-own-grave");
    const GameFolder folder(root.root());
    CHECK(own_graves(folder).empty());

    const Bytes skull = paletted_bmp(GRAVE_WIDTH, GRAVE_HEIGHT, palette(), 7, 8);
    REQUIRE(folder.write("User\\Graves\\skull.bmp", skull));
    REQUIRE(folder.write("User\\Graves\\Bones.BMP", grave_file()));
    // Not a grave: the wrong size, not a picture, not a BMP, or in a folder.
    REQUIRE(folder.write("User\\Graves\\tall.bmp", grave_file(GRAVE_WIDTH, GRAVE_HEIGHT + 1)));
    REQUIRE(folder.write("User\\Graves\\broken.bmp", Bytes{'B', 'M'}));
    REQUIRE(folder.write("User\\Graves\\notes.txt", grave_file()));
    REQUIRE(folder.write("User\\Graves\\Inner\\cross.bmp", grave_file()));
    // A name of 32 characters is listed, one of 33 isn't.
    const std::string longest(32, 'x');
    REQUIRE(folder.write(std::format("User\\Graves\\{}.bmp", longest), grave_file()));
    REQUIRE(folder.write(std::format("User\\Graves\\{}.bmp", std::string(33, 'y')), grave_file()));
    // A name that isn't ASCII, as WA's narrow listing sees it.
    const std::filesystem::path graves_folder = folder.root() / "User" / "Graves";
    const std::filesystem::path cross(u8"Kreuz\u00e9");
    REQUIRE(folder.write("User\\Graves\\cross.bmp", grave_file()));
    std::filesystem::rename(graves_folder / "cross.bmp", graves_folder / std::filesystem::path(u8"Kreuz\u00e9.bmp"));

    const auto graves = own_graves(folder);
    CHECK(names_of(graves) == std::vector<std::string>{"Bones", cross.string(), "skull", longest});
    REQUIRE(graves.size() == 4);
    // Its picture as the team keeps it.
    const auto kept = wh::assets::read_grave_picture(skull);
    REQUIRE(kept.has_value());
    CHECK(graves[2].picture == kept.value().picture);
}

TEST_CASE("the editor lists the first 144 graves of User\\Graves, 150 with the game's six", "[own-grave]") {
    const TempFolder root("wh-own-grave");
    const GameFolder folder(root.root());
    constexpr std::size_t MOST = 144;
    // A file that isn't a grave's picture doesn't count.
    REQUIRE(folder.write("User\\Graves\\a.bmp", Bytes{'B', 'M'}));
    for (std::size_t grave = 0; grave <= MOST; ++grave) {
        REQUIRE(folder.write(std::format("User\\Graves\\g{:03}.bmp", grave), grave_file()));
    }

    const auto graves = own_graves(folder);
    REQUIRE(graves.size() == MOST);
    CHECK(graves.front().name == "g000");
    CHECK(graves.back().name == "g143");
}
