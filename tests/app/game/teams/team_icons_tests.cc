// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/team.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/own_grave.hh>
#include <wh/game/teams/team_icons.hh>
#include <wh/ids/sprite_ids.hh>

#include <support/archive_builder.hh>
#include <support/bytes_builder.hh>
#include <support/menu_stage_files.hh>
#include <support/paletted_bmp.hh>
#include <support/sprite_record.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using wh::assets::Rgb;
using wh::assets::Team;
using wh::assets::TeamWeapon;
using wh::assets::test::ArchiveRecord;
using wh::assets::test::Bytes;
using wh::assets::test::paletted_bmp;
using wh::filesystem::GameFolder;
using wh::game::built_in_grave_icons;
using wh::game::BuiltInGraveIcons;
using wh::game::grave_icon;
using wh::game::GRAVE_ICON_HEIGHT;
using wh::game::GRAVE_ICON_WIDTH;
using wh::game::MenuIcon;
using wh::game::special_weapon_icon;
using wh::game::SPECIAL_WEAPON_ICON_SIDE;
using wh::ids::Sprite;
using wh::renderer::testing::FrameRecord;
using wh::testing::stage_ink;
using wh::testing::TempFolder;

namespace {

constexpr std::string_view SPEECH = "Graphics\\CreateTeam\\speech.bmp";
constexpr std::string_view GFX0 = "DATA\\Gfx\\Gfx0.dir";
// The match's graves are 60 by 60, a frame's foot on row 33.
constexpr std::uint16_t GRAVE_SPRITE_SIDE = 60;
constexpr std::int16_t GRAVE_FOOT = 33;
constexpr std::int32_t WEAPON_SIDE = 68;
constexpr std::size_t COLOURS = 256;
constexpr std::size_t RGBA = 4;

using Palette = std::array<Rgb, COLOURS>;

// A palette of 256 different colours, so a colour has one nearest entry.
Palette editor_palette() {
    Palette palette{};
    for (std::size_t index = 0; index < COLOURS; ++index) {
        const auto level = static_cast<std::uint8_t>(index);
        palette[index] = Rgb{.red = level, .green = static_cast<std::uint8_t>(0xFF - level), .blue = 0};
    }

    return palette;
}

// The game folder with the editor's palette in speech.bmp.
void write_palette(const GameFolder& folder) {
    REQUIRE(folder.write(SPEECH, paletted_bmp(1, 1, editor_palette(), 0, 0)));
}

// The colour of the icon's pixel `at`.
Rgb colour_at(const wh::game::MenuIcon& icon, std::size_t at) {
    REQUIRE(icon.rgba.size() > (at * RGBA) + 3);
    CHECK(icon.rgba[(at * RGBA) + 3] == 0xFF);
    return Rgb{.red = icon.rgba[at * RGBA], .green = icon.rgba[(at * RGBA) + 1], .blue = icon.rgba[(at * RGBA) + 2]};
}

// The see-through of the icon's pixel `at`, 0 for clear.
std::uint8_t alpha_at(const wh::game::MenuIcon& icon, std::size_t at) {
    REQUIRE(icon.rgba.size() > (at * RGBA) + 3);
    return icon.rgba[(at * RGBA) + 3];
}

// The colour of the grave room's pixel at `x`, `y`, none where it's clear.
std::optional<Rgb> room_at(const MenuIcon& icon, std::int32_t x, std::int32_t y) {
    REQUIRE(icon.width == GRAVE_ICON_WIDTH);
    REQUIRE(icon.height == GRAVE_ICON_HEIGHT);
    REQUIRE(icon.rgba.size() == static_cast<std::size_t>(GRAVE_ICON_WIDTH) * GRAVE_ICON_HEIGHT * RGBA);
    const auto at = static_cast<std::size_t>((y * GRAVE_ICON_WIDTH) + x) * RGBA;
    if (icon.rgba[at + 3] == 0) {
        return std::nullopt;
    }

    CHECK(icon.rgba[at + 3] == 0xFF);
    return Rgb{.red = icon.rgba[at], .green = icon.rgba[at + 1], .blue = icon.rgba[at + 2]};
}

// The name the Gfx sprite table gives `sprite`'s file, and a sprite
// `width` by `width` with the one frame `frame`.
ArchiveRecord grave_record(Sprite sprite, std::uint16_t width, const FrameRecord& frame) {
    return {wh::testing::stage_sprite_name(sprite), wh::renderer::testing::sprite_record(width, width, {frame})};
}

Team built_in(std::int8_t grave) {
    Team team;
    team.grave = grave;
    return team;
}

Team custom_grave(std::string_view name, const wh::assets::GravePicture& picture = {}) {
    Team team;
    team.grave = -1;
    team.custom_grave = wh::assets::CustomGrave{.file = wh::assets::make_team_path(name), .picture = picture};
    return team;
}

// A grave picture of index 1, but for its top left pixel, clear, and the
// one right of it, 2.
wh::assets::GravePicture kept_picture() {
    wh::assets::GravePicture picture{};
    picture.palette[1].colour = Rgb{.red = 10, .green = 20, .blue = 30};
    picture.palette[2].colour = Rgb{.red = 40, .green = 50, .blue = 60};
    picture.pixels.fill(1);
    picture.pixels[0] = 0;
    picture.pixels[1] = 2;
    return picture;
}

// `index` at `x`, `y` of a special weapon's picture `file`, as paletted_bmp
// writes it: its pixels after its 54-byte head and 256-colour table, the
// bottom row first.
void put_index(Bytes& file, std::int32_t x, std::int32_t y, std::uint8_t index) {
    constexpr std::size_t PIXELS = 1078;
    file.at(PIXELS + static_cast<std::size_t>(((WEAPON_SIDE - 1 - y) * WEAPON_SIDE) + x)) = index;
}

}  // namespace

