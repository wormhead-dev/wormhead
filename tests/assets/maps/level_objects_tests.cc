// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::level_objects: index.txt and .inf parsing with every quirk of
// WA.exe's record stream helpers, the cell grids, whole themes through a
// synthetic Level.dir, and the generator's own failures.
#include <wh/assets/maps/level_objects.hh>

#include <support/archive_builder.hh>
#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using wh::assets::CoverageCell;
using wh::assets::DirArchive;
using wh::assets::FitCell;
using wh::assets::Image;
using wh::assets::LevelIndexEnd;
using wh::assets::LevelObjectsError;
using wh::assets::ObjectAnchor;
using wh::assets::ObjectDrawing;
using wh::assets::ObjectPlacementError;
using wh::assets::PaletteRegistry;
using wh::assets::Rgb;
using wh::assets::test::archive_bytes;
using wh::assets::test::ArchiveRecord;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

using Numbers = std::array<std::uint32_t, wh::assets::LEVEL_OBJECT_FIELD_COUNT>;

Bytes text(std::string_view value) { return BytesBuilder().text(value).take(); }

Numbers numbers(std::string_view record) { return wh::assets::read_level_object_numbers(text(record)).values; }

std::vector<std::string> names(std::string_view record) { return wh::assets::read_level_index(text(record)).names; }

// An 8-bit picture without a palette (pixels stored as they are), every
// pixel `value`, laid out for the archive loaders (pixels 4-aligned).
Bytes picture(std::uint16_t width, std::uint16_t height, std::uint8_t value = 7) {
    BytesBuilder image;
    image.u32(wh::assets::IMAGE_MAGIC).u32(0).u16(8).u16(width).u16(height).align4();
    image.bytes(Bytes(std::size_t{width} * height, value));
    image.patch_u32(4, static_cast<std::uint32_t>(image.size()));
    return image.take();
}

// The same with a two-colour palette: pixel 1 is the first colour.
Bytes palette_picture(std::uint16_t width, std::uint16_t height, Rgb first, Rgb second) {
    BytesBuilder image;
    image.u32(wh::assets::IMAGE_MAGIC).u32(0).u16(0x8008).u16(2).rgb(first).rgb(second);
    image.u16(width).u16(height).align4();
    image.bytes(Bytes(std::size_t{width} * height, 1));
    image.patch_u32(4, static_cast<std::uint32_t>(image.size()));
    return image.take();
}

// A picture in memory, 8-bit, `ink(x, y)` deciding each pixel.
template <class Ink>
Image memory_picture(std::uint16_t width, std::uint16_t height, Ink ink) {
    Image image;
    image.bits_per_pixel = 8;
    image.width = width;
    image.height = height;
    image.stride = (std::size_t{width} + 3) & ~std::size_t{3};
    image.pixels.assign(image.stride * height + wh::assets::IMAGE_SLACK, 0);

    for (std::uint16_t y = 0; y < height; ++y) {
        for (std::uint16_t x = 0; x < width; ++x) {
            image.pixels[y * image.stride + x] = ink(x, y) ? std::uint8_t{5} : std::uint8_t{0};
        }
    }

    return image;
}

std::string as_text(const std::vector<CoverageCell>& cells) {
    std::string out;

    for (const CoverageCell cell : cells) {
        out.push_back(static_cast<char>(cell));
    }

    return out;
}

std::string as_text(const std::vector<FitCell>& cells) {
    std::string out;

    for (const FitCell cell : cells) {
        out.push_back(static_cast<char>(cell));
    }

    return out;
}

DirArchive level(const std::vector<ArchiveRecord>& records) {
    auto archive = DirArchive::open(archive_bytes(records));
    REQUIRE(archive.has_value());
    return std::move(*archive);
}

LevelObjectsError error_of(const std::vector<ArchiveRecord>& records) {
    PaletteRegistry registry(1, 255);
    const auto objects = wh::assets::read_level_objects(level(records), registry);
    REQUIRE_FALSE(objects.has_value());
    return objects.error().error;
}

