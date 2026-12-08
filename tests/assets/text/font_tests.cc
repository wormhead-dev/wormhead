// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::font: parsing and mapping a FNT record, measuring, the layout
// walk and drawing in both directions, .fex extensions and their ramp, the
// clock's built glyphs, and every error.
#include <wh/assets/text/font.hh>

#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

using wh::assets::DrawError;
using wh::assets::Font;
using wh::assets::FontError;
using wh::assets::PaletteRegistry;
using wh::assets::Rgb;
using wh::assets::TextDirection;
using wh::assets::TextSurface;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

const Rgb GREY{90, 90, 90};
const Rgb WHITE{250, 250, 250};
const Rgb RED{200, 0, 0};

struct CharEntry {
    std::uint8_t character;
    std::uint8_t entry;  // glyph index + 1
};

struct TestGlyph {
    std::uint16_t top;
    std::uint16_t width;
    std::uint16_t height;
    Bytes pixels;
};

// A FNT record: colours, (character, glyph index + 1) pairs, the cell, the
// glyphs packed in order, the pixel area padded to 4 and the size field
// set to the record's size.
struct FontRecord {
    std::vector<Rgb> colours;
    std::vector<CharEntry> map;
    std::uint16_t cell = 10;
    std::vector<TestGlyph> glyphs;

    [[nodiscard]] std::size_t glyph_table() const { return (272 + 3 * colours.size() + 3) & ~std::size_t{3}; }

    [[nodiscard]] std::size_t pixel_area() const { return glyph_table() + 12 * glyphs.size(); }

    [[nodiscard]] BytesBuilder build() const {
        BytesBuilder record;
        record.u32(wh::assets::FONT_MAGIC).u32(0).u16(0x8008).u16(static_cast<std::uint16_t>(colours.size()));

        for (const Rgb& colour : colours) {
            record.rgb(colour);
        }

        std::vector<std::uint8_t> char_map(256, 0);

        for (const CharEntry& entry : map) {
            char_map[entry.character] = entry.entry;
        }

        record.bytes(char_map).u16(cell).u16(static_cast<std::uint16_t>(glyphs.size())).align4();
        std::uint32_t offset = 0;

        for (const TestGlyph& glyph : glyphs) {
            record.u16(0).u16(glyph.top).u16(glyph.width).u16(glyph.height).u32(offset);
            offset += static_cast<std::uint32_t>(glyph.pixels.size());
        }

        for (const TestGlyph& glyph : glyphs) {
            record.bytes(glyph.pixels);
        }

        record.align4();
        record.patch_u32(4, static_cast<std::uint32_t>(record.size()));
        return record;
    }
};

// 'A' and 'B' over red and green.
FontRecord letters() {
    return {.colours = {RED, WHITE},
            .map = {{'A', 1}, {'B', 2}},
            .cell = 10,
            .glyphs = {{1, 3, 2, {1, 2, 1, 0, 1, 0}}, {0, 2, 3, {2, 2, 0, 0, 2, 2}}}};
}

Font read(const Bytes& record, PaletteRegistry& registry) {
    auto font = wh::assets::read_font(record, registry);
    REQUIRE(font.has_value());
    return std::move(*font);
}

Font read(const Bytes& record) {
    PaletteRegistry registry(1, 254);
    return read(record, registry);
}

void check_error(const Bytes& record, FontError error) {
    PaletteRegistry registry(1, 254);
    const auto font = wh::assets::read_font(record, registry);
    REQUIRE_FALSE(font.has_value());
    CHECK(font.error() == error);
}

}  // namespace

TEST_CASE("a font maps black first, then its colours", "[font]") {
    PaletteRegistry registry(1, 254);
    const Font font = read(letters().build().take(), registry);
    CHECK(registry.colour(1) == Rgb{});
    CHECK(registry.colour(2) == RED);
    CHECK(registry.colour(3) == WHITE);
    CHECK(font.line_height() == 10);
    CHECK(font.space_advance() == 3);
    CHECK(font.colours().size() == 2);
    CHECK(font.record_glyph_count() == 2);
    REQUIRE(font.glyphs().size() == 2);
    CHECK(font.glyphs()[0].top == 1);
    CHECK(font.glyphs()[1].height == 3);
    CHECK(font.glyph_for('A') == 0);
    CHECK_FALSE(font.glyph_for('C').has_value());
    CHECK(font.char_map()['B'] == 2);
    const auto a = font.glyph_image(0);
    CHECK(a.width == 3);
    CHECK(a.height == 2);
    CHECK(a.pixels == Bytes{2, 3, 2, 1, 2, 1});
    CHECK(font.glyph_image(1).pixels == Bytes{3, 3, 1, 1, 3, 3});
}