TEST_CASE("a special weapon's picture is its file's indices drawn through speech.bmp's colours, in its frame",
          "[team-icons]") {
    const TempFolder root("wh-team-icons");
    const GameFolder folder(root.root());
    write_palette(folder);
    // Its own table is all black: the editor never reads it. A frame two
    // pixels wide of index 96 round a field of index 0, with a square of 7
    // on it that has a hole of 0 in its middle, and a block of 9 in the
    // field's bottom right corner.
    const Palette black{};
    Bytes file = paletted_bmp(WEAPON_SIDE, WEAPON_SIDE, black, 0, 0);
    const auto put = [&file](std::int32_t x, std::int32_t y, std::uint8_t index) { put_index(file, x, y, index); };
    for (std::int32_t y = 0; y < WEAPON_SIDE; ++y) {
        for (std::int32_t x = 0; x < WEAPON_SIDE; ++x) {
            const bool frame = x < 2 || y < 2 || x >= WEAPON_SIDE - 2 || y >= WEAPON_SIDE - 2;
            if (frame) {
                put(x, y, 96);
            } else if (x >= 20 && x < 40 && y >= 20 && y < 40 && (x != 30 || y != 30)) {
                put(x, y, 7);
            } else if (x >= 60 && y >= 50) {
                put(x, y, 9);
            }
        }
    }

    REQUIRE(folder.write("Graphics\\CreateTeam\\Specials\\sw3.bmp", file));
    const auto icon = special_weapon_icon(folder, TeamWeapon::OLD_WOMAN);
    REQUIRE(icon.has_value());
    CHECK(icon.value().width == SPECIAL_WEAPON_ICON_SIDE);
    CHECK(icon.value().height == SPECIAL_WEAPON_ICON_SIDE);
    REQUIRE(icon.value().rgba.size() ==
            static_cast<std::size_t>(SPECIAL_WEAPON_ICON_SIDE) * SPECIAL_WEAPON_ICON_SIDE * RGBA);
    const auto at = [](std::int32_t x, std::int32_t y) {
        return (static_cast<std::size_t>(y) * static_cast<std::size_t>(SPECIAL_WEAPON_ICON_SIDE)) +
               static_cast<std::size_t>(x);
    };
    // The frame is left out, and the field shows through, in its corners
    // and between the drawings.
    CHECK(alpha_at(icon.value(), at(0, 0)) == 0);
    CHECK(alpha_at(icon.value(), at(17, 17)) == 0);
    CHECK(alpha_at(icon.value(), at(38, 18)) == 0);
    CHECK(alpha_at(icon.value(), at(57, 63)) == 0);
    CHECK(colour_at(icon.value(), at(18, 18)) == editor_palette()[7]);
    CHECK(colour_at(icon.value(), at(37, 37)) == editor_palette()[7]);
    CHECK(colour_at(icon.value(), at(63, 63)) == editor_palette()[9]);
    CHECK(colour_at(icon.value(), at(58, 48)) == editor_palette()[9]);
    // Index 0 inside a drawing is its black, not the field.
    CHECK(colour_at(icon.value(), at(28, 28)) == editor_palette()[0]);

    // sw1 is the Flame Thrower's, which has no file here.
    CHECK_FALSE(special_weapon_icon(folder, TeamWeapon::FLAME_THROWER).has_value());
}