// The archive with `name`'s record moved past the end of the file: the
// u32 offset 8 bytes before the entry's stored name (next, offset, size, name).
Bytes record_outside(Bytes archive, std::string_view name) {
    const Bytes stored = BytesBuilder().text(name).u8(0).take();
    std::uint32_t table = 0;

    for (std::size_t index = 0; index < 4; ++index) {
        table |= std::uint32_t{archive[8 + index]} << (8 * index);
    }

    const auto found =
        std::search(archive.begin() + static_cast<std::ptrdiff_t>(table), archive.end(), stored.begin(), stored.end());
    REQUIRE(found != archive.end());
    const auto at = static_cast<std::size_t>(found - archive.begin()) - 8;

    for (std::size_t index = 0; index < 4; ++index) {
        archive[at + index] = 0xFF;
    }

    return archive;
}

std::vector<wh::assets::LevelObject> objects_of(const std::vector<ArchiveRecord>& records) {
    PaletteRegistry registry(1, 255);
    auto objects = wh::assets::read_level_objects(level(records), registry);
    REQUIRE(objects.has_value());
    return std::move(*objects);
}

}  // namespace

TEST_CASE("an .inf is six numbers between any separators", "[level_objects]") {
    CHECK(numbers("1\r\n0\r\n0\r\n1\r\n1\r\n3\r\n\r\n\r\n") == Numbers{1, 0, 0, 1, 1, 3});
    CHECK(numbers("1 0 0 1 1 3") == Numbers{1, 0, 0, 1, 1, 3});
    CHECK(numbers("1\n0\n0\n1\n1\n3") == Numbers{1, 0, 0, 1, 1, 3});
    CHECK(numbers("1\r0\r0\r1\r1\r3") == Numbers{1, 0, 0, 1, 1, 3});
    CHECK(numbers("\t 7\t\t2") == Numbers{7, 2, 0, 0, 0, 0});
    CHECK(numbers("") == Numbers{});
    CHECK(numbers("01 002 0003") == Numbers{1, 2, 3, 0, 0, 0});
    const auto retail = wh::assets::read_level_object_numbers(text("1 0 0 1 1 3\r\npaint.img\r\n0\r\n"));
    CHECK(retail.values[5] == 3);
    CHECK(retail.bytes_read == 11);  // the old tail is never read
    CHECK_FALSE(retail.stopped_at.has_value());
}

TEST_CASE("a byte that is neither digit nor separator stops every later field", "[level_objects]") {
    CHECK(numbers("-1 2 3 4 5 6") == Numbers{});
    CHECK(numbers("+1 2 3 4 5 6") == Numbers{});
    CHECK(numbers("1 x 3 4 5 6") == Numbers{1, 0, 0, 0, 0, 0});
    CHECK(numbers("0x10 1 2 3 4 5") == Numbers{});
    CHECK(numbers(std::string_view("1\0"
                                   "2",
                                   3)) == Numbers{1, 0, 0, 0, 0, 0});
    const auto stuck = wh::assets::read_level_object_numbers(text("12abc"));
    CHECK(stuck.values == Numbers{12, 0, 0, 0, 0, 0});
    CHECK(stuck.stopped_at == std::size_t{2});
    CHECK(stuck.bytes_read == 2);
}

