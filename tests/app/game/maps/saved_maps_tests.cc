// SPDX-License-Identifier: GPL-3.0-or-later
// The player's saved maps in the game's User\SavedLevels: listed, loaded,
// saved and deleted as WA's Map editor does, and the names typed for them.
#include <wh/assets/maps/land.hh>
#include <wh/assets/maps/ltri_picture.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/editor_picture.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/game/files/file_name.hh>
#include <wh/game/maps/saved_maps.hh>

#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

using wh::game::FileNameError;
using wh::game::LoadedMap;
using wh::game::MapEdit;
using wh::game::SavedMapEntry;
using wh::game::SavedMapKind;
using wh::testing::TempFolder;

namespace {

// A game folder of the tests' own, with a User\SavedLevels.
struct LevelsFolder {
    TempFolder folder{"wh-app-game-tests"};
    std::filesystem::path levels = folder.root() / "User" / "SavedLevels";

    LevelsFolder() { std::filesystem::create_directories(levels); }

    void put(const std::filesystem::path& name, std::span<const std::uint8_t> bytes) const {
        std::filesystem::create_directories((levels / name).parent_path());
        std::ofstream out(levels / name, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    [[nodiscard]] std::vector<std::uint8_t> bytes_of(const std::filesystem::path& name) const {
        std::ifstream in(levels / name, std::ios::binary);
        std::vector<std::uint8_t> bytes;
        std::ranges::transform(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>(),
                               std::back_inserter(bytes), [](char unit) { return static_cast<std::uint8_t>(unit); });
        return bytes;
    }
};

wh::assets::MapHeader island() {
    return wh::assets::MapHeader{.seed = 0x1234'5678U,
                                 .object_seed = 0x0BAD'F00DU,
                                 .cavern = 1,
                                 .variant = 2,
                                 .no_indestructible_border = 1,
                                 .objects_percent = 44,
                                 .bridges_percent = 88,
                                 .water_percent = 0,
                                 .terrain_word = wh::assets::pack_terrain({.index = 7, .version = 0}),
                                 .reserved = 0,
                                 .spawn_quota = wh::assets::DEFAULT_SPAWN_QUOTA};
}

// Land of a drawn map's height, earth in its lower half.
std::vector<std::uint8_t> drawn_land(std::uint32_t width) {
    std::vector<std::uint8_t> pixels(std::size_t{width} * wh::assets::CLASSIC_MAP_HEIGHT, 0);
    std::ranges::fill(std::span(pixels).subspan(pixels.size() / 2), std::uint8_t{1});
    return wh::assets::ltri::encode(static_cast<std::uint16_t>(width), pixels);
}

SavedMapEntry folder_row(std::string name) { return {.kind = SavedMapKind::FOLDER, .name = std::move(name)}; }

SavedMapEntry map_row(std::string name) { return {.kind = SavedMapKind::MAP, .name = std::move(name)}; }

MapEdit edit_of(const wh::assets::MapHeader& map) { return MapEdit(wh::game::MatchMapSource(map)); }

// A saved map's header, loaded over a generated map.
std::expected<wh::assets::MapHeader, std::string> load_header(const std::filesystem::path& game_folder,
                                                              std::span<const std::string> folder,
                                                              std::string_view name) {
    return wh::game::load_saved_map(game_folder, folder, name, edit_of(island()))
        .transform([](const LoadedMap& loaded) { return loaded.map.map(); });
}

}  // namespace

TEST_CASE("the editor's list has the folders, Capture first at the top, then the maps, in order ignoring case",
          "[app]") {
    const LevelsFolder game;
    const std::array<std::uint8_t, 1> any{0};
    game.put("zeta.LEV", any);
    game.put("Alpha.lev", any);
    game.put("Drawn.PNG", any);
    game.put("custom.cus", any);
    game.put("Old.img", any);
    game.put("LAND2.DAT", any);
    game.put("other.dat", any);
    game.put("Mono.BIT", any);
    game.put("notes.txt", any);
    game.put(std::filesystem::path("Caves") / "Deep.LEV", any);
    game.put(std::filesystem::path("Capture") / "Shot.LEV", any);
    std::filesystem::create_directories(game.levels / "aardvark");

    CHECK(wh::game::saved_maps(game.folder.root(), {}) ==
          std::vector{folder_row("Capture"), folder_row("aardvark"), folder_row("Caves"), map_row("Alpha.lev"),
                      map_row("custom.cus"), map_row("Drawn.PNG"), map_row("LAND2.DAT"), map_row("Mono.BIT"),
                      map_row("Old.img"), map_row("zeta.LEV")});

    // Inside a folder, "<..>" leads, and Capture isn't pinned.
    const std::array<std::string, 1> caves{"Caves"};
    std::filesystem::create_directories(game.levels / "Caves" / "Capture");
    std::filesystem::create_directories(game.levels / "Caves" / "Bats");
    CHECK(wh::game::saved_maps(game.folder.root(), caves) ==
          std::vector{SavedMapEntry{.kind = SavedMapKind::UP, .name = {}}, folder_row("Bats"), folder_row("Capture"),
                      map_row("Deep.LEV")});

    // No SavedLevels, or no such folder, lists nothing but the way up.
    const TempFolder empty("wh-app-game-tests");
    CHECK(wh::game::saved_maps(empty.root(), {}).empty());
    const std::array<std::string, 1> gone{"Gone"};
    CHECK(wh::game::saved_maps(game.folder.root(), gone) ==
          std::vector{SavedMapEntry{.kind = SavedMapKind::UP, .name = {}}});
}

TEST_CASE("WA's lists leave out a name with '<', '>' or '\\'", "[app]") {
    CHECK(wh::game::listed_name("Island 1.LEV"));
    CHECK_FALSE(wh::game::listed_name("<Capture>"));
    CHECK_FALSE(wh::game::listed_name("a>b.LEV"));
    CHECK_FALSE(wh::game::listed_name("a\\b.LEV"));
}

TEST_CASE("the editor's list leaves out a folder with '<', '>' or '\\' in its name", "[app]") {
    const LevelsFolder game;
    std::error_code made;
    std::filesystem::create_directory(game.levels / "a<b", made);
    if (made) {
        SKIP("this system makes no folder with '<' in its name");
    }
    std::filesystem::create_directory(game.levels / "Caves");
    CHECK(wh::game::saved_maps(game.folder.root(), {}) == std::vector{folder_row("Caves")});
}

TEST_CASE("an island map saves as its 40-byte header and loads again, in any folder", "[app]") {
    const LevelsFolder game;
    wh::assets::MapHeader map = island();
    map.reserved = 5;
    CHECK_FALSE(wh::game::has_saved_map(game.folder.root(), "Rocks", edit_of(island())));
    REQUIRE(wh::game::save_map(game.folder.root(), "Rocks", edit_of(map)).has_value());
    CHECK(wh::game::has_saved_map(game.folder.root(), "Rocks", edit_of(island())));
    CHECK(wh::game::has_saved_map(game.folder.root(), "ROCKS", edit_of(island())));

    // The editor's Save writes the last word as 0.
    map.reserved = 0;
    const std::array<std::uint8_t, wh::assets::MAP_HEADER_BYTES> header = wh::assets::write_map_header(map);
    CHECK(game.bytes_of("Rocks.LEV") == std::vector<std::uint8_t>(header.begin(), header.end()));
    const auto loaded = load_header(game.folder.root(), {}, "Rocks.LEV");
    REQUIRE(loaded.has_value());
    CHECK(loaded.value() == map);

    // Saved again, it replaces the file; a folder's map loads by its folder.
    map.seed = 1U;
    REQUIRE(wh::game::save_map(game.folder.root(), "Rocks", edit_of(map)).has_value());
    CHECK(load_header(game.folder.root(), {}, "Rocks.LEV").value().seed == 1U);
    game.put(std::filesystem::path("Caves") / "Deep.LEV", header);
    const std::array<std::string, 1> caves{"Caves"};
    CHECK(load_header(game.folder.root(), caves, "Deep.LEV").value().seed == island().seed);

    // A file of another program with a last word that isn't 0 loads with 0
    // there, as the editor holds no last word to save or use.
    wh::assets::MapHeader odd = island();
    odd.reserved = 1;
    game.put("Odd.LEV", wh::assets::write_map_header(odd));
    CHECK(load_header(game.folder.root(), {}, "Odd.LEV").value() == island());
}

TEST_CASE("an island map that is missing or cut short doesn't load, and says why", "[app]") {
    const LevelsFolder game;
    const std::array<std::uint8_t, wh::assets::MAP_HEADER_BYTES - 1> short_file{};
    game.put("Short.LEV", short_file);
    const auto short_map = load_header(game.folder.root(), {}, "Short.LEV");
    REQUIRE_FALSE(short_map.has_value());
    CHECK(short_map.error() == "User\\SavedLevels\\Short.LEV can't be read: it is cut short");
    const auto missing = load_header(game.folder.root(), {}, "Gone.LEV");
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error() == "User\\SavedLevels\\Gone.LEV can't be read");
}

TEST_CASE("a drawn map saves as its header and land in a .BIT, and loads again", "[app]") {
    const LevelsFolder game;
    const std::vector<std::uint8_t> land = drawn_land(wh::assets::CLASSIC_MAP_WIDTH);
    MapEdit drawn = edit_of(island());
    drawn.load_drawn(island(), land);
    CHECK(wh::game::saved_map_file("Rope", drawn) == "Rope.BIT");
    REQUIRE(wh::game::save_map(game.folder.root(), "Rope", drawn).has_value());
    CHECK(wh::game::has_saved_map(game.folder.root(), "Rope", drawn));
    CHECK_FALSE(wh::game::has_saved_map(game.folder.root(), "Rope", edit_of(island())));

    const std::array<std::uint8_t, wh::assets::MAP_HEADER_BYTES> header = wh::assets::write_map_header(island());
    std::vector<std::uint8_t> expected(header.begin(), header.end());
    expected.insert(expected.end(), land.begin(), land.end());
    CHECK(game.bytes_of("Rope.BIT") == expected);

    const auto rows = wh::game::saved_maps(game.folder.root(), {});
    CHECK(std::ranges::find(rows, map_row("Rope.BIT")) != rows.end());
    const auto loaded = wh::game::load_saved_map(game.folder.root(), {}, "Rope.BIT", edit_of(island()));
    REQUIRE(loaded.has_value());
    CHECK(loaded.value().map.shapeless());
    CHECK(loaded.value().map.source() == drawn.source());
    CHECK(loaded.value().warnings.empty());
}

TEST_CASE("a .BIT loads without the bytes after its picture's end", "[app]") {
    const LevelsFolder game;
    const std::vector<std::uint8_t> land = drawn_land(wh::assets::CLASSIC_MAP_WIDTH);
    MapEdit drawn = edit_of(island());
    drawn.load_drawn(island(), land);
    std::vector<std::uint8_t> padded = drawn.saved_bit().value();
    padded.resize(padded.size() + 5000, 0xA5);
    game.put("Padded.BIT", padded);
    const auto loaded = wh::game::load_saved_map(game.folder.root(), {}, "Padded.BIT", edit_of(island()));
    REQUIRE(loaded.has_value());
    CHECK(loaded.value().map.map_file().thm == drawn.map_file().thm);
    CHECK(loaded.value().map.saved_bit() == drawn.saved_bit());
}

TEST_CASE("a .BIT no match could play doesn't load, and says why", "[app]") {
    const LevelsFolder game;
    const auto error = [&game](std::string_view name, std::span<const std::uint8_t> land) {
        const auto header = wh::assets::write_map_header(island());
        std::vector<std::uint8_t> file(header.begin(), header.end());
        file.insert(file.end(), land.begin(), land.end());
        game.put(name, file);
        const auto loaded = load_header(game.folder.root(), {}, name);
        return loaded.has_value() ? std::string() : loaded.error();
    };
    CHECK(error("None.BIT", {}) == "User\\SavedLevels\\None.BIT can't be loaded: it isn't a drawn map");
    CHECK(error("Small.BIT", drawn_land(640)) == "User\\SavedLevels\\Small.BIT can't be loaded: it isn't a drawn map");
    const std::vector<std::uint8_t> land = drawn_land(wh::assets::CLASSIC_MAP_WIDTH);
    CHECK(error("Cut.BIT", std::span(land).first(wh::assets::ltri::HEADER_SIZE)) ==
          "User\\SavedLevels\\Cut.BIT can't be loaded: it isn't a drawn map");
    const std::array<std::uint8_t, wh::assets::MAP_HEADER_BYTES - 1> short_file{};
    game.put("Short.BIT", short_file);
    CHECK(load_header(game.folder.root(), {}, "Short.BIT").error() ==
          "User\\SavedLevels\\Short.BIT can't be read: it is cut short");
}

TEST_CASE("an old island map's terrain is dated by when its file was written", "[app]") {
    // Terrain word 26 at version 0, as files before "Tools" was added name
    // their 27th terrain.
    constexpr std::uint32_t OLD_WORD = 26;
    const LevelsFolder game;
    wh::assets::MapHeader map = island();
    map.terrain_word = OLD_WORD;
    const auto header = wh::assets::write_map_header(map);
    game.put("Old.LEV", header);

    // Written now, the terrain stays.
    CHECK(load_header(game.folder.root(), {}, "Old.LEV").value().terrain_word ==
          wh::assets::pack_terrain(wh::assets::unpack_terrain(OLD_WORD)));

    // Written in 2001, before the list changed in August 2002: version -1.
    // Written in 1996, before the list of April 1999: version -2, terrain 26.
    // From the system clock to the files' clock by their two nows: MSVC's
    // file_clock has no from_sys, and libc++ has no clock_cast.
    const auto written_on = [&game](std::chrono::year_month_day day) {
        const auto file_now = std::chrono::file_clock::now();
        const auto system_now = std::chrono::system_clock::now();
        std::filesystem::last_write_time(
            game.levels / "Old.LEV", file_now + std::chrono::duration_cast<std::filesystem::file_time_type::duration>(
                                                    std::chrono::sys_days{day} - system_now));
    };
    written_on(std::chrono::year{2001} / 1 / 1);
    CHECK(load_header(game.folder.root(), {}, "Old.LEV").value().terrain_word ==
          wh::assets::pack_terrain({.index = 27, .version = -1}));
    written_on(std::chrono::year{1996} / 1 / 1);
    CHECK(load_header(game.folder.root(), {}, "Old.LEV").value().terrain_word ==
          wh::assets::pack_terrain({.index = 26, .version = -2}));
}

TEST_CASE("a saved map is deleted from its folder, and a missing one says why", "[app]") {
    const LevelsFolder game;
    const std::array<std::uint8_t, 1> any{0};
    game.put(std::filesystem::path("Caves") / "Deep.LEV", any);
    const std::array<std::string, 1> caves{"Caves"};
    REQUIRE(wh::game::delete_saved_map(game.folder.root(), caves, "Deep.LEV").has_value());
    CHECK_FALSE(std::filesystem::exists(game.levels / "Caves" / "Deep.LEV"));
    const auto again = wh::game::delete_saved_map(game.folder.root(), caves, "Deep.LEV");
    REQUIRE_FALSE(again.has_value());
    CHECK(again.error() == "User\\SavedLevels\\Caves\\Deep.LEV isn't there any more");
}

TEST_CASE("a map's name drops the editor's extensions and takes up to 255 characters", "[app]") {
    CHECK(wh::game::saved_map_name("  Rocks.lev ") == "Rocks");
    CHECK(wh::game::saved_map_name("Rocks.PNG") == "Rocks");
    CHECK(wh::game::saved_map_name("Rocks.bit") == "Rocks");
    CHECK(wh::game::saved_map_name("Rocks.Img") == "Rocks");
    CHECK(wh::game::saved_map_name("Rocks.cus") == "Rocks");
    CHECK(wh::game::saved_map_name("Rocks.wsc") == "Rocks.wsc");
    // Only the last one goes.
    CHECK(wh::game::saved_map_name("Rocks.png.lev") == "Rocks.png");
    CHECK(wh::game::saved_map_name(std::string(wh::game::MOST_MAP_NAME, 'a')).has_value());
    CHECK(wh::game::saved_map_name(std::string(wh::game::MOST_MAP_NAME + 1, 'a')) ==
          std::unexpected(FileNameError::TOO_LONG));
    CHECK(wh::game::saved_map_name(" .lev") == std::unexpected(FileNameError::EMPTY));
    CHECK(wh::game::saved_map_name("   ") == std::unexpected(FileNameError::EMPTY));
    CHECK(wh::game::saved_map_name("a/b") == std::unexpected(FileNameError::CHARACTER));
    CHECK(wh::game::saved_map_name("nul.lev") == std::unexpected(FileNameError::DEVICE));
}

namespace {

// A colour map's PNG as the editor saves one.
std::vector<std::uint8_t> colour_png(std::uint16_t colours) {
    wh::assets::MapPicture picture;
    picture.header = island();
    picture.header.spawn_quota = 50;
    picture.width = 640;
    picture.height = 32;
    picture.palette_count = colours;
    for (std::uint16_t entry = 1; entry < colours; ++entry) {
        picture.palette.at(entry) = wh::assets::Rgb{.red = static_cast<std::uint8_t>(entry), .green = 1, .blue = 1};
    }
    picture.pixels.resize(std::size_t{picture.width} * picture.height);
    for (std::size_t i = 0; i < picture.pixels.size(); ++i) {
        picture.pixels[i] = static_cast<std::uint8_t>(i % colours);
    }
    return wh::assets::write_map_png(picture).value();
}

}  // namespace

TEST_CASE("a colour map loads from a .PNG over the editor's sliders and saves as a .PNG", "[app]") {
    const LevelsFolder game;
    const auto png = colour_png(6);
    game.put(std::filesystem::path("Art") / "Drawn.png", png);
    const std::array<std::string, 1> art{"Art"};
    wh::assets::MapHeader editing = island();
    editing.bridges_percent = 10;
    editing.objects_percent = 20;
    const auto loaded = wh::game::load_saved_map(game.folder.root(), art, "Drawn.png", edit_of(editing));
    REQUIRE(loaded.has_value());
    CHECK(loaded->warnings.empty());
    const MapEdit& map = loaded->map;
    REQUIRE(map.colour());
    CHECK(map.map().spawn_quota == 50);
    CHECK(map.map().bridges_percent == 10);
    CHECK(map.map().objects_percent == 20);
    CHECK(map.picture().value().palette_count == 6);

    // Saved, it goes to the top as NAME.PNG, the PNG the map writes.
    CHECK(wh::game::saved_map_file("Drawn", map) == "Drawn.PNG");
    CHECK(wh::game::saved_map_file("Drawn", edit_of(island())) == "Drawn.LEV");
    CHECK_FALSE(wh::game::has_saved_map(game.folder.root(), "Drawn", map));
    REQUIRE(wh::game::save_map(game.folder.root(), "Drawn", map).has_value());
    CHECK(wh::game::has_saved_map(game.folder.root(), "drawn", map));
    CHECK_FALSE(wh::game::has_saved_map(game.folder.root(), "Drawn", edit_of(island())));
    CHECK(game.bytes_of("Drawn.PNG") == map.saved_png().value());
}

TEST_CASE("a .CUS loads as a colour map, and one cut short says why", "[app]") {
    const LevelsFolder game;
    constexpr std::size_t CUS_BYTES = wh::assets::MAP_HEADER_BYTES + 0x100 +
                                      (std::size_t{wh::assets::CLASSIC_MAP_WIDTH} * wh::assets::CLASSIC_MAP_HEIGHT);
    std::vector<std::uint8_t> cus(CUS_BYTES, 1);
    const auto header = wh::assets::write_map_header(island());
    std::ranges::copy(header, cus.begin());
    game.put("Old.CUS", cus);
    const auto loaded = wh::game::load_saved_map(game.folder.root(), {}, "Old.CUS", edit_of(island()));
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->map.colour());
    CHECK(loaded->map.map().seed == island().seed);
    CHECK(loaded.value().map.picture().value().palette_count == 65);