TEST_CASE("a special weapon's field is clear from every edge, and only through pixels side by side", "[team-icons]") {
    const TempFolder root("wh-team-icons");
    const GameFolder folder(root.root());
    write_palette(folder);
    // In the frame, a bar of 7 across the field's whole width cuts it in
    // two, and below it a square outline of 7 has its only gap at its
    // bottom right corner, where its inside meets the field corner to
    // corner.
    constexpr std::int32_t BAR_Y = 10;
    constexpr std::int32_t BOX_LOW = 30;
    constexpr std::int32_t BOX_HIGH = 40;
    const Palette black{};
    Bytes file = paletted_bmp(WEAPON_SIDE, WEAPON_SIDE, black, 0, 0);
    const auto put = [&file](std::int32_t x, std::int32_t y, std::uint8_t index) { put_index(file, x, y, index); };
    for (std::int32_t y = 0; y < WEAPON_SIDE; ++y) {
        for (std::int32_t x = 0; x < WEAPON_SIDE; ++x) {
            const bool frame = x < 2 || y < 2 || x >= WEAPON_SIDE - 2 || y >= WEAPON_SIDE - 2;
            const bool in_box = x >= BOX_LOW && x <= BOX_HIGH && y >= BOX_LOW && y <= BOX_HIGH;
            const bool box_edge = x == BOX_LOW || x == BOX_HIGH || y == BOX_LOW || y == BOX_HIGH;
            const bool gap = x == BOX_HIGH && y == BOX_HIGH;
            if (frame) {
                put(x, y, 96);
            } else if (y == BAR_Y || (in_box && box_edge && !gap)) {
                put(x, y, 7);
            }
        }
    }

    REQUIRE(folder.write("Graphics\\CreateTeam\\Specials\\sw3.bmp", file));
    const auto icon = special_weapon_icon(folder, TeamWeapon::OLD_WOMAN);
    REQUIRE(icon.has_value());
    // Places in the icon, two pixels in from the file's.
    const auto at = [](std::int32_t x, std::int32_t y) {
        constexpr std::int32_t FRAME = (WEAPON_SIDE - SPECIAL_WEAPON_ICON_SIDE) / 2;
        return (static_cast<std::size_t>(y - FRAME) * static_cast<std::size_t>(SPECIAL_WEAPON_ICON_SIDE)) +
               static_cast<std::size_t>(x - FRAME);
    };
    // Above the bar and below it, the field is clear.
    CHECK(alpha_at(icon.value(), at(20, BAR_Y - 1)) == 0);
    CHECK(alpha_at(icon.value(), at(20, BAR_Y + 1)) == 0);
    CHECK(alpha_at(icon.value(), at(BOX_HIGH, BOX_HIGH)) == 0);
    CHECK(colour_at(icon.value(), at(20, BAR_Y)) == editor_palette()[7]);
    // The square's inside touches the field only corner to corner, so it
    // keeps index 0's colour, at that corner and in its middle.
    CHECK(colour_at(icon.value(), at(BOX_HIGH - 1, BOX_HIGH - 1)) == editor_palette()[0]);
    CHECK(colour_at(icon.value(), at(35, 35)) == editor_palette()[0]);
}