TEST_CASE("numbers wrap modulo 2^32 and bytes of 0x80 or more end a field", "[level_objects]") {
    CHECK(numbers("4294967297 1") == Numbers{1, 1, 0, 0, 0, 0});
    CHECK(numbers("1\xA0"
                  "2\xA0"
                  "3") == Numbers{1, 2, 3, 0, 0, 0});
    CHECK(numbers("1 \xA0 2") == Numbers{1, 0, 2, 0, 0, 0});
    CHECK(numbers("\xEF\xBB\xBF"
                  "1 0 0 1 1 3") == Numbers{0, 1, 0, 0, 1, 1});  // a UTF-8 BOM shifts the fields
    const auto info = wh::assets::read_level_object_info(text("4294967295 7 1 0 2 1"));
    REQUIRE(info.has_value());
    CHECK(info->weight == -1);
    CHECK(info->drawing == ObjectDrawing::OVER_TERRAIN);
    CHECK(info->stamps_second_mask);
    CHECK_FALSE(info->stamps_collision_mask);
    CHECK(info->reserves_cells);
    CHECK(info->anchor == ObjectAnchor::RIGHT);
}

TEST_CASE("an anchor over 3 is refused", "[level_objects]") {
    CHECK(wh::assets::read_level_object_info(text("1 0 0 1 1 3")).has_value());
    CHECK(wh::assets::read_level_object_info(text("1 0 0 1 1 4")).error() ==
          wh::assets::LevelObjectInfoError::BAD_ANCHOR);
    CHECK_FALSE(wh::assets::read_level_object_info(text("1 0 0 1 1 4294967295")).has_value());
}

TEST_CASE("index names are tokens between separators", "[level_objects]") {
    CHECK(names("beer\r\ncoke\r\n\r\n") == std::vector<std::string>{"beer", "coke"});
    CHECK(names("beer\ncoke") == std::vector<std::string>{"beer", "coke"});
    CHECK(names("two words") == std::vector<std::string>{"two", "words"});
    CHECK(names("a !b") == std::vector<std::string>{"a", "!b"});
    CHECK(names("ab\xFF"
                "cd") == std::vector<std::string>{"ab", "cd"});
    CHECK(names("\xFF"
                "abc") == std::vector<std::string>{"abc"});
    CHECK(names(std::string_view("a\0b c", 5)) == std::vector<std::string>{"a", "c"});
    CHECK(names(std::string_view("\0 c", 3)) == std::vector<std::string>{"", "c"});
    const auto plain = wh::assets::read_level_index(text("beer\r\ncoke\r\n\r\n"));
    CHECK(plain.end == LevelIndexEnd::EMPTY_TOKEN);
    CHECK(plain.bytes_read == 14);
}

TEST_CASE("the index ends at '!', at an empty token and after 32 names", "[level_objects]") {
    const auto marked = wh::assets::read_level_index(text("a\r\n!\r\nb"));
    CHECK(marked.names == std::vector<std::string>{"a"});
    CHECK(marked.end == LevelIndexEnd::END_MARKER);
    const auto high = wh::assets::read_level_index(text("a \xFF b"));
    CHECK(high.names == std::vector<std::string>{"a"});
    CHECK(high.end == LevelIndexEnd::EMPTY_TOKEN);

    std::string many;

    for (int index = 0; index < 40; ++index) {
        many += "n" + std::to_string(index) + " ";
    }

    const auto limited = wh::assets::read_level_index(text(many));
    CHECK(limited.names.size() == 32);
    CHECK(limited.names.back() == "n31");
    CHECK(limited.end == LevelIndexEnd::NAME_LIMIT);
    CHECK(limited.more_names_ignored);
    std::string exact;

    for (int index = 0; index < 32; ++index) {
        exact += "n" + std::to_string(index) + "\r\n";
    }

    const auto full = wh::assets::read_level_index(text(exact));
    CHECK(full.end == LevelIndexEnd::NAME_LIMIT);
    CHECK_FALSE(full.more_names_ignored);
}

TEST_CASE("a word over 31 bytes goes on as the next name", "[level_objects]") {
    const auto index = wh::assets::read_level_index(text(std::string(40, 'x')));
    CHECK(index.names == std::vector<std::string>{std::string(31, 'x'), std::string(9, 'x')});
    CHECK(index.cut_names == std::vector<std::size_t>{0});
    CHECK(wh::assets::read_level_index(text(std::string(31, 'x') + " y")).cut_names.empty());
}