TEST_CASE("measuring follows the game's character advance and metrics", "[font]") {
    FontRecord record = letters();
    record.map.push_back({' ', 2});
    const Font font = read(record.build().take());
    CHECK(font.char_advance('A') == 4);
    // Space advances by the space width even when it is mapped.
    CHECK(font.char_advance(' ') == 3);
    CHECK(font.char_advance(0xA0) == 3);
    CHECK_FALSE(font.char_advance('C').has_value());
    CHECK(font.max_char_width() == 4);
    const FontRecord narrow{.colours = {RED}, .map = {{'i', 1}}, .cell = 20, .glyphs = {{0, 1, 1, {1, 0, 0, 0}}}};
    CHECK(read(narrow.build().take()).max_char_width() == 5);
}

TEST_CASE("forward layout leaves two spare columns and stops at the edge", "[font]") {
    const Font font = read(letters().build().take());
    const auto both = font.layout("AB", 0, 20, TextDirection::FORWARD);
    CHECK(both.stopped_at == 2);
    CHECK(both.advance == 7);
    REQUIRE(both.glyphs.size() == 2);
    CHECK(both.glyphs[1].x == 4);
    CHECK(both.glyphs[1].byte == 1);
    CHECK(both.glyphs[1].glyph == 1);
    const auto spaced = font.layout(" A?", 0, 20, TextDirection::FORWARD);
    CHECK(spaced.glyphs[0].x == 3);
    CHECK(spaced.advance == 3 + 4 + 3);
    CHECK(font.layout("AB", 0, 6, TextDirection::FORWARD).stopped_at == 1);
    CHECK(font.layout("AB", 0, 4, TextDirection::FORWARD).stopped_at == 0);
    CHECK(font.layout("  A", 0, 6, TextDirection::FORWARD).stopped_at == 2);
    using namespace std::string_view_literals;
    CHECK(font.layout("A\0B"sv, 0, 20, TextDirection::FORWARD).stopped_at == 1);
}

TEST_CASE("backward layout ends at x and stops on the left edge", "[font]") {
    const Font font = read(letters().build().take());
    const auto both = font.layout("AB", 10, 20, TextDirection::BACKWARD);
    CHECK(both.stopped_at == -1);
    CHECK(both.advance == 7);
    REQUIRE(both.glyphs.size() == 2);
    CHECK(both.glyphs[0].x == 8);
    CHECK(both.glyphs[1].x == 4);
    CHECK(font.layout("AB", 4, 20, TextDirection::BACKWARD).stopped_at == 0);
    // 'B' takes 2 + 1, the space 3, then 'A' is 3 wide.
    CHECK(font.layout("A B", 20, 20, TextDirection::BACKWARD).glyphs[1].x == 20 - 3 - 3 - 3);
    CHECK(font.layout("", 4, 20, TextDirection::BACKWARD).stopped_at == -1);
}

TEST_CASE("drawing copies each glyph's whole rectangle and leaves the gaps", "[font]") {
    const Font font = read(letters().build().take());
    Bytes pixels(std::size_t{12} * 10, 0xEE);
    TextSurface surface{.pixels = pixels, .stride = 12, .width = 12, .height = 10};
    const auto drawn = font.draw(surface, 1, 0, "AB", TextDirection::FORWARD);
    REQUIRE(drawn.has_value());
    CHECK(drawn->stopped_at == 2);
    const auto at = [&](std::size_t x, std::size_t y) { return pixels[(y * 12) + x]; };
    CHECK(at(1, 1) == 2);
    CHECK(at(2, 1) == 3);
    CHECK(at(1, 2) == 1);
    CHECK(at(1, 0) == 0xEE);
    CHECK(at(4, 1) == 0xEE);
    CHECK(at(5, 0) == 3);
    CHECK(at(6, 1) == 1);
    CHECK(at(5, 2) == 3);
    const auto backward = font.draw(surface, 12, 0, "B", TextDirection::BACKWARD);
    REQUIRE(backward.has_value());
    CHECK(at(10, 0) == 3);
    CHECK(at(11, 2) == 3);
    CHECK(at(9, 0) == 0xEE);
}

