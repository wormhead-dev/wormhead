// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::build_match_art: the match's art in the game's loading order,
// the banks' colours set into the palette.
#include <wh/renderer/art/match_art.hh>

#include <support/font_record.hh>
#include <support/image_record.hh>
#include <support/sprite_record.hh>
#include <support/test_archive.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <variant>
#include <vector>

using wh::assets::Rgb;
using wh::renderer::MatchArtProblem;
using wh::renderer::SpriteKind;
using wh::renderer::testing::FrameRecord;
using wh::renderer::testing::image_record;
using wh::renderer::testing::land_record;
using wh::renderer::testing::sprite_record;
using wh::renderer::testing::StoredRecord;
using wh::renderer::testing::test_archive;

namespace {

constexpr Rgb RED{200, 0, 0};
constexpr Rgb BLUE{0, 0, 200};

std::vector<std::uint8_t> sprite() {
    return sprite_record(2, 1, {FrameRecord{.right = 2, .bottom = 1, .pixels = {1, 2}}});
}

std::vector<std::uint8_t> broken() { return {1, 2, 3, 4}; }

constexpr std::uint32_t PAST_THE_FILE = 0x100000;

std::string first_file(std::span<const wh::assets::SpriteTableEntry> table) { return std::string(table.front().file); }

// How one file goes wrong: a record that does not read, no record, or one
// whose size runs past the archive.
struct Fault {
    std::string broken{};
    std::string missing{};
    std::string past{};
};

// Every file the art reads, but for the fault.
struct Files {
    explicit Files(const Fault& fault = {}, bool numbered_archive = false) : numbered(numbered_archive) {
        const auto add = [&](std::vector<StoredRecord>& records, const std::string& name,
                             const std::vector<std::uint8_t>& good) {
            if (name == fault.missing) {
                return;
            }

            records.push_back({.name = name,
                               .record = name == fault.broken ? broken() : good,
                               .extra_size = name == fault.past ? PAST_THE_FILE : 0});
        };
        std::vector<StoredRecord> gfx_records;
        add(gfx_records, "cdrom.spr", sprite());
        add(gfx_records, "smlred1.fnt",
            wh::renderer::testing::font_record(10, {{.character = 'A', .width = 3, .height = 2}}));
        add(gfx_records, first_file(wh::assets::gfx_sprites()), sprite());
        add(gfx_records, first_file(wh::assets::bungee_sprites()), sprite());
        add(gfx_records, "phone.spr", sprite());
        add(gfx_records, "grds0.img", image_record(1, 1, {RED}, {1}));
        add(gfx_records, "colours.img", image_record(9, 1, {RED}, {1, 1, 1, 1, 1, 1, 1, 1, 1}));
        add(gfx_records, "arrow05.img", image_record(2, 1, {BLUE}, {1, 1}));
        add(gfx_records, "windl.img", image_record(2, 1, {BLUE}, {1, 1}));
        gfx.emplace(test_archive(gfx_records));
        std::vector<StoredRecord> water_records;
        add(water_records, first_file(wh::assets::water_sprites()), sprite());
        add(water_records, "layer.spr", sprite());
        add(water_records, "fill.img", image_record(1, 1, {BLUE}, {1}));
        water.emplace(test_archive(water_records));
        std::vector<StoredRecord> level_records;
        add(level_records, "soil.img", image_record(2, 2, {BLUE}, {1, 0, 0, 1}));
        add(level_records, "grass.img", image_record(130, 1, {RED}, std::vector<std::uint8_t>(130, 1)));
        add(level_records, "back.spr", sprite());
        add(level_records, "debris.spr", sprite());
        add(level_records, "gradient.img", image_record(8, 2, {BLUE}, std::vector<std::uint8_t>(16, 1)));
        level.emplace(test_archive(level_records));
        land = fault.broken == "land.dat" ? broken()
                                          : land_record({.water_bottom_percent = 0,
                                                         .theme_art_flag = 1,
                                                         .art = image_record(2, 2, {RED}, {1, 1, 1, 1}, false, false),
                                                         .collision = image_record(2, 2, {}, {3, 3}, true, false),
                                                         .mask = image_record(2, 2, {}, {3, 3}, true, false)});
    }

    [[nodiscard]] wh::renderer::MatchArtFiles files(std::span<const wh::renderer::TeamPictures> teams = {}) const {
        return {.gfx = gfx.value(),
                .numbered = numbered,
                .water = water.value(),
                .level = &level.value(),
                .land_dat = land,
                .files = {},
                .teams = teams};
    }

    std::optional<wh::assets::DirArchive> gfx;
    std::optional<wh::assets::DirArchive> water;
    std::optional<wh::assets::DirArchive> level;
    std::vector<std::uint8_t> land;
    bool numbered = false;
};

}  // namespace