TEST_CASE("the mirrored copy swaps left and right", "[level_objects]") {
    CHECK(wh::assets::mirrored(ObjectAnchor::LEFT) == ObjectAnchor::RIGHT);
    CHECK(wh::assets::mirrored(ObjectAnchor::RIGHT) == ObjectAnchor::LEFT);
    CHECK(wh::assets::mirrored(ObjectAnchor::TOP) == ObjectAnchor::TOP);
    CHECK(wh::assets::mirrored(ObjectAnchor::BOTTOM) == ObjectAnchor::BOTTOM);
}

TEST_CASE("a solid square must rest on terrain on its anchor side", "[level_objects]") {
    const Image square = memory_picture(16, 16, [](int, int) { return true; });
    const auto cells_for = [&](ObjectAnchor anchor) { return wh::assets::build_object_cells(square, anchor); };
    const auto bottom = cells_for(ObjectAnchor::BOTTOM);
    CHECK(bottom.wide == 2);
    CHECK(bottom.high == 2);
    CHECK(as_text(bottom.coverage) == "2222");
    CHECK(as_text(bottom.fit) == "0022");
    CHECK(as_text(cells_for(ObjectAnchor::TOP).fit) == "2200");
    CHECK(as_text(cells_for(ObjectAnchor::LEFT).fit) == "2020");
    CHECK(as_text(cells_for(ObjectAnchor::RIGHT).fit) == "0202");
}

TEST_CASE("the bands' depth follows the object's size", "[level_objects]") {
    const Image tall = memory_picture(8, 320, [](int, int) { return true; });
    const auto cells = wh::assets::build_object_cells(tall, ObjectAnchor::BOTTOM);
    // extent 41: 2 layers that must rest on solid cells, then 5 free ones.
    CHECK(as_text(cells.fit) == std::string(33, '0') + std::string(5, '1') + std::string(2, '2'));
    const Image dot = memory_picture(12, 9, [](int x, int y) { return x == 3 && y == 8; });
    const auto dotted = wh::assets::build_object_cells(dot, ObjectAnchor::BOTTOM);
    CHECK(as_text(dotted.coverage) == "0010");
    CHECK(as_text(dotted.fit) == "1121");
}

TEST_CASE("mirroring flips each row, and the grids start again at the left edge", "[level_objects]") {
    Image picture = memory_picture(3, 1, [](int x, int) { return x == 0; });
    picture.pixels[3] = 0x99;  // padding
    const Image flipped = wh::assets::mirror_picture(picture);
    CHECK(flipped.pixels[0] == 0);
    CHECK(flipped.pixels[2] == 5);
    CHECK(flipped.pixels[3] == 0x99);

    // 12 wide, ink in the first 8 columns: the mirrored copy is not the
    // mirror image of the cells.
    const Image left = memory_picture(12, 8, [](int x, int) { return x < 8; });
    CHECK(as_text(wh::assets::build_object_cells(left, ObjectAnchor::BOTTOM).coverage) == "20");
    CHECK(as_text(wh::assets::build_object_cells(wh::assets::mirror_picture(left), ObjectAnchor::BOTTOM).coverage) ==
          "11");
}

TEST_CASE("a theme gives two objects per name, as drawn and mirrored", "[level_objects]") {
    const auto objects =
        objects_of({{"index.txt", text("A\r\n")}, {"a.inf", text("5 0 0 1 1 0\r\n")}, {"a.img", picture(12, 20)}});
    REQUIRE(objects.size() == 2);
    CHECK(objects[0].name == "A");  // found through the lookup's case folding
    CHECK_FALSE(objects[0].mirrored);
    CHECK(objects[0].info.anchor == ObjectAnchor::LEFT);
    CHECK(objects[0].info.weight == 5);
    CHECK(objects[0].cells.wide == 2);
    CHECK(objects[0].cells.high == 3);
    CHECK(objects[1].mirrored);
    CHECK(objects[1].info.anchor == ObjectAnchor::RIGHT);

    const auto piped =
        objects_of({{"index.txt", text("x|a")}, {"a.inf", text("2 0 0 1 1 3")}, {"a.img", picture(8, 8)}});
    REQUIRE(piped.size() == 2);
    CHECK(piped[1].info.weight == 2);  // "x|a.inf": "x", then "a.inf"
    CHECK(objects_of({{"index.txt", text("")}, {"a.inf", text("1")}}).empty());
}