TEST_CASE("drawing refuses what WA.exe would not draw or would draw out of bounds", "[font]") {
    const Font font = read(letters().build().take());
    Bytes pixels(std::size_t{12} * 10, 0);
    TextSurface surface{.pixels = pixels, .stride = 12, .width = 12, .height = 10};
    CHECK(font.draw(surface, -1, 0, "A", TextDirection::FORWARD).error() == DrawError::OUTSIDE_SURFACE);
    CHECK(font.draw(surface, 0, -1, "A", TextDirection::FORWARD).error() == DrawError::OUTSIDE_SURFACE);
    CHECK(font.draw(surface, 0, 1, "A", TextDirection::FORWARD).error() == DrawError::OUTSIDE_SURFACE);
    CHECK(font.draw(surface, 13, 0, "A", TextDirection::BACKWARD).error() == DrawError::START_PAST_RIGHT_EDGE);
    TextSurface short_rows{.pixels = pixels, .stride = 11, .width = 12, .height = 10};
    CHECK(font.draw(short_rows, 0, 0, "A", TextDirection::FORWARD).error() == DrawError::SURFACE_TOO_SMALL);
    TextSurface too_tall{.pixels = pixels, .stride = 12, .width = 12, .height = 11};
    CHECK(font.draw(too_tall, 0, 0, "A", TextDirection::FORWARD).error() == DrawError::SURFACE_TOO_SMALL);
    TextSurface negative{.pixels = pixels, .stride = 12, .width = -1, .height = 10};
    CHECK(font.draw(negative, 0, 0, "A", TextDirection::FORWARD).error() == DrawError::SURFACE_TOO_SMALL);
    TextSurface upside{.pixels = pixels, .stride = 12, .width = 12, .height = -1};
    CHECK(font.draw(upside, 0, 0, "A", TextDirection::FORWARD).error() == DrawError::SURFACE_TOO_SMALL);
}

TEST_CASE("every malformed font fails with its reason", "[font]") {
    const FontRecord base = letters();
    const Bytes good = base.build().take();
    check_error({}, FontError::TRUNCATED_HEADER);
    check_error(Bytes(good.begin(), good.begin() + 11), FontError::TRUNCATED_HEADER);
    check_error(Bytes(good.begin(), good.begin() + 16), FontError::TRUNCATED_HEADER);
    check_error(Bytes(good.begin(), good.begin() + 200), FontError::TRUNCATED_HEADER);
    check_error(Bytes(good.begin(), good.begin() + 275), FontError::TRUNCATED_HEADER);
    check_error(Bytes(good.begin(), good.begin() + 277), FontError::TRUNCATED_HEADER);
    check_error(Bytes(good.begin(), good.begin() + 279), FontError::TRUNCATED_GLYPH_TABLE);
    check_error(Bytes(good.begin(), good.begin() + 290), FontError::TRUNCATED_GLYPH_TABLE);

    for (std::size_t size = 291; size < 304; ++size) {
        check_error(Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(size)),
                    FontError::TRUNCATED_GLYPH_TABLE);
    }

    FontRecord many = base;
    many.colours.assign(256, RED);
    check_error(many.build().take(), FontError::TOO_MANY_COLOURS);
    FontRecord tall = base;
    tall.cell = 0x8000;
    check_error(tall.build().take(), FontError::NEGATIVE_CELL_HEIGHT);
    // The glyph count sits at 270 + 3n = 276.
    Bytes negative_count = good;
    negative_count[277] = 0x80;
    check_error(negative_count, FontError::NEGATIVE_GLYPH_COUNT);
    check_error(base.build().patch_u32(4, static_cast<std::uint32_t>(base.pixel_area() + 3)).take(),
                FontError::NO_PIXEL_GROUPS);
    // The difference is signed: past 2^31 above the pixel area it is negative ...
    check_error(base.build().patch_u32(4, 0xFFFFFFFF).take(), FontError::NO_PIXEL_GROUPS);
    // ... and 2^31 above the record's start is still positive, and far past it.
    check_error(base.build().patch_u32(4, 0x80000000).take(), FontError::SIZE_FIELD_PAST_RECORD);
    check_error(base.build().patch_u32(4, static_cast<std::uint32_t>(good.size() + 4)).take(),
                FontError::SIZE_FIELD_PAST_RECORD);
    FontRecord bright = base;
    bright.glyphs[0].pixels[0] = 3;
    check_error(bright.build().take(), FontError::PIXEL_ABOVE_COLOUR_COUNT);
    FontRecord dangling = base;
    dangling.map.push_back({'C', 3});
    check_error(dangling.build().take(), FontError::CHARMAP_ENTRY_PAST_GLYPHS);
    FontRecord low = base;
    low.glyphs[1].top = 8;
    check_error(low.build().take(), FontError::GLYPH_BELOW_CELL);
    // Glyph 1's offset (table + 12 + 8) pointing past the pixels.
    check_error(base.build().patch_u32(base.glyph_table() + 20, 100).take(), FontError::GLYPH_PIXELS_OUTSIDE_RECORD);
    check_error(base.build().patch_u32(base.glyph_table() + 20, 0xFFFFFFF0).take(),
                FontError::GLYPH_PIXELS_OUTSIDE_RECORD);
}