    cus.pop_back();
    game.put("Short.cus", cus);
    const auto cut = wh::game::load_saved_map(game.folder.root(), {}, "Short.cus", edit_of(island()));
    REQUIRE_FALSE(cut.has_value());
    CHECK(cut.error() == "User\\SavedLevels\\Short.cus can't be read: it is cut short");
}

TEST_CASE("an .IMG and any .DAT load as colour maps, and one that doesn't read says why", "[app]") {
    const LevelsFolder game;
    // A 640 x 32 picture of colour 1, as each file holds it.
    constexpr std::uint16_t WIDTH = 640;
    constexpr std::uint16_t HEIGHT = 32;
    const auto art = [](std::uint32_t magic) {
        std::vector<std::uint8_t> bytes;
        const auto u16 = [&bytes](std::uint32_t value) {
            bytes.push_back(static_cast<std::uint8_t>(value));
            bytes.push_back(static_cast<std::uint8_t>(value >> 8));
        };
        const auto u32 = [&u16](std::uint32_t value) {
            u16(value & 0xFFFF);
            u16(value >> 16);
        };
        if (magic == wh::assets::LAND_MAGIC) {
            for (const std::uint32_t word : {magic, 0U, std::uint32_t{WIDTH}, std::uint32_t{HEIGHT}, 1U, 0U, 18U, 0U}) {
                u32(word);
            }
        }
        u32(wh::assets::IMAGE_MAGIC);
        u32(0);
        u16(0x8008);
        u16(1);
        bytes.insert(bytes.end(), {200, 100, 50});
        u16(WIDTH);
        u16(HEIGHT);
        if (magic == wh::assets::IMAGE_MAGIC) {
            bytes.resize((bytes.size() + 3) / 4 * 4);
        }
        bytes.resize(bytes.size() + (std::size_t{WIDTH} * HEIGHT), 1);
        return bytes;
    };
    game.put("Picture.IMG", art(wh::assets::IMAGE_MAGIC));
    game.put("anything.dat", art(wh::assets::LAND_MAGIC));
    for (const std::string_view name : {"Picture.IMG", "anything.dat"}) {
        const auto loaded = wh::game::load_saved_map(game.folder.root(), {}, name, edit_of(island()));
        REQUIRE(loaded.has_value());
        REQUIRE(loaded.value().map.colour());
        CHECK(loaded.value().map.map().seed == 0);
        CHECK(loaded.value().map.picture().value().width == WIDTH);
        CHECK(loaded.value().map.picture().value().palette.at(1) ==
              wh::assets::Rgb{.red = 200, .green = 100, .blue = 50});
    }

    const std::array<std::uint8_t, 4> broken{1, 2, 3, 4};
    game.put("Broken.img", broken);
    game.put("land9.dat", broken);
    const auto bad_img = wh::game::load_saved_map(game.folder.root(), {}, "Broken.img", edit_of(island()));
    REQUIRE_FALSE(bad_img.has_value());
    CHECK(bad_img.error() == "User\\SavedLevels\\Broken.img can't be loaded: it isn't a map picture");
    const auto bad_dat = wh::game::load_saved_map(game.folder.root(), {}, "land9.dat", edit_of(island()));
    REQUIRE_FALSE(bad_dat.has_value());
    CHECK(bad_dat.error() == "User\\SavedLevels\\land9.dat can't be loaded: it isn't a map picture");
}