TEST_CASE("a theme adds its pictures' colours in index order", "[level_objects]") {
    const Rgb red{200, 0, 0};
    const Rgb green{0, 200, 0};
    const Rgb blue{0, 0, 200};
    PaletteRegistry registry(1, 255);
    const auto objects = wh::assets::read_level_objects(level({{"index.txt", text("b a")},
                                                               {"a.inf", text("1 0 0 1 1 3")},
                                                               {"a.img", palette_picture(4, 4, red, green)},
                                                               {"b.inf", text("1 0 0 1 1 3")},
                                                               {"b.img", palette_picture(4, 4, blue, red)}}),
                                                        registry);
    REQUIRE(objects.has_value());
    CHECK(registry.colour(1) == blue);
    CHECK(registry.colour(2) == red);
    CHECK(registry.colour(3) == green);
    CHECK(registry.added().size() == 3);
    CHECK((*objects)[2].picture.pixel(0, 0) == 2);  // a's pixels: red's index
}

TEST_CASE("a theme fails where the game would crash", "[level_objects]") {
    const Bytes good = picture(12, 20);
    CHECK(error_of({{"text.img", good}}) == LevelObjectsError::INDEX_MISSING);
    CHECK(error_of({{"index.txt", text("a\r\n")}}) == LevelObjectsError::INFO_MISSING);
    CHECK(error_of({{"index.txt", text("a")}, {"a.inf", text("1 0 0 1 1 3")}}) == LevelObjectsError::IMAGE_MISSING);
    CHECK(error_of({{"index.txt", text("a")}, {"a.inf", text("1 0 0 1 1 4")}, {"a.img", good}}) ==
          LevelObjectsError::BAD_ANCHOR);
    CHECK(error_of({{"index.txt", text("a")}, {"a.inf", text("1 0 0 1 1 3")}, {"a.img", text("IMG")}}) ==
          LevelObjectsError::IMAGE_UNREADABLE);
    BytesBuilder one_bit;
    one_bit.u32(wh::assets::IMAGE_MAGIC).u32(0).u16(1).u16(8).u16(1).align4().u8(0xFF);
    one_bit.patch_u32(4, static_cast<std::uint32_t>(one_bit.size()));
    CHECK(error_of({{"index.txt", text("a")}, {"a.inf", text("1 0 0 1 1 3")}, {"a.img", one_bit.take()}}) ==
          LevelObjectsError::IMAGE_NOT_8_BIT);

    PaletteRegistry registry(1, 255);
    const auto failed = wh::assets::read_level_objects(
        level({{"index.txt", text("a b")}, {"a.inf", text("1 0 0 1 1 3")}, {"a.img", good}}), registry);
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error().error == LevelObjectsError::INFO_MISSING);
    CHECK(failed.error().name == "b");
}