TEST_CASE("a size field short of the record leaves the rest unmapped", "[font]") {
    const FontRecord base = letters();
    // One group of 4 mapped: glyph 0's last two pixels and glyph 1 stay raw.
    const Font font = read(base.build().patch_u32(4, static_cast<std::uint32_t>(base.pixel_area() + 4)).take());
    CHECK(font.glyph_image(0).pixels == Bytes{2, 3, 2, 1, 1, 0});
    CHECK(font.glyph_image(1).pixels == Bytes{2, 2, 0, 0, 2, 2});
}

TEST_CASE("a .fex cell's box comes from its raw ink", "[font]") {
    // Two 4x4 cells: ink at (1,1) and (2,2); ink only at (0,3).
    Bytes file(32, 0);
    file[1 * 4 + 1] = 200;
    file[2 * 4 + 2] = 100;
    file[16 + 3 * 4 + 0] = 255;
    const std::array<std::uint8_t, 2> charset{'x', 'y'};
    const auto extension = wh::assets::read_font_extension(file, 4, charset);
    REQUIRE(extension.has_value());
    CHECK(extension->rows_per_cell == 4);
    CHECK(extension->intensity(16 + (3 * 4)) == 255);
    CHECK(extension->intensity(extension->intensities.size()) == 0);  // past the file
    REQUIRE(extension->glyphs.size() == 2);
    CHECK(extension->glyphs[0].cell_left == 1);
    CHECK(extension->glyphs[0].top == 1);
    CHECK(extension->glyphs[0].width == 2);
    CHECK(extension->glyphs[0].height == 2);
    CHECK(extension->glyphs[1].cell_left == 0);
    CHECK(extension->glyphs[1].top == 3);
    CHECK(extension->glyphs[1].width == 1);
    CHECK(extension->glyphs[1].height == 1);
    // The charset ends at its first NUL.
    const std::array<std::uint8_t, 3> with_nul{'x', 0, 'y'};
    CHECK(wh::assets::read_font_extension(file, 4, with_nul)->charset.size() == 1);
    // An empty charset has no cells to read.
    const std::array<std::uint8_t, 1> only_nul{0};
    CHECK(wh::assets::read_font_extension(file, 4, only_nul)->glyphs.empty());
}

TEST_CASE("cells of 16 or more get an extra row nobody reads", "[font]") {
    Bytes file(std::size_t{2} * 17 * 16, 0);
    file[std::size_t{16} * 16] = 9;          // the extra row of cell 0 only
    file[17 * 16 + 5] = 9;       // cell 1, row 0
    const std::array<std::uint8_t, 2> charset{'x', 'y'};
    const auto blank = wh::assets::read_font_extension(file, 16, charset);
    REQUIRE_FALSE(blank.has_value());
    CHECK(blank.error() == FontError::EXTENSION_BLANK_CELL);
    file[3] = 9;
    const auto extension = wh::assets::read_font_extension(file, 16, charset);
    REQUIRE(extension.has_value());
    CHECK(extension->rows_per_cell == 17);
    CHECK(extension->glyphs[1].cell_left == 5);
}