TEST_CASE("a special weapon has no picture without the palette or at another size", "[team-icons]") {
    const TempFolder root("wh-team-icons");
    const GameFolder folder(root.root());
    const Palette palette = editor_palette();
    REQUIRE(
        folder.write("Graphics\\CreateTeam\\Specials\\sw8.bmp", paletted_bmp(WEAPON_SIDE, WEAPON_SIDE, palette, 1, 1)));
    REQUIRE(folder.write("Graphics\\CreateTeam\\Specials\\sw1.bmp",
                         paletted_bmp(WEAPON_SIDE - 1, WEAPON_SIDE, palette, 1, 1)));
    CHECK_FALSE(special_weapon_icon(folder, TeamWeapon::SUPER_SHEEP).has_value());

    write_palette(folder);
    CHECK(special_weapon_icon(folder, TeamWeapon::SUPER_SHEEP).has_value());
    CHECK_FALSE(special_weapon_icon(folder, TeamWeapon::FLAME_THROWER).has_value());

    // A palette of fewer than 256 colours is no palette.
    const std::array<Rgb, COLOURS> unused{};
    Bytes short_table = paletted_bmp(1, 1, unused, 0, 0);
    short_table[46] = 16;
    REQUIRE(folder.write(SPEECH, short_table));
    CHECK_FALSE(special_weapon_icon(folder, TeamWeapon::SUPER_SHEEP).has_value());
}

TEST_CASE("a built-in grave is the first frame of the match's grave sprite, its foot on the room's bottom row",
          "[team-icons]") {
    const TempFolder root("wh-team-icons");
    const GameFolder folder(root.root());
    // 24 by 28 at 17, 5 of 60 by 60: the room's left is column 15, so the
    // frame is drawn at 2, 5. Its top left pixel is clear and the one right
    // of it ink 5.
    constexpr std::int16_t LEFT = 17;
    constexpr std::int16_t TOP = 5;
    constexpr std::int16_t RIGHT = 41;
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(RIGHT - LEFT) * (GRAVE_FOOT - TOP), 3);
    pixels[0] = 0;
    pixels[1] = 5;
    REQUIRE(folder.write(
        GFX0, wh::assets::test::archive_bytes(
                  {grave_record(Sprite::GRAVE2, GRAVE_SPRITE_SIDE,
                                {.left = LEFT, .top = TOP, .right = RIGHT, .bottom = GRAVE_FOOT, .pixels = pixels})})));

    const auto icon = grave_icon(built_in_grave_icons(folder), built_in(1));
    REQUIRE(icon.has_value());
    CHECK_FALSE(room_at(icon.value(), 0, 0).has_value());
    CHECK_FALSE(room_at(icon.value(), 2, 5).has_value());
    CHECK(room_at(icon.value(), 3, 5) == stage_ink(5));
    CHECK(room_at(icon.value(), 2, 6) == stage_ink(3));
    CHECK(room_at(icon.value(), 25, GRAVE_ICON_HEIGHT - 1) == stage_ink(3));
    CHECK_FALSE(room_at(icon.value(), 26, GRAVE_ICON_HEIGHT - 1).has_value());
    CHECK_FALSE(room_at(icon.value(), 1, GRAVE_ICON_HEIGHT - 1).has_value());
}