TEST_CASE("placement fails on weights that do not add up and objects as big as the map", "[level_objects]") {
    const auto with = [](std::string_view info, Bytes image) {
        return objects_of({{"index.txt", text("a")}, {"a.inf", text(info)}, {"a.img", std::move(image)}});
    };
    CHECK(wh::assets::check_object_placement(with("1 0 0 1 1 3", picture(8, 8))).has_value());
    CHECK(wh::assets::check_object_placement({}).has_value());
    CHECK(wh::assets::check_object_placement(with("0 0 0 1 1 3", picture(8, 8))).error() ==
          ObjectPlacementError::NO_WEIGHT);
    CHECK(wh::assets::check_object_placement(with("2147483647 0 0 1 1 3", picture(8, 8))).error() ==
          ObjectPlacementError::WEIGHT_TOTAL_OVERFLOW);
    CHECK(wh::assets::check_object_placement(with("4294967295 0 0 1 1 3", picture(8, 8))).error() ==
          ObjectPlacementError::WEIGHT_TOTAL_OVERFLOW);
    CHECK(wh::assets::check_object_placement(with("1 0 0 1 1 3", picture(1920, 8))).error() ==
          ObjectPlacementError::OBJECT_SPANS_MAP);
    CHECK(wh::assets::check_object_placement(with("1 0 0 1 1 3", picture(1928, 8))).has_value());
}

TEST_CASE("a theme fails on a record past the end of the archive", "[level_objects]") {
    const std::vector<ArchiveRecord> records{
        {"index.txt", text("a")}, {"a.inf", text("1 0 0 1 1 3")}, {"a.img", picture(8, 8)}};

    for (const std::string_view name : {"index.txt", "a.inf", "a.img"}) {
        auto archive = DirArchive::open(record_outside(archive_bytes(records), name));
        REQUIRE(archive.has_value());
        PaletteRegistry registry(1, 255);
        const auto objects = wh::assets::read_level_objects(*archive, registry);
        REQUIRE_FALSE(objects.has_value());
        CHECK(objects.error().error == LevelObjectsError::RECORD_OUTSIDE_FILE);
        CHECK(objects.error().name == (name == "index.txt" ? "index.txt" : "a"));
    }
}

TEST_CASE("a theme's pictures have a budget", "[level_objects]") {
    // Two copies of a 4096 x 2049 picture are just over 16 MB; the second
    // name passes 32 MB. The picture's rows are short reads (zeros).
    BytesBuilder large;
    large.u32(wh::assets::IMAGE_MAGIC).u32(16).u16(8).u16(4096).u16(2049).align4();
    PaletteRegistry registry(1, 255);
    const auto objects = wh::assets::read_level_objects(
        level({{"index.txt", text("a a")}, {"a.inf", text("1 0 0 1 1 3")}, {"a.img", large.take()}}), registry);
    REQUIRE_FALSE(objects.has_value());
    CHECK(objects.error().error == LevelObjectsError::TOO_LARGE);
    CHECK(objects.error().name == "a");
}

TEST_CASE("the index's last corners", "[level_objects]") {
    // A 31-byte name at the very end is whole, not cut.
    const auto full = wh::assets::read_level_index(text(std::string(31, 'x')));
    CHECK(full.names == std::vector<std::string>{std::string(31, 'x')});
    CHECK(full.cut_names.empty());
    CHECK(full.end == LevelIndexEnd::EMPTY_TOKEN);
    // "!" then a NUL is still the end marker.
    const auto marker = wh::assets::read_level_index(text(std::string_view("!\0z", 3)));
    CHECK(marker.names.empty());
    CHECK(marker.end == LevelIndexEnd::END_MARKER);
}

TEST_CASE("mirroring leaves a 1-bit picture as it is, and a map-high object spans the map", "[level_objects]") {
    Image one_bit;
    one_bit.bits_per_pixel = 1;
    one_bit.width = 8;
    one_bit.height = 1;
    one_bit.stride = 4;
    one_bit.pixels = {0x81, 0, 0, 0};
    CHECK(wh::assets::mirror_picture(one_bit).pixels == one_bit.pixels);

    const auto tall =
        objects_of({{"index.txt", text("a")}, {"a.inf", text("1 0 0 1 1 3")}, {"a.img", picture(8, 696)}});
    CHECK(wh::assets::check_object_placement(tall).error() == ObjectPlacementError::OBJECT_SPANS_MAP);
}