TEST_CASE("a short .fex leaves blank cells, which fail", "[font]") {
    Bytes file(16, 0);
    file[5] = 1;
    const std::array<std::uint8_t, 2> charset{'x', 'y'};
    CHECK(wh::assets::read_font_extension(file, 4, charset).error() == FontError::EXTENSION_BLANK_CELL);
    CHECK(wh::assets::read_font_extension(file, 0, std::span(charset).first(1)).error() ==
          FontError::EXTENSION_BLANK_CELL);
}

TEST_CASE("the extension ramp runs from black to the colour by nearest index", "[font]") {
    PaletteRegistry registry(1, 254);
    REQUIRE(registry.find_or_add(Rgb{}) == 1);
    REQUIRE(registry.find_or_add(RED) == 2);
    const auto ramp = wh::assets::extension_ramp(registry, RED);
    CHECK(ramp[0] == 1);
    CHECK(ramp[255] == 2);
    // (100, 0, 0) is as far from black as from red: the first added wins.
    CHECK(ramp[128] == 1);
    CHECK(ramp[129] == 2);
    PaletteRegistry empty(1, 254);
    CHECK(wh::assets::extension_ramp(empty, RED)[200] == 0);
}

TEST_CASE("extending a font maps the new characters to ramped glyphs", "[font]") {
    PaletteRegistry registry(1, 254);
    Font font = read(letters().build().take(), registry);
    Bytes file(std::size_t{2} * 10 * 10, 0);
    file[0] = 255;
    file[100 + 2 * 10 + 3] = 128;
    file[100 + 3 * 10 + 4] = 255;
    const std::array<std::uint8_t, 2> charset{0xBF, 0x0A};
    const auto extension = wh::assets::read_font_extension(file, 10, charset);
    REQUIRE(extension.has_value());
    const auto ramp = wh::assets::extension_ramp(registry, RED);
    REQUIRE(wh::assets::extend_font(font, *extension, ramp).has_value());
    CHECK(font.glyphs().size() == 4);
    CHECK(font.record_glyph_count() == 2);
    CHECK(font.glyph_for(0xBF) == 2);
    CHECK(font.glyph_for(0x0A) == 3);
    CHECK(font.glyph_image(2).pixels == Bytes{ramp[255]});
    CHECK(font.glyph_image(3).pixels == Bytes{ramp[128], ramp[0], ramp[0], ramp[255]});
    CHECK(font.char_advance(0x0A) == 3);
    // The extension of another cell height does not fit.
    const auto other = wh::assets::read_font_extension(Bytes(16, 1), 4, std::span(charset).first(1));
    CHECK(wh::assets::extend_font(font, *other, ramp).error() == FontError::EXTENSION_CELL_MISMATCH);
}

TEST_CASE("the character map's byte numbers at most 255 glyphs", "[font]") {
    FontRecord crowded{.colours = {RED}, .map = {}, .cell = 4, .glyphs = {}};

    for (int index = 0; index < 254; ++index) {
        crowded.glyphs.push_back({0, 1, 1, {1}});
    }

    Font font = read(crowded.build().take());
    const auto one = wh::assets::read_font_extension(Bytes(16, 1), 4, std::array<std::uint8_t, 1>{'x'});
    const auto two = wh::assets::read_font_extension(Bytes(32, 1), 4, std::array<std::uint8_t, 2>{'x', 'y'});
    const std::array<std::uint8_t, 256> ramp{};
    CHECK(wh::assets::extend_font(font, *two, ramp).error() == FontError::EXTENSION_PAST_CHARMAP);
    REQUIRE(wh::assets::extend_font(font, *one, ramp).has_value());
    CHECK(font.glyph_for('x') == 254);
    CHECK(wh::assets::add_clock_glyphs(font, 0).error() == FontError::MISSING_CLOCK_GLYPHS);
}

namespace {

// A clock font over grey (unlit) and white (lit): '-' unlit, '8' lit, and a
// 2x4 colon of lit dots.
FontRecord clock_font() {
    return {
        .colours = {GREY, WHITE},
        .map = {{'-', 1}, {'8', 2}, {':', 3}},
        .cell = 6,
        .glyphs = {{0, 6, 1, {1, 1, 1, 1, 1, 1}}, {0, 6, 1, {2, 2, 2, 2, 2, 2}}, {1, 2, 4, {2, 2, 0, 0, 2, 2, 0, 0}}}};
}

}  // namespace