TEST_CASE("a built-in grave's frame past the room is cut off", "[team-icons]") {
    const TempFolder root("wh-team-icons");
    const GameFolder folder(root.root());
    // 40 by 40, foot on row 40: the room is columns 5 to 34 and rows 7 to
    // 39, all of it in the frame.
    constexpr std::uint16_t SIDE = 40;
    constexpr auto EDGE = static_cast<std::int16_t>(SIDE);
    REQUIRE(folder.write(GFX0, wh::assets::test::archive_bytes({grave_record(
                                   Sprite::GRAVE6, SIDE,
                                   {.left = 0,
                                    .top = 0,
                                    .right = EDGE,
                                    .bottom = EDGE,
                                    .pixels = std::vector<std::uint8_t>(static_cast<std::size_t>(SIDE) * SIDE, 4)})})));

    const auto icon = grave_icon(built_in_grave_icons(folder), built_in(5));
    REQUIRE(icon.has_value());
    CHECK(room_at(icon.value(), 0, 0) == stage_ink(4));
    CHECK(room_at(icon.value(), GRAVE_ICON_WIDTH - 1, GRAVE_ICON_HEIGHT - 1) == stage_ink(4));
}

TEST_CASE("a built-in grave the match's files don't have has no picture", "[team-icons]") {
    const TempFolder root("wh-team-icons");
    const GameFolder folder(root.root());
    // No Gfx0.dir.
    CHECK(built_in_grave_icons(folder) == BuiltInGraveIcons{});

    const FrameRecord frame{.left = 0, .top = 0, .right = 2, .bottom = 2, .pixels = {1, 1, 1, 1}};
    const std::vector<ArchiveRecord> records{
        grave_record(Sprite::GRAVE2, 2, frame),
        // Its frame's pixels are past the record's end.
        {wh::testing::stage_sprite_name(Sprite::GRAVE3),
         wh::renderer::testing::sprite_record(2, 2, {frame}, 0, 0x1000)},
        // A sprite of no frames.
        {wh::testing::stage_sprite_name(Sprite::GRAVE4), wh::renderer::testing::sprite_record(2, 2, {})},
        // Not a sprite.
        {wh::testing::stage_sprite_name(Sprite::GRAVE5), Bytes{1, 2, 3}},
    };
    REQUIRE(folder.write(GFX0, wh::assets::test::archive_bytes(records)));
    const BuiltInGraveIcons icons = built_in_grave_icons(folder);
    CHECK(grave_icon(icons, built_in(1)).has_value());
    // grave1.spr and grave6.spr aren't there.
    CHECK_FALSE(grave_icon(icons, built_in(0)).has_value());
    CHECK_FALSE(grave_icon(icons, built_in(2)).has_value());
    CHECK_FALSE(grave_icon(icons, built_in(3)).has_value());
    CHECK_FALSE(grave_icon(icons, built_in(4)).has_value());
    CHECK_FALSE(grave_icon(icons, built_in(5)).has_value());
    // The game has six.
    CHECK_FALSE(grave_icon(icons, built_in(6)).has_value());
}

TEST_CASE("a team's own grave is the picture it keeps, its foot on the room's bottom row, in the middle",
          "[team-icons]") {
    // No built-in grave is needed.
    const BuiltInGraveIcons none{};
    const auto icon = grave_icon(none, custom_grave("skull", kept_picture()));
    REQUIRE(icon.has_value());
    // 24 by 32 at 3, 1.
    CHECK_FALSE(room_at(icon.value(), 0, 0).has_value());
    CHECK_FALSE(room_at(icon.value(), 3, 1).has_value());
    CHECK(room_at(icon.value(), 4, 1) == Rgb{.red = 40, .green = 50, .blue = 60});
    CHECK(room_at(icon.value(), 3, 2) == Rgb{.red = 10, .green = 20, .blue = 30});
    CHECK(room_at(icon.value(), 26, GRAVE_ICON_HEIGHT - 1) == Rgb{.red = 10, .green = 20, .blue = 30});
    CHECK_FALSE(room_at(icon.value(), 27, GRAVE_ICON_HEIGHT - 1).has_value());
    CHECK_FALSE(room_at(icon.value(), 2, GRAVE_ICON_HEIGHT - 1).has_value());

    // ".bmp" is a file of User\Graves too, of no name.
    CHECK(grave_icon(none, custom_grave("", kept_picture())) == icon);
    // A grave below zero without its picture has none.
    CHECK_FALSE(grave_icon(none, built_in(-1)).has_value());
}