TEST_CASE("the art loads in order and the banks' colours make the palette", "[match-art]") {
    const Files files;
    const auto art = wh::renderer::build_match_art(files.files(), {.logic_version = 300});
    REQUIRE(art.has_value());
    const wh::renderer::MatchArt& made = art.value();
    // The UI table's first colour is the sprites' bank's first index.
    CHECK(made.ui.at(1) == 1);
    CHECK(made.palette.at(1) == Rgb{0xFF, 0x80, 0x80});
    // The display's last colour is white: a full bank's pixels show it.
    CHECK(made.palette.at(wh::assets::FULL_REGISTRY_INDEX) == Rgb{0xFF, 0xFF, 0xFF});
    CHECK(made.fonts.at(0).has_value());
    CHECK(made.sprites->kind(1) == SpriteKind::STATIC);  // cdrom.spr
    CHECK(made.sprites->kind(wh::assets::gfx_sprites().front().id) == SpriteKind::STATIC);
    CHECK(made.sprites->kind(wh::assets::bungee_sprites().front().id) == SpriteKind::STATIC);
    CHECK(made.sprites->kind(wh::assets::water_sprites().front().id) == SpriteKind::STATIC);
    CHECK(made.sprites->kind(620) == SpriteKind::DEVICE);
    CHECK(made.sprites->kind(621) == SpriteKind::DEVICE);
    CHECK(made.sprites->kind(622) == SpriteKind::STATIC);
    CHECK(made.land.level_art);
    CHECK(made.water_colour >= made.banks.water.first_index());
    CHECK(made.palette.at(static_cast<std::size_t>(made.water_colour)) == BLUE);
    CHECK(made.aim_arrows.at(5).has_value());
    CHECK_FALSE(made.aim_arrows.at(0).has_value());
    CHECK(made.sky.picture.value().height == 2 + 220);  // land.dat's art is 2 rows
    CHECK(made.panel.wind_left.has_value());
    CHECK_FALSE(made.flags.at(0).has_value());
    REQUIRE(made.blend != nullptr);
    CHECK(made.blend->mask_row != 0);
}

TEST_CASE("each team gets a flag and, with its own, a gravestone", "[match-art]") {
    std::array<std::uint8_t, std::size_t{wh::renderer::FLAG_WIDTH} * wh::renderer::FLAG_HEIGHT> flag{};
    std::array<std::uint8_t, wh::renderer::GRAVE_WIDTH * std::size_t{wh::renderer::GRAVE_HEIGHT}> grave{};
    std::array<std::uint8_t, wh::renderer::TEAM_PALETTE_SIZE> palette{};
    grave.at(0) = 1;
    const std::array teams{
        wh::renderer::TeamPictures{
            .flag = flag, .flag_palette = palette, .standard_grave = true, .grave = grave, .grave_palette = palette},
        wh::renderer::TeamPictures{
            .flag = flag, .flag_palette = palette, .standard_grave = false, .grave = grave, .grave_palette = palette}};
    const Files files;
    const auto art = wh::renderer::build_match_art(files.files(teams), {.logic_version = 300});
    REQUIRE(art.has_value());
    const wh::renderer::MatchArt& made = art.value();
    CHECK(made.flags.at(0).value().pixel(0, 0) == made.ui.at(8));
    CHECK(made.flags.at(1).has_value());
    CHECK_FALSE(made.flags.at(2).has_value());
    CHECK_FALSE(made.graves.at(0).has_value());
    CHECK(made.graves.at(1).has_value());
    const std::array<wh::renderer::TeamPictures, 7> too_many{teams[0], teams[0], teams[0], teams[0],
                                                             teams[0], teams[0], teams[0]};
    CHECK(std::get<MatchArtProblem>(
              wh::renderer::build_match_art(files.files(too_many), {.logic_version = 300}).error()) ==
          MatchArtProblem::TOO_MANY_TEAMS);
}

TEST_CASE("land art that fills the landscape's bank, without the theme flag, leaves out the level art", "[match-art]") {
    // 65 colours, past the 64 the level art needs.
    constexpr std::uint8_t SHADES = 65;
    std::vector<Rgb> colours;

    for (std::uint8_t shade = 1; shade <= SHADES; ++shade) {
        colours.push_back(Rgb{shade, shade, shade});
    }

    std::vector<std::uint8_t> pixels(SHADES);

    for (std::uint8_t pixel = 0; pixel < SHADES; ++pixel) {
        pixels.at(pixel) = static_cast<std::uint8_t>(pixel + 1);
    }

    Files files;
    files.land = land_record({.water_bottom_percent = 0,
                              .theme_art_flag = 0,
                              .art = image_record(SHADES, 1, colours, pixels, false, false),
                              .collision = image_record(SHADES, 1, {}, std::vector<std::uint8_t>(9, 0xFF), true, false),
                              .mask = image_record(SHADES, 1, {}, std::vector<std::uint8_t>(9, 0xFF), true, false)});
    const auto art = wh::renderer::build_match_art(files.files(), {.logic_version = 300});
    REQUIRE(art.has_value());
    CHECK_FALSE(art.value().land.level_art);
}