TEST_CASE("the clock gets a lower dot and an unlit colon", "[font]") {
    PaletteRegistry registry(1, 254);
    Font font = read(clock_font().build().take(), registry);
    REQUIRE(wh::assets::add_clock_glyphs(font, 9).has_value());
    CHECK(font.glyph_for('.') == 3);
    CHECK(font.glyph_for(';') == 4);
    CHECK(font.glyphs()[3].top == 1);
    CHECK(font.glyphs()[4].width == 2);
    // black 1, grey 2, white 3.
    CHECK(font.glyph_image(3).pixels == Bytes{9, 9, 9, 9, 3, 3, 1, 1});
    CHECK(font.glyph_image(4).pixels == Bytes{2, 2, 1, 1, 2, 2, 1, 1});
}

TEST_CASE("the clock glyphs need '-', '8' and a colon no wider than the cell", "[font]") {
    FontRecord no_colon = clock_font();
    no_colon.map.pop_back();
    Font without = read(no_colon.build().take());
    CHECK(wh::assets::add_clock_glyphs(without, 0).error() == FontError::MISSING_CLOCK_GLYPHS);
    FontRecord wide = clock_font();
    wide.cell = 1;
    wide.glyphs = {{0, 1, 1, {1}}, {0, 1, 1, {2}}, {0, 2, 1, {2, 2}}};
    Font too_wide = read(wide.build().take());
    CHECK(wh::assets::add_clock_glyphs(too_wide, 0).error() == FontError::CLOCK_COLON_WIDER_THAN_CELL);
    // '8' as the last glyph: its sample (byte 5) lies past the record.
    FontRecord late = clock_font();
    late.map = {{'-', 1}, {':', 2}, {'8', 3}};
    late.glyphs = {{0, 6, 1, {1, 1, 1, 1, 1, 1}}, {1, 2, 4, {2, 2, 0, 0, 2, 2, 0, 0}}, {0, 1, 1, {2}}};
    Font sampled = read(late.build().take());
    CHECK(wh::assets::add_clock_glyphs(sampled, 0).error() == FontError::SAMPLE_OUTSIDE_PIXELS);
}

TEST_CASE("the clock glyphs must be the record's own, and fit the character map", "[font]") {
    // ':' from an extension is not one of the record's glyphs.
    FontRecord no_colon = clock_font();
    no_colon.map.pop_back();
    PaletteRegistry registry(1, 254);
    Font extended = read(no_colon.build().take(), registry);
    Bytes cell(36, 0);
    cell[0] = 255;
    const auto colon = wh::assets::read_font_extension(cell, 6, std::array<std::uint8_t, 1>{':'});
    REQUIRE(colon.has_value());
    REQUIRE(wh::assets::extend_font(extended, *colon, std::array<std::uint8_t, 256>{}).has_value());
    REQUIRE(extended.glyph_for(':').has_value());
    CHECK(wh::assets::add_clock_glyphs(extended, 0).error() == FontError::MISSING_CLOCK_GLYPHS);

    // '-' and ':' but no '8'.
    FontRecord no_eight = clock_font();
    no_eight.map = {{'-', 1}, {':', 3}};
    Font without_eight = read(no_eight.build().take());
    CHECK(wh::assets::add_clock_glyphs(without_eight, 0).error() == FontError::MISSING_CLOCK_GLYPHS);

    // 254 glyphs leave no room for the two built ones.
    FontRecord crowded = clock_font();
    while (crowded.glyphs.size() < 254) {
        crowded.glyphs.push_back({0, 1, 1, {1}});
    }

    Font full = read(crowded.build().take());
    CHECK(wh::assets::add_clock_glyphs(full, 0).error() == FontError::EXTENSION_PAST_CHARMAP);

    // '-' as a 1x1 glyph at the end: its sample (byte 5) lies past the record.
    FontRecord short_dash = clock_font();
    short_dash.map = {{'8', 1}, {':', 2}, {'-', 3}};
    short_dash.glyphs = {{0, 6, 1, {2, 2, 2, 2, 2, 2}}, {1, 2, 4, {2, 2, 0, 0, 2, 2, 0, 0}}, {0, 1, 1, {1}}};
    Font unsampled = read(short_dash.build().take());
    CHECK(wh::assets::add_clock_glyphs(unsampled, 0).error() == FontError::SAMPLE_OUTSIDE_PIXELS);
}