TEST_CASE("a .PNG that isn't a map picture doesn't load, and libpng's warnings come with one that does", "[app]") {
    const LevelsFolder game;
    const std::array<std::uint8_t, 4> not_png{1, 2, 3, 4};
    game.put("Bad.PNG", not_png);
    const auto bad = wh::game::load_saved_map(game.folder.root(), {}, "Bad.PNG", edit_of(island()));
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error() == "User\\SavedLevels\\Bad.PNG can't be loaded: it isn't a map picture");

    // A broken CRC on an ancillary chunk (tRNS, the one before the image
    // data) is only a warning.
    auto warned = colour_png(6);
    const auto trns =
        static_cast<std::size_t>(std::ranges::search(warned, std::string_view("tRNS")).begin() - warned.begin());
    warned.at(trns + 4 + 6) ^= 0xFFU;
    game.put("Warned.PNG", warned);
    const auto loaded = wh::game::load_saved_map(game.folder.root(), {}, "Warned.PNG", edit_of(island()));
    REQUIRE(loaded.has_value());
    CHECK_FALSE(loaded->warnings.empty());
    CHECK(loaded->map.colour());
}

TEST_CASE("a colour map of a size no match plays isn't saved, and says why", "[app]") {
    const LevelsFolder game;
    MapEdit small = edit_of(island());
    wh::assets::PalettedPicture picture{.width = 16, .height = 8, .palette = {}, .palette_count = 2, .pixels = {}};
    picture.pixels.assign(std::size_t{16} * 8, 1);
    small.load_picture(picture);
    const auto saved = wh::game::save_map(game.folder.root(), "Small", small);
    REQUIRE_FALSE(saved.has_value());
    CHECK(saved.error() == "User\\SavedLevels\\Small.PNG isn't saved: no match plays a map of 16 x 8");
    CHECK_FALSE(std::filesystem::exists(game.levels / "Small.PNG"));
}

TEST_CASE("a colour map of more than 113 colours isn't saved, and says why", "[app]") {
    const LevelsFolder game;
    game.put("Many.PNG", colour_png(120));
    const auto loaded = wh::game::load_saved_map(game.folder.root(), {}, "Many.PNG", edit_of(island()));
    REQUIRE(loaded.has_value());
    const auto saved = wh::game::save_map(game.folder.root(), "Many2", loaded->map);
    REQUIRE_FALSE(saved.has_value());
    CHECK(saved.error() == "User\\SavedLevels\\Many2.PNG isn't saved: the map has more than 113 colours");
    CHECK_FALSE(std::filesystem::exists(game.levels / "Many2.PNG"));
}