TEST_CASE("a numbered archive reads the UI from colours.img; a headless match has no icon or fonts", "[match-art]") {
    const Files numbered({}, true);
    const auto from_colours = wh::renderer::build_match_art(numbered.files(), {.logic_version = 300, .headless = true});
    REQUIRE(from_colours.has_value());
    CHECK(from_colours.value().ui.at(9) == 1);  // colours.img's pixels, all red at the bank's first index
    CHECK(from_colours.value().sprites->kind(1) == SpriteKind::NONE);
    CHECK_FALSE(from_colours.value().fonts.at(0).has_value());
    CHECK(from_colours.value().banks.sprites.last_index() == 110);
    CHECK(from_colours.value().blend == nullptr);
    // Without colours.img the table is allocated, with no preload.
    const Files no_colours({.missing = "colours.img"}, true);
    const auto allocated = wh::renderer::build_match_art(no_colours.files(), {.logic_version = 300});
    REQUIRE(allocated.has_value());
    CHECK(allocated.value().ui.at(9) != allocated.value().ui.at(1));
    // Below logic -1 phone.spr's and grds0.img's colours come before the UI's.
    const Files plain;
    const auto preloaded = wh::renderer::build_match_art(plain.files(), {.logic_version = -2});
    REQUIRE(preloaded.has_value());
    CHECK(preloaded.value().ui.at(1) > 1);

    // The preload skips what is missing or runs past the archive; phone.spr
    // is also in the sprites' table, which stops at a record past the file.
    for (const Fault& fault :
         {Fault{.missing = "grds0.img"}, Fault{.past = "grds0.img"}, Fault{.missing = "phone.spr"}}) {
        const Files without(fault);
        CHECK(wh::renderer::build_match_art(without.files(), {.logic_version = -2}).has_value());
    }

    const Files past_phone({.past = "phone.spr"});
    CHECK(std::holds_alternative<wh::renderer::SpriteLoadFailure>(
        wh::renderer::build_match_art(past_phone.files(), {.logic_version = -2}).error()));
}

TEST_CASE("an old logic version that needs the GfxC archive is refused", "[match-art]") {
    const Files plain;
    CHECK(std::get<MatchArtProblem>(wh::renderer::build_match_art(plain.files(), {.logic_version = -3}).error()) ==
          MatchArtProblem::SECONDARY_ARCHIVE_NEEDED);
    const Files numbered({}, true);
    CHECK(std::get<MatchArtProblem>(wh::renderer::build_match_art(numbered.files(), {.logic_version = 32}).error()) ==
          MatchArtProblem::SECONDARY_ARCHIVE_NEEDED);
}

TEST_CASE("each file that does not read stops the art", "[match-art]") {
    for (const std::string& name : {std::string("cdrom.spr"), std::string("smlred1.fnt"), std::string("land.dat"),
                                    first_file(wh::assets::gfx_sprites()), first_file(wh::assets::bungee_sprites()),
                                    first_file(wh::assets::water_sprites()), std::string("back.spr"),
                                    std::string("debris.spr"), std::string("layer.spr"), std::string("fill.img")}) {
        INFO(name);
        const Files files({.broken = name});
        const auto art = wh::renderer::build_match_art(files.files(), {.logic_version = 300});
        CHECK_FALSE(art.has_value());
    }

    const Files no_fill({.missing = "fill.img"});
    CHECK(std::get<MatchArtProblem>(wh::renderer::build_match_art(no_fill.files(), {.logic_version = 300}).error()) ==
          MatchArtProblem::FILL_MISSING);
}

TEST_CASE("the art counts WA's steps of the loading: two of its own, then every sprite table entry", "[match-art]") {
    const Files files;
    std::size_t steps = 0;
    const auto art = wh::renderer::build_match_art(files.files(), {.logic_version = 300}, [&steps] { ++steps; });
    REQUIRE(art.has_value());
    CHECK(steps == 2 + wh::assets::gfx_sprites().size() + wh::assets::bungee_sprites().size() +
                       wh::assets::water_sprites().size());
    CHECK(steps == 694);
    // Headless, the same steps.
    steps = 0;
    REQUIRE(
        wh::renderer::build_match_art(files.files(), {.logic_version = 300, .headless = true}, [&steps] { ++steps; }));
    CHECK(steps == 694);
}
