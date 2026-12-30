// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::map: the map header and its terrain word, the PNG maps in both
// of the PNG map reader's modes (libpng's chunk walk, its errors and warnings,
// zlib's stream ends, the editor's recolouring), .thm, .lev, .cus, the
// image landscape table and ImgHoles.
#include <wh/assets/maps/ltri_picture.hh>
#include <wh/assets/maps/map.hh>

#include <support/bytes_builder.hh>
#include <support/png_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::assets::EditorMapError;
using wh::assets::MapChunkName;
using wh::assets::MapHeader;
using wh::assets::MapHeaderProblem;
using wh::assets::MapPicture;
using wh::assets::MapPngError;
using wh::assets::MapPngFailure;
using wh::assets::MapPngOptions;
using wh::assets::MapReadMode;
using wh::assets::Rgb;
using wh::assets::TerrainRef;
using wh::assets::ThmError;
using wh::assets::ThmFailure;
using wh::assets::ThmType;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;
using wh::assets::test::PngBuilder;

namespace {

constexpr std::uint32_t WIDTH = 640;
constexpr std::uint32_t HEIGHT = 32;

const Rgb BLACK{0, 0, 0};
const Rgb RED{255, 0, 0};
const std::vector<Rgb> TWO_COLOURS{BLACK, RED};

MapHeader sample_header() {
    MapHeader header;
    header.seed = 0x1234;
    header.object_seed = 0x5678;
    header.objects_percent = 50;
    header.bridges_percent = 50;
    header.terrain_word = 6;  // Cheese
    return header;
}

Bytes header_bytes(const MapHeader& header = sample_header()) {
    const auto bytes = wh::assets::write_map_header(header);
    return {bytes.begin(), bytes.end()};
}

Bytes with(Bytes bytes, std::initializer_list<std::uint8_t> tail) {
    bytes.insert(bytes.end(), tail);
    return bytes;
}

// (x + y) % colours, as the model's pictures.
Bytes pattern(std::size_t colours, std::uint32_t w = WIDTH, std::uint32_t h = HEIGHT) {
    Bytes pixels(std::size_t{w} * h);

    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            pixels[std::size_t{y} * w + x] = static_cast<std::uint8_t>((x + y) % colours);
        }
    }

    return pixels;
}

Bytes stream_of(const Bytes& pixels, std::uint32_t w = WIDTH, std::uint8_t filter = 0) {
    return wh::assets::test::deflate_bytes(wh::assets::test::raw_rows(pixels, w, filter));
}

// A map: IHDR, the chunks before PLTE, PLTE, tRNS when given, IDAT, the
// chunks after, IEND.
struct MapFile {
    std::vector<std::pair<std::string, Bytes>> before{{"waLV", header_bytes()}};
    std::vector<Rgb> palette = TWO_COLOURS;
    std::optional<Bytes> trns{};
    std::optional<Bytes> pixels{};
    std::optional<Bytes> stream{};
    std::vector<std::pair<std::string, Bytes>> after{};
    std::uint8_t bit_depth = 8;
    std::uint8_t colour_type = 3;
    std::uint32_t w = WIDTH;
    std::uint32_t h = HEIGHT;

    [[nodiscard]] Bytes build() const {
        PngBuilder png;
        png.ihdr(w, h, bit_depth, colour_type);

        for (const auto& [name, data] : before) {
            png.chunk(name, data);
        }

        png.plte(palette);

        if (trns) {
            png.chunk("tRNS", *trns);
        }

        const Bytes rows = pixels ? *pixels : pattern(std::max<std::size_t>(palette.size(), 1), w, h);
        png.idat(stream ? *stream : stream_of(rows, w));

        for (const auto& [name, data] : after) {
            png.chunk(name, data);
        }

        return png.iend().take();
    }
};

std::expected<MapPicture, MapPngFailure> read(const Bytes& file, MapReadMode mode = MapReadMode::MATCH) {
    return wh::assets::read_map_png(file, MapPngOptions{.mode = mode});
}

MapPicture read_ok(const Bytes& file, const MapPngOptions& options = {}) {
    auto picture = wh::assets::read_map_png(file, options);
    if (!picture) {
        FAIL("read_map_png failed: " << picture.error().png_message);
    }

    return *picture;
}

MapPngFailure read_failure(const Bytes& file, MapReadMode mode = MapReadMode::MATCH) {
    auto picture = read(file, mode);
    REQUIRE_FALSE(picture);
    return picture.error();
}

std::string png_error(const Bytes& file, MapReadMode mode = MapReadMode::MATCH) {
    const MapPngFailure failure = read_failure(file, mode);
    REQUIRE(failure.error == MapPngError::PNG_ERROR);
    return failure.png_message;
}

bool warned(const std::vector<std::string>& warnings, std::string_view text) {
    return std::ranges::find(warnings, text) != warnings.end();
}

}  // namespace

// ------------------------------------------------------------------ header

TEST_CASE("map header: the 40 bytes and the chunk the editor writes", "[map]") {
    MapHeader header = sample_header();
    header.cavern = 1;
    header.variant = -1;
    header.no_indestructible_border = 1;
    header.water_percent = 20;
    header.reserved = -7;
    const auto bytes = wh::assets::write_map_header(header);
    CHECK(bytes[0x08] == 1);
    CHECK(bytes[0x0C] == 0xFF);
    CHECK(wh::assets::read_map_header(bytes, 18) == header);
    CHECK(wh::assets::read_map_header(bytes, 7).spawn_quota == 7);

    CHECK(wh::assets::write_map_chunk(header).size() == 40);
    header.spawn_quota = 0;
    CHECK(wh::assets::write_map_chunk(header) == with(header_bytes(header), {0}));
    header.spawn_quota = 255;
    CHECK(wh::assets::write_map_chunk(header) == with(header_bytes(header), {0xFF}));
    header.spawn_quota = 300;
    CHECK(wh::assets::write_map_chunk(header) == with(header_bytes(header), {0x2C, 0x01}));
}

TEST_CASE("map header: the checks a match makes of it", "[map]") {
    MapHeader header = sample_header();
    CHECK_FALSE(wh::assets::check_map_header(header));
    header.terrain_word = 0x20000;  // version 2
    CHECK(wh::assets::check_map_header(header) == MapHeaderProblem::VERSION_OUT_OF_RANGE);
    header.terrain_word = 0xFFFD0000;  // version -3
    CHECK(wh::assets::check_map_header(header) == MapHeaderProblem::VERSION_OUT_OF_RANGE);
    header.terrain_word = 28;  // version 0 skips Tools: 29
    CHECK(wh::assets::check_map_header(header) == MapHeaderProblem::TERRAIN_OUT_OF_RANGE);
    header.terrain_word = 27;
    CHECK_FALSE(wh::assets::check_map_header(header));
    header.spawn_quota = 301;
    CHECK(wh::assets::check_map_header(header) == MapHeaderProblem::SPAWN_QUOTA_TOO_LARGE);
    header.spawn_quota = 300;
    header.reserved = 1;
    CHECK(wh::assets::check_map_header(header) == MapHeaderProblem::RESERVED_NOT_ZERO);
    header.terrain_word = 0xFFFF0003;  // version -1 may have anything there
    CHECK_FALSE(wh::assets::check_map_header(header));
}

// ----------------------------------------------------------------- terrain

TEST_CASE("terrain: the names and the versioned word", "[map]") {
    REQUIRE(wh::assets::terrain_names().size() == 29);
    CHECK(wh::assets::terrain_names()[0] == "-Beach");
    CHECK(wh::assets::terrain_name(26) == "Tools");
    CHECK(wh::assets::terrain_name(28) == "Urban");
    CHECK_FALSE(wh::assets::terrain_name(29));

    // Version 0 predates Tools: 26 and up move one along.
    CHECK(wh::assets::unpack_terrain(25) == TerrainRef{25, 0});
    CHECK(wh::assets::unpack_terrain(26) == TerrainRef{27, 0});
    CHECK(wh::assets::unpack_terrain(27) == TerrainRef{28, 0});
    CHECK(wh::assets::unpack_terrain(0x1001A) == TerrainRef{26, 1});
    CHECK(wh::assets::unpack_terrain(0xFFFF001A) == TerrainRef{27, -1});
    CHECK(wh::assets::unpack_terrain(0xFFFF001B) == TerrainRef{27, -1});
    CHECK(wh::assets::unpack_terrain(0xFFFE001A) == TerrainRef{26, -2});

    // Every combo index survives the editor's packing.
    for (std::uint32_t index = 0; index < wh::assets::TERRAIN_COUNT; ++index) {
        CHECK(wh::assets::unpack_terrain(wh::assets::pack_terrain({index, 1})).index == index);
    }

    CHECK(wh::assets::pack_terrain({27, 1}) == 26);
    CHECK(wh::assets::pack_terrain({26, 1}) == 0x1001A);
    CHECK(wh::assets::pack_terrain({26, 0}) == 0x1001A);
    CHECK(wh::assets::pack_terrain({26, -1}) == 0xFFFE001A);
    CHECK(wh::assets::pack_terrain({5, -2}) == 0xFFFF0005);
    CHECK(wh::assets::pack_terrain({3, -1}) == 0xFFFF0003);
    CHECK(wh::assets::pack_terrain({28, 0}) == 27);
    CHECK(wh::assets::pack_terrain({5, 0}) == 5);
}

TEST_CASE("terrain: legacy files are dated by their write time", "[map]") {
    constexpr std::uint64_t BEFORE_1999 = 0x01BE8D959016A7FF;
    constexpr std::uint64_t BEFORE_2002 = 0x01C23E6E89E5AB0F;
    constexpr std::uint64_t AFTER_2002 = 0x01C23E6E89E5AB10;
    CHECK(wh::assets::date_legacy_terrain(26, BEFORE_1999) == TerrainRef{26, -2});
    CHECK(wh::assets::date_legacy_terrain(26, BEFORE_2002) == TerrainRef{27, -1});
    CHECK(wh::assets::date_legacy_terrain(26, AFTER_2002) == TerrainRef{27, 0});
    CHECK(wh::assets::date_legacy_terrain(5, 0) == TerrainRef{5, -1});
    CHECK(wh::assets::date_legacy_terrain(0x1001A, 0) == TerrainRef{26, 1});
}

// -------------------------------------------------------- PNG maps: chunks

TEST_CASE("map png: a map reads in match mode", "[map]") {
    const MapPicture picture = read_ok(MapFile{}.build());
    CHECK(picture.header == sample_header());
    CHECK(picture.header.spawn_quota == 18);
    CHECK(picture.chunk == MapChunkName::WALV);
    CHECK(picture.chunk_size == 40);
    CHECK(picture.width == WIDTH);
    CHECK(picture.height == HEIGHT);
    CHECK(picture.palette_count == 2);
    CHECK(picture.palette[1] == RED);
    CHECK(picture.palette[2] == BLACK);
    CHECK(picture.transparent_index == 0);
    CHECK(picture.pixels == pattern(2));
    CHECK(picture.warnings.empty());
    CHECK_FALSE(picture.asked_large_map);
}

TEST_CASE("map png: the map chunk's size sets the spawn quota", "[map]") {
    MapFile file;
    file.before = {{"waLV", with(header_bytes(), {7})}};
    CHECK(read_ok(file.build()).header.spawn_quota == 7);  // the low byte; 18's high byte is 0
    file.before = {{"waLV", with(header_bytes(), {0x2C, 0x01})}};
    CHECK(read_ok(file.build()).header.spawn_quota == 300);
    file.before = {{"waLV", with(header_bytes(), {0x2D, 0x01})}};
    CHECK(read_failure(file.build()).error == MapPngError::MAP_CHUNK_OVERFLOW);

    // Over 42 bytes: cut in the editor, refused in a match.
    file.before = {{"waLV", with(header_bytes(), {20, 0, 1})}};
    CHECK(read_failure(file.build()).error == MapPngError::MAP_CHUNK_OVERFLOW);
    const MapPicture picture = read_ok(file.build(), {.mode = MapReadMode::EDITOR});
    CHECK(picture.header.spawn_quota == 20);
    CHECK(picture.chunk_size == 43);

    // Under 40 bytes it is not a map chunk.
    file.before = {{"waLV", Bytes(39)}};
    CHECK(read_failure(file.build()).error == MapPngError::MISSING_MAP_CHUNK);
}

TEST_CASE("map png: w2lv is 40 bytes exactly, and only it gets past the name check", "[map]") {
    MapFile file;
    file.before = {{"w2lv", header_bytes()}};
    const MapPicture picture = read_ok(file.build());
    CHECK(picture.chunk == MapChunkName::W2LV);
    CHECK(picture.header.spawn_quota == 18);
    file.before = {{"w2lv", with(header_bytes(), {0, 0})}};
    CHECK(read_failure(file.build()).error == MapPngError::MISSING_MAP_CHUNK);
    file.before = {{"w3lv", header_bytes()}};
    CHECK(png_error(file.build()) == "w[33]lv: invalid chunk type");
    file.before = {{"waLV", header_bytes()}, {"ab{d", {1}}};  // past 'z'
    CHECK(png_error(file.build()) == "ab[7B]d: invalid chunk type");
}

TEST_CASE("map png: the first map chunk wins", "[map]") {
    MapHeader other = sample_header();
    other.seed = 99;
    MapFile file;
    file.before = {{"waLV", header_bytes()}, {"waLV", header_bytes(other)}};
    CHECK(read_ok(file.build()).header.seed == 0x1234);
}

TEST_CASE("map png: CRCs: ancillary chunks warn, critical ones fail", "[map]") {
    PngBuilder png;
    png.ihdr(WIDTH, HEIGHT).chunk("waLV", header_bytes(), 1).plte(TWO_COLOURS).idat(stream_of(pattern(2))).iend();
    const MapPicture picture = read_ok(png.take());
    CHECK(picture.header == sample_header());  // taken before its CRC is checked
    CHECK(picture.warnings == std::vector<std::string>{"waLV: CRC error"});

    PngBuilder bad_idat;
    bad_idat.ihdr(WIDTH, HEIGHT).chunk("waLV", header_bytes()).plte(TWO_COLOURS);
    bad_idat.chunk("IDAT", stream_of(pattern(2)), 1).iend();
    CHECK(png_error(bad_idat.take()) == "IDAT: CRC error");

    // A tRNS with a bad CRC is dropped: the editor then sees no transparency.
    PngBuilder bad_trns;
    bad_trns.ihdr(WIDTH, HEIGHT).plte(std::vector<Rgb>{RED, BLACK}).chunk("tRNS", {255, 128}, 1);
    bad_trns.idat(stream_of(pattern(2))).iend();
    const MapPicture editor = read_ok(bad_trns.take(), {.mode = MapReadMode::EDITOR});
    CHECK(editor.warnings == std::vector<std::string>{"tRNS: CRC error"});
    CHECK(editor.transparent_index == 1);  // black, not a partial alpha
}

TEST_CASE("map png: unknown chunks", "[map]") {
    MapFile file;
    file.before = {{"waLV", header_bytes()}, {"ABCD", {1}}};
    CHECK(png_error(file.build()) == "ABCD: unknown critical chunk");
    file.before = {{"waLV", header_bytes()}, {"abCD", {1}}, {"sRGB", {0}}};
    CHECK(read_ok(file.build()).warnings.empty());
}

TEST_CASE("map png: libpng keeps 32765 unknown chunks and drops the rest", "[map]") {
    PngBuilder png;
    png.ihdr(WIDTH, HEIGHT);

    for (int count = 0; count < 32766; ++count) {
        png.chunk("abCd", {});
    }

    png.chunk("waLV", header_bytes()).plte(TWO_COLOURS).idat(stream_of(pattern(2))).iend();
    const MapPngFailure failure = read_failure(png.take());
    CHECK(failure.error == MapPngError::MISSING_MAP_CHUNK);
    CHECK(failure.warnings == std::vector<std::string>{"No space in chunk cache for unknown chunk"});
}

TEST_CASE("map png: a map chunk after the image data", "[map]") {
    MapHeader late = sample_header();
    late.seed = 77;
    MapFile file;
    file.before = {};
    file.after = {{"waLV", header_bytes(late)}};
    CHECK(read_failure(file.build()).error == MapPngError::MISSING_MAP_CHUNK);
    // The editor makes up a header, then the late chunk overwrites it.
    const MapPicture picture = read_ok(file.build(), {.mode = MapReadMode::EDITOR});
    CHECK(picture.header.seed == 77);
    CHECK(picture.header.spawn_quota == 18);
    CHECK(picture.chunk == MapChunkName::WALV);
}

TEST_CASE("map png: libpng's errors", "[map]") {
    const Bytes good = MapFile{}.build();
    SECTION("no IEND: the read runs off the end") {
        const Bytes cut(good.begin(), good.end() - 12);
        CHECK(png_error(cut) == "Read Error");
        const MapPngFailure failure = read_failure(cut, MapReadMode::EDITOR);
        CHECK(wh::assets::original_result(failure, MapReadMode::EDITOR) == -1);
        CHECK(wh::assets::original_result(failure, MapReadMode::MATCH) == 1);
    }

    SECTION("a chunk length past 2^31") {
        PngBuilder png;
        png.bare_header(0x80000000, "IHDR");
        CHECK(png_error(png.take()) == "PNG unsigned integer out of range");
    }

    SECTION("IHDR") {
        PngBuilder twice;
        twice.ihdr(WIDTH, HEIGHT).ihdr(WIDTH, HEIGHT);
        CHECK(png_error(twice.take()) == "Out of place IHDR");
        MapFile after_image;  // png_read_end hands an IHDR to the same handler
        after_image.after = {{"IHDR", Bytes(13)}};
        CHECK(png_error(after_image.build()) == "Out of place IHDR");
        PngBuilder short_ihdr;
        short_ihdr.chunk("IHDR", Bytes(12));
        CHECK(png_error(short_ihdr.take()) == "Invalid IHDR chunk");
        // png_get_uint_31 on the width, then the height (png_handle_IHDR).
        PngBuilder wide;
        wide.ihdr(0x80000000, HEIGHT);
        CHECK(png_error(wide.take()) == "PNG unsigned integer out of range");
        PngBuilder tall;
        tall.ihdr(WIDTH, 0x80000000);
        CHECK(png_error(tall.take()) == "PNG unsigned integer out of range");
    }

    SECTION("chunks before IHDR") {
        PngBuilder plte;
        plte.plte(TWO_COLOURS);
        CHECK(png_error(plte.take()) == "Missing IHDR before PLTE");
        PngBuilder trns;
        trns.chunk("tRNS", {0});
        CHECK(png_error(trns.take()) == "Missing IHDR before tRNS");
        PngBuilder idat;
        idat.idat(stream_of(pattern(2)));
        CHECK(png_error(idat.take()) == "Missing IHDR before IDAT");
        PngBuilder iend;
        iend.iend();
        CHECK(png_error(iend.take()) == "No image in file");
        PngBuilder no_idat;
        no_idat.ihdr(WIDTH, HEIGHT).chunk("waLV", header_bytes()).plte(TWO_COLOURS).iend();
        CHECK(png_error(no_idat.take()) == "No image in file");
    }

    SECTION("PLTE") {
        PngBuilder missing;
        missing.ihdr(WIDTH, HEIGHT).idat(stream_of(pattern(2)));
        CHECK(png_error(missing.take()) == "Missing PLTE before IDAT");
        PngBuilder twice;
        twice.ihdr(WIDTH, HEIGHT).plte(TWO_COLOURS).plte(TWO_COLOURS);
        CHECK(png_error(twice.take()) == "Duplicate PLTE chunk");
        PngBuilder odd;
        odd.ihdr(WIDTH, HEIGHT).chunk("PLTE", Bytes(4));
        CHECK(png_error(odd.take()) == "Invalid palette chunk");
        PngBuilder long_palette;
        long_palette.ihdr(WIDTH, HEIGHT).chunk("PLTE", Bytes(0x303));
        CHECK(png_error(long_palette.take()) == "Invalid palette chunk");
    }

    SECTION("image data") {
        PngBuilder short_data;
        const Bytes stream = stream_of(pattern(2));
        short_data.ihdr(WIDTH, HEIGHT).chunk("waLV", header_bytes()).plte(TWO_COLOURS);
        short_data.idat(std::span(stream).first(stream.size() / 2)).iend();
        CHECK(png_error(short_data.take()) == "Not enough image data");

        MapFile garbage;
        garbage.stream = Bytes{0x12, 0x34, 0x56, 0x78};
        CHECK(png_error(garbage.build()) == "incorrect header check");  // zlib's own text

        // A preset dictionary: inflate asks for it (Z_NEED_DICT) and leaves no message.
        MapFile dictionary;
        dictionary.stream = Bytes{0x78, 0x20, 0, 0, 0, 1};
        CHECK(png_error(dictionary.build()) == "Decompression error");

        MapFile extra;
        extra.after = {{"IDAT", {1}}};
        CHECK(png_error(extra.build()) == "Too many IDATs found");
    }
}

TEST_CASE("map png: IHDR problems are warnings, then one error", "[map]") {
    PngBuilder wide;
    wide.ihdr(1000001, HEIGHT);
    MapPngFailure failure = read_failure(wide.take());
    CHECK(failure.png_message == "Invalid IHDR data");
    CHECK(failure.warnings == std::vector<std::string>{"Image width exceeds user limit in IHDR"});

    PngBuilder everything;
    everything.ihdr(0x20000000, 0, 3, 7, 2);
    failure = read_failure(everything.take());
    CHECK(failure.png_message == "Invalid IHDR data");
    CHECK(failure.warnings == std::vector<std::string>{
                                  "Image width is too large for this architecture",
                                  "Image width exceeds user limit in IHDR",
                                  "Image height is zero in IHDR",
                                  "Invalid bit depth in IHDR",
                                  "Invalid color type in IHDR",
                                  "Unknown interlace method in IHDR",
                              });

    PngBuilder rest;
    rest.ihdr(0, 1000001, 4, 2);
    failure = read_failure(rest.take());
    CHECK(failure.warnings == std::vector<std::string>{
                                  "Image width is zero in IHDR",
                                  "Image height exceeds user limit in IHDR",
                                  "Invalid color type/bit depth combination in IHDR",
                              });

    PngBuilder deep_palette;
    deep_palette.ihdr(WIDTH, HEIGHT, 16, 3);
    CHECK(read_failure(deep_palette.take()).warnings ==
          std::vector<std::string>{"Invalid color type/bit depth combination in IHDR"});

    for (const std::uint8_t type : {std::uint8_t{1}, std::uint8_t{5}}) {
        PngBuilder no_such_type;
        no_such_type.ihdr(WIDTH, HEIGHT, 8, type);
        CHECK(read_failure(no_such_type.take()).warnings == std::vector<std::string>{"Invalid color type in IHDR"});
    }

    PngBuilder shallow_grey_alpha;
    shallow_grey_alpha.ihdr(WIDTH, HEIGHT, 4, 4);
    CHECK(read_failure(shallow_grey_alpha.take()).warnings ==
          std::vector<std::string>{"Invalid color type/bit depth combination in IHDR"});

    // Two bits is a valid palette depth: libpng reads on and WA.exe refuses it.
    PngBuilder two_bits;
    two_bits.ihdr(WIDTH, HEIGHT, 2, 3).chunk("waLV", header_bytes()).plte(TWO_COLOURS).idat(Bytes{}).iend();
    const MapPngFailure refused = read_failure(two_bits.take());
    CHECK(refused.error == MapPngError::NOT_8BIT_PALETTE);
    CHECK(refused.warnings.empty());

    Bytes methods;
    wh::assets::test::put_big_endian(methods, WIDTH);
    wh::assets::test::put_big_endian(methods, HEIGHT);
    methods.insert(methods.end(), {8, 3, 1, 1, 0});
    PngBuilder unknown_methods;
    unknown_methods.chunk("IHDR", methods);
    CHECK(read_failure(unknown_methods.take()).warnings ==
          std::vector<std::string>{"Unknown compression method in IHDR", "Unknown filter method in IHDR"});
}

TEST_CASE("map png: libpng's warnings", "[map]") {
    const Bytes stream = stream_of(pattern(2));
    SECTION("PLTE and tRNS after the image data") {
        MapFile file;
        file.after = {{"PLTE", {1, 2, 3}}, {"tRNS", {0}}};
        const MapPicture picture = read_ok(file.build());
        CHECK(picture.warnings == std::vector<std::string>{"Invalid PLTE after IDAT", "Invalid tRNS after IDAT"});
    }

    SECTION("tRNS before PLTE, twice, too long, empty") {
        PngBuilder png;
        png.ihdr(WIDTH, HEIGHT).chunk("waLV", header_bytes()).chunk("tRNS", {0}).plte(TWO_COLOURS);
        png.chunk("tRNS", {}).chunk("tRNS", {0, 0, 0}).chunk("tRNS", {0}).chunk("tRNS", {0}).idat(stream).iend();
        const MapPicture picture = read_ok(png.take());
        CHECK(picture.warnings == std::vector<std::string>{
                                      "Missing PLTE before tRNS",
                                      "Incorrect tRNS chunk length",
                                      "Zero length tRNS chunk",
                                      "Incorrect tRNS chunk length",
                                      "Duplicate tRNS chunk",
                                  });
    }

    SECTION("pictures without a palette") {
        PngBuilder grey;
        grey.ihdr(WIDTH, HEIGHT, 8, 0).chunk("waLV", header_bytes()).plte(TWO_COLOURS).chunk("tRNS", {0});
        grey.idat(stream).iend();
        const MapPngFailure failure = read_failure(grey.take());
        CHECK(failure.error == MapPngError::NOT_8BIT_PALETTE);
        CHECK(failure.warnings ==
              std::vector<std::string>{"Ignoring PLTE chunk in grayscale PNG", "Incorrect tRNS chunk length"});

        PngBuilder rgba;
        rgba.ihdr(WIDTH, HEIGHT, 8, 6).chunk("waLV", header_bytes()).chunk("PLTE", {1}).chunk("tRNS", {0, 0});
        rgba.idat(stream).iend();
        CHECK(read_failure(rgba.take()).warnings ==
              std::vector<std::string>{"Invalid palette chunk", "tRNS chunk not allowed with alpha channel"});

        PngBuilder rgb;
        rgb.ihdr(WIDTH, HEIGHT, 8, 2).chunk("waLV", header_bytes()).chunk("tRNS", Bytes(6)).idat(stream).iend();
        CHECK(read_failure(rgb.take()).error == MapPngError::NOT_8BIT_PALETTE);
    }

    SECTION("IEND with data") {
        PngBuilder png;
        png.ihdr(WIDTH, HEIGHT).chunk("waLV", header_bytes()).plte(TWO_COLOURS).idat(stream).chunk("IEND", {0});
        CHECK(read_ok(png.take()).warnings == std::vector<std::string>{"Incorrect IEND chunk length"});
    }

    SECTION("a palette longer than the bit depth allows is cut, silently") {
        PngBuilder png;
        png.ihdr(WIDTH, HEIGHT, 1, 3).chunk("waLV", header_bytes());
        png.plte(std::vector<Rgb>{BLACK, RED, RED}).idat(Bytes{}).iend();
        const MapPngFailure failure = read_failure(png.take());
        CHECK(failure.error == MapPngError::NOT_8BIT_PALETTE);
        CHECK(failure.warnings.empty());
    }
}

// ------------------------------------------------------ PNG maps: the data

TEST_CASE("map png: where the zlib stream ends", "[map]") {
    const Bytes rows = wh::assets::test::raw_rows(pattern(1), WIDTH);
    MapFile file;
    SECTION("inside the last row: an error") {
        file.stream = wh::assets::test::deflate_bytes(std::span(rows).first(rows.size() - 1));
        CHECK(png_error(file.build()) == "Extra compressed data");
    }

    SECTION("with bytes after it in the chunk: an error") {
        Bytes stream = wh::assets::test::deflate_bytes(rows);
        stream.insert(stream.end(), {'j', 'u', 'n', 'k'});
        file.stream = stream;
        CHECK(png_error(file.build()) == "Extra compressed data");
    }

    SECTION("after more rows than the picture has: warnings") {
        Bytes longer = rows;
        longer.insert(longer.end(), WIDTH + 1, std::uint8_t{0});
        file.stream = wh::assets::test::deflate_bytes(longer);
        const MapPicture picture = read_ok(file.build());
        CHECK(warned(picture.warnings, "Extra compressed data"));
        CHECK(warned(picture.warnings, "Extra compression data"));
        CHECK(picture.pixels == pattern(1));
    }

    SECTION("one byte after the last row: a warning") {
        Bytes longer = rows;
        longer.push_back(0);
        file.stream = wh::assets::test::deflate_bytes(longer);
        const MapPicture picture = read_ok(file.build());
        CHECK(picture.warnings == std::vector<std::string>{"Extra compressed data"});
        CHECK(picture.pixels == pattern(1));
    }

    // Below, the stream is split over two IDATs by hand, so that what is left
    // in the chunk and in the compression buffer when it ends is set exactly.
    const auto two_idats = [](std::span<const std::uint8_t> first, std::span<const std::uint8_t> second) {
        PngBuilder png;
        png.ihdr(WIDTH, HEIGHT).chunk("waLV", header_bytes()).plte(TWO_COLOURS);
        png.chunk("IDAT", first).chunk("IDAT", second);
        return png.iend().take();
    };
    SECTION("its check value in the next IDAT, with bytes after it: warnings") {
        const Bytes stream = wh::assets::test::deflate_bytes(rows);
        const auto check_at = static_cast<std::ptrdiff_t>(stream.size() - 4);
        const Bytes tail = with(Bytes(stream.begin() + check_at, stream.end()), {'j', 'k'});
        const MapPicture picture = read_ok(two_idats(std::span(stream).first(stream.size() - 4), tail));
        CHECK(picture.warnings == std::vector<std::string>{"Extra compressed data", "Extra compression data"});
        CHECK(picture.pixels == pattern(1));
    }

    SECTION("a wrong check value after the last row: png_read_finish_row's error") {
        const Bytes stream = wh::assets::test::deflate_bytes(rows);
        Bytes check(stream.end() - 4, stream.end());
        check[3] = static_cast<std::uint8_t>(check[3] ^ 1U);
        CHECK(png_error(two_idats(std::span(stream).first(stream.size() - 4), check)) == "incorrect data check");
    }

    // Stored blocks set where the stream ends to the byte: the next IDAT
    // holds exactly one compression buffer (0x3C00 bytes) of it, then junk.
    constexpr std::size_t BUFFER = 0x3C00;
    SECTION("at the end of a buffer inside the last row, before the end of its chunk: an error") {
        const Bytes stream = wh::assets::test::stored_zlib(rows);
        const auto split = static_cast<std::ptrdiff_t>(stream.size() - BUFFER);
        const Bytes tail = with(Bytes(stream.begin() + split, stream.end()), {'j', 'u', 'n'});
        CHECK(png_error(two_idats(Bytes(stream.begin(), stream.begin() + split), tail)) == "Extra compressed data");
    }

    SECTION("at the end of a buffer after the last row, before the end of its chunk: warnings") {
        // 3071 empty blocks put the split 4 bytes past the last row's data.
        const Bytes stream = wh::assets::test::stored_zlib(rows, 3071);
        const auto split = static_cast<std::ptrdiff_t>(stream.size() - BUFFER);
        REQUIRE(split > static_cast<std::ptrdiff_t>(2 + 5 + rows.size()));
        const Bytes tail = with(Bytes(stream.begin() + split, stream.end()), {'j', 'u', 'n'});
        const MapPngFailure failure = read_failure(two_idats(Bytes(stream.begin(), stream.begin() + split), tail));
        CHECK(failure.warnings == std::vector<std::string>{"Extra compressed data", "Extra compression data"});
        // png_read_end then takes the junk and a CRC byte as the chunk's CRC.
        CHECK(failure.png_message == "IDAT: CRC error");
    }

    SECTION("in pieces of any size") {
        const Bytes pixels = pattern(2);
        const Bytes stream = stream_of(pixels);

        for (const std::size_t piece : {std::size_t{1}, std::size_t{7}, std::size_t{100}}) {
            PngBuilder png;
            png.ihdr(WIDTH, HEIGHT).chunk("waLV", header_bytes()).plte(TWO_COLOURS).idat(stream, piece);
            png.chunk("IDAT", {}).iend();
            CHECK(read_ok(png.take()).pixels == pixels);
        }
    }
}

TEST_CASE("map png: the row filters", "[map]") {
    // Pixels that make every filter's predictor matter, filtered here the way
    // a writer does it and unfiltered by the reader. An LCG's high bytes, so
    // the Paeth predictor picks each of left, up and up-left.
    Bytes pixels(std::size_t{WIDTH} * HEIGHT);
    std::uint32_t lcg = 1;
    for (std::uint8_t& pixel : pixels) {
        lcg = lcg * 1664525U + 1013904223U;
        pixel = static_cast<std::uint8_t>(lcg >> 24);
    }

    for (std::uint8_t filter = 1; filter <= 4; ++filter) {
        Bytes rows;

        for (std::uint32_t y = 0; y < HEIGHT; ++y) {
            rows.push_back(filter);

            for (std::uint32_t x = 0; x < WIDTH; ++x) {
                const auto at = [&](std::uint32_t row, std::uint32_t column) {
                    return static_cast<int>(pixels[std::size_t{row} * WIDTH + column]);
                };
                const int left = x > 0 ? at(y, x - 1) : 0;
                const int up = y > 0 ? at(y - 1, x) : 0;
                const int up_left = x > 0 && y > 0 ? at(y - 1, x - 1) : 0;
                int predictor = 0;

                if (filter == 1) {
                    predictor = left;
                } else if (filter == 2) {
                    predictor = up;
                } else if (filter == 3) {
                    predictor = (left + up) / 2;
                } else {
                    const int estimate = left + up - up_left;
                    const int to_left = estimate > left ? estimate - left : left - estimate;
                    const int to_up = estimate > up ? estimate - up : up - estimate;
                    const int to_up_left = estimate > up_left ? estimate - up_left : up_left - estimate;
                    predictor = to_left <= to_up && to_left <= to_up_left ? left : to_up <= to_up_left ? up : up_left;
                }

                rows.push_back(static_cast<std::uint8_t>(at(y, x) - predictor));
            }
        }

        MapFile file;
        file.palette = std::vector<Rgb>(113, BLACK);
        file.stream = wh::assets::test::deflate_bytes(rows);
        CHECK(read_ok(file.build()).pixels == pixels);
    }

    // An unknown filter: the row's first pixel becomes 0, the rest stay raw.
    MapFile file;
    file.pixels = Bytes(std::size_t{WIDTH} * HEIGHT, 1);
    file.stream = stream_of(*file.pixels, WIDTH, 9);
    const MapPicture picture = read_ok(file.build());
    CHECK(picture.pixels[0] == 0);
    CHECK(picture.pixels[1] == 1);
    CHECK(picture.pixels[WIDTH] == 0);
    CHECK(picture.warnings.size() == HEIGHT);
    CHECK(picture.warnings[0] == "Ignoring bad adaptive filter type");
}

TEST_CASE("map png: a zero-length PLTE is a palette of no colours", "[map]") {
    MapFile file;
    file.palette = {};
    file.pixels = Bytes(std::size_t{WIDTH} * HEIGHT);
    const MapPicture picture = read_ok(file.build());
    CHECK(picture.palette_count == 0);
    CHECK(picture.palette[0] == BLACK);
}

// ------------------------------------------------- PNG maps: WA.exe's checks

TEST_CASE("map png: sizes", "[map]") {
    const auto size_error = [](std::uint32_t w, std::uint32_t h, MapReadMode mode = MapReadMode::MATCH) {
        // The checks come before the image data is read.
        PngBuilder png;
        png.ihdr(w, h).chunk("waLV", header_bytes()).plte(TWO_COLOURS).idat(Bytes{}).iend();
        return read_failure(png.take(), mode).error;
    };
    CHECK(size_error(632, 32) == MapPngError::SIZE_TOO_SMALL);
    CHECK(size_error(640, 24) == MapPngError::SIZE_TOO_SMALL);
    CHECK(size_error(644, 32) == MapPngError::SIZE_NOT_MULTIPLE_OF_8);
    CHECK(size_error(640, 36) == MapPngError::SIZE_NOT_MULTIPLE_OF_8);
    CHECK(size_error(32512, 32) == MapPngError::SIZE_TOO_BIG);
    CHECK(size_error(640, 32608, MapReadMode::EDITOR) == MapPngError::SIZE_TOO_BIG);
    CHECK(size_error(28416, 32) == MapPngError::ISLAND_TOO_BIG);
    CHECK(size_error(640, 30560) == MapPngError::ISLAND_TOO_BIG);

    MapHeader cavern = sample_header();
    cavern.cavern = 1;
    PngBuilder png;
    png.ihdr(28416, 32).chunk("waLV", header_bytes(cavern)).plte(TWO_COLOURS).idat(Bytes{}).iend();
    const MapPngFailure failure = read_failure(png.take());
    CHECK(failure.error == MapPngError::PNG_ERROR);  // past the checks, into the empty stream
    CHECK(failure.png_message == "Not enough image data");
}

TEST_CASE("map png: the size checks on their own, for a picture the editor loads otherwise", "[map]") {
    using wh::assets::map_size_error;
    CHECK(map_size_error(640, 32, false) == std::nullopt);
    CHECK(map_size_error(28408, 30552, false) == std::nullopt);
    CHECK(map_size_error(16, 8, false) == MapPngError::SIZE_TOO_SMALL);
    CHECK(map_size_error(640, 31, true) == MapPngError::SIZE_TOO_SMALL);
    CHECK(map_size_error(644, 36, false) == MapPngError::SIZE_NOT_MULTIPLE_OF_8);
    CHECK(map_size_error(640, 36, true) == MapPngError::SIZE_NOT_MULTIPLE_OF_8);
    CHECK(map_size_error(28416, 32, false) == MapPngError::ISLAND_TOO_BIG);
    CHECK(map_size_error(640, 30560, false) == MapPngError::ISLAND_TOO_BIG);
    CHECK(map_size_error(28416, 30560, true) == std::nullopt);
    CHECK(map_size_error(32512, 32, true) == MapPngError::SIZE_TOO_BIG);
    CHECK(map_size_error(640, 32608, true) == MapPngError::SIZE_TOO_BIG);
}

TEST_CASE("map png: the editor makes big pictures caverns", "[map]") {
    MapFile file;
    file.before = {};
    file.w = 28416;
    file.pixels = Bytes(std::size_t{28416} * HEIGHT);
    const MapPicture picture = read_ok(file.build(), {.mode = MapReadMode::EDITOR});
    CHECK(picture.header.cavern == 1);
    CHECK(picture.width == 28416);
}

TEST_CASE("map png: the library's size limit", "[map]") {
    const MapFile file;
    const MapPngFailure failure =
        wh::assets::read_map_png(file.build(), {.max_pixels = std::uint64_t{WIDTH} * HEIGHT - 1}).error();
    CHECK(failure.error == MapPngError::TOO_LARGE);
    CHECK_FALSE(wh::assets::original_result(failure, MapReadMode::MATCH));
    CHECK(read_ok(file.build(), {.max_pixels = std::uint64_t{WIDTH} * HEIGHT}).width == WIDTH);
}

TEST_CASE("map png: not an 8-bit palette picture", "[map]") {
    MapFile depth;
    depth.bit_depth = 4;
    depth.pixels = Bytes(std::size_t{WIDTH / 2} * HEIGHT);
    const MapPngFailure failure = read_failure(depth.build());
    CHECK(failure.error == MapPngError::NOT_8BIT_PALETTE);
    CHECK(wh::assets::original_result(failure, MapReadMode::MATCH) == 1);

    PngBuilder interlaced;
    interlaced.ihdr(WIDTH, HEIGHT, 8, 3, 1).chunk("waLV", header_bytes()).plte(TWO_COLOURS).idat(Bytes{}).iend();
    CHECK(read_failure(interlaced.take()).error == MapPngError::NOT_8BIT_PALETTE);
}

TEST_CASE("map png: match mode's palette rules", "[map]") {
    MapFile file;
    file.palette = {Rgb{1, 0, 0}, Rgb{2, 2, 2}};
    CHECK(read_failure(file.build()).error == MapPngError::FIRST_COLOUR_NOT_BLACK);
    file.palette = std::vector<Rgb>(114, BLACK);
    CHECK(read_failure(file.build()).error == MapPngError::TOO_MANY_COLOURS);
    file.palette = std::vector<Rgb>(113, BLACK);
    CHECK(read_ok(file.build()).palette_count == 113);
    // Pixel values past the palette are kept.
    file.palette = TWO_COLOURS;
    file.pixels = Bytes(std::size_t{WIDTH} * HEIGHT, 200);
    CHECK(read_ok(file.build()).pixels[0] == 200);
}

TEST_CASE("map png: what the game's reader returns for each failure", "[map]") {
    const auto result = [](MapPngError error, MapReadMode mode = MapReadMode::MATCH) {
        return wh::assets::original_result({.error = error}, mode);
    };
    CHECK(result(MapPngError::NOT_A_PNG) == 2);
    CHECK(result(MapPngError::PNG_ERROR) == 1);
    CHECK(result(MapPngError::PNG_ERROR, MapReadMode::EDITOR) == -1);

    for (const MapPngError error :
         {MapPngError::MISSING_MAP_CHUNK, MapPngError::MAP_CHUNK_OVERFLOW, MapPngError::PARTIAL_TRANSPARENCY,
          MapPngError::NOT_8BIT_PALETTE, MapPngError::FIRST_COLOUR_NOT_BLACK, MapPngError::TOO_MANY_COLOURS}) {
        CHECK(result(error) == 1);
    }

    CHECK(result(MapPngError::TOO_MANY_COLOURS_WITHOUT_TRANSPARENCY, MapReadMode::EDITOR) == 5);
    CHECK(result(MapPngError::SIZE_TOO_SMALL) == 6);
    CHECK(result(MapPngError::SIZE_TOO_BIG) == 7);
    CHECK(result(MapPngError::ISLAND_TOO_BIG) == 8);
    CHECK(result(MapPngError::SIZE_NOT_MULTIPLE_OF_8) == 9);
    CHECK(result(MapPngError::LARGE_MAP_DECLINED, MapReadMode::EDITOR) == 10);
    CHECK_FALSE(result(MapPngError::TRNS_WITHOUT_PALETTE, MapReadMode::EDITOR));
    CHECK_FALSE(result(MapPngError::TOO_LARGE));
}

TEST_CASE("map png: not a PNG", "[map]") {
    const MapPngFailure failure = read_failure(Bytes{0x89, 'P', 'N', 'G'});
    CHECK(failure.error == MapPngError::NOT_A_PNG);
    CHECK(wh::assets::original_result(failure, MapReadMode::EDITOR) == 2);
    Bytes file = MapFile{}.build();
    file[1] = 'p';
    CHECK(read_failure(file).error == MapPngError::NOT_A_PNG);
}

// ------------------------------------------------- PNG maps: the editor

TEST_CASE("map png editor: a picture without a map chunk gets a made-up header", "[map]") {
    MapFile file;
    file.before = {};
    MapPicture picture = read_ok(file.build(), {.mode = MapReadMode::EDITOR});
    CHECK_FALSE(picture.chunk);
    CHECK(picture.header.seed == 1361955);  // MSVC's rand() from 1: 41, 18467, 6334, 26500
    CHECK(picture.header.object_seed == 207579012);
    CHECK(picture.header.variant == -1);
    CHECK(picture.header.no_indestructible_border == 1);
    CHECK(picture.header.terrain() == TerrainRef{0, 1});
    CHECK(picture.header.spawn_quota == 0);
    CHECK(picture.rand_state == 0xE7847115);

    picture = read_ok(file.build(), {.mode = MapReadMode::EDITOR, .rand_state = 0x12345678});
    CHECK(picture.header.seed == 435477311);
    CHECK(picture.header.object_seed == 637984929);
}

TEST_CASE("map png editor: black becomes transparent and moves to entry 0", "[map]") {
    MapFile file;
    file.before = {};
    file.palette = {Rgb{10, 10, 10}, BLACK, Rgb{200, 0, 0}};
    Bytes pixels;

    for (std::size_t index = 0; index < std::size_t{WIDTH} * HEIGHT / 4; ++index) {
        pixels.insert(pixels.end(), {0, 1, 2, 1});
    }

    file.pixels = pixels;
    const MapPicture picture = read_ok(file.build(), {.mode = MapReadMode::EDITOR});
    CHECK(picture.transparent_index == 1);
    CHECK(std::ranges::equal(std::span(picture.pixels).first(4), Bytes{1, 0, 2, 0}));
    CHECK(picture.palette_count == 3);
    CHECK(picture.palette[0] == BLACK);
    CHECK(picture.palette[1] == Rgb{10, 10, 10});
    CHECK(picture.palette[2] == Rgb{200, 0, 0});
}

TEST_CASE("map png editor: no black and no tRNS: a new transparent entry", "[map]") {
    MapFile file;
    file.before = {};
    file.palette = {Rgb{1, 0, 0}, Rgb{2, 0, 0}, Rgb{3, 0, 0}, Rgb{4, 0, 0}, Rgb{5, 0, 0}};
    file.pixels = Bytes(std::size_t{WIDTH} * HEIGHT, 1);
    const MapPicture picture = read_ok(file.build(), {.mode = MapReadMode::EDITOR});
    CHECK(picture.transparent_index == 5);
    CHECK(picture.palette_count == 2);
    CHECK(picture.pixels[0] == 1);
    CHECK(picture.palette[5] == Rgb{1, 0, 0});
    CHECK(picture.palette[0] == BLACK);

    file.palette = std::vector<Rgb>(113, Rgb{9, 9, 9});
    const MapPngFailure failure = read_failure(file.build(), MapReadMode::EDITOR);
    CHECK(failure.error == MapPngError::TOO_MANY_COLOURS_WITHOUT_TRANSPARENCY);
    CHECK(wh::assets::original_result(failure, MapReadMode::EDITOR) == 5);
}

TEST_CASE("map png editor: tRNS", "[map]") {
    MapFile file;
    file.before = {};
    SECTION("partial alpha is refused") {
        file.trns = Bytes{128, 255};
        const MapPngFailure failure = read_failure(file.build(), MapReadMode::EDITOR);
        CHECK(failure.error == MapPngError::PARTIAL_TRANSPARENCY);
        CHECK(wh::assets::original_result(failure, MapReadMode::EDITOR) == 1);
    }

    SECTION("an unused clear entry and used black: the question") {
        file.palette = {BLACK, Rgb{9, 9, 9}, Rgb{5, 5, 5}};
        file.trns = Bytes{255, 255, 0};
        Bytes pixels;

        for (std::size_t index = 0; index < std::size_t{WIDTH} * HEIGHT / 2; ++index) {
            pixels.insert(pixels.end(), {0, 1});
        }

        file.pixels = pixels;
        MapPicture picture = read_ok(file.build(), {.mode = MapReadMode::EDITOR});
        CHECK(picture.asked_transparency);
        CHECK(picture.transparent_index == 2);
        picture = read_ok(file.build(), {.mode = MapReadMode::EDITOR, .use_black_as_transparent = true});
        CHECK(picture.transparent_index == 0);
        CHECK(picture.pixels[0] == 0);
    }

    SECTION("the clear entry used, or black unused: no question") {
        file.palette = {BLACK, Rgb{9, 9, 9}, Rgb{5, 5, 5}};
        file.trns = Bytes{255, 255, 0};
        Bytes pixels;

        for (std::size_t index = 0; index < std::size_t{WIDTH} * HEIGHT / 4; ++index) {
            pixels.insert(pixels.end(), {0, 1, 2, 2});
        }

        file.pixels = pixels;
        MapPicture picture = read_ok(file.build(), {.mode = MapReadMode::EDITOR});
        CHECK_FALSE(picture.asked_transparency);
        CHECK(picture.transparent_index == 2);
        CHECK(std::ranges::equal(std::span(picture.pixels).first(4), Bytes{2, 1, 0, 0}));
        CHECK(picture.palette_count == 3);

        file.pixels = Bytes(std::size_t{WIDTH} * HEIGHT, 1);
        picture = read_ok(file.build(), {.mode = MapReadMode::EDITOR});
        CHECK_FALSE(picture.asked_transparency);
        CHECK(picture.transparent_index == 2);
        CHECK(picture.pixels[0] == 1);
        CHECK(picture.palette_count == 2);
    }

    SECTION("several clear entries become the first") {
        file.palette = {Rgb{1, 1, 1}, Rgb{2, 2, 2}, Rgb{3, 3, 3}, Rgb{4, 4, 4}};
        file.trns = Bytes{255, 0, 255, 0};
        Bytes pixels;

        for (std::size_t index = 0; index < std::size_t{WIDTH} * HEIGHT / 4; ++index) {
            pixels.insert(pixels.end(), {0, 1, 2, 3});
        }

        file.pixels = pixels;
        const MapPicture picture = read_ok(file.build(), {.mode = MapReadMode::EDITOR});
        CHECK(picture.transparent_index == 1);
        CHECK(std::ranges::equal(std::span(picture.pixels).first(4), Bytes{1, 0, 2, 0}));
        CHECK(picture.palette_count == 3);
        CHECK(picture.palette[1] == Rgb{1, 1, 1});
    }

    SECTION("pixels past the tRNS entries are not cleared") {
        // Only a pixel p < num_trans with alpha 0 becomes the transparent
        // entry.
        file.palette = {Rgb{1, 1, 1}, Rgb{2, 2, 2}, Rgb{3, 3, 3}, Rgb{4, 4, 4}, Rgb{5, 5, 5}};
        file.trns = Bytes{255, 0, 255, 0};
        Bytes pixels;

        for (std::size_t index = 0; index < std::size_t{WIDTH} * HEIGHT / 5; ++index) {
            pixels.insert(pixels.end(), {0, 1, 2, 3, 4});
        }

        file.pixels = pixels;
        const MapPicture picture = read_ok(file.build(), {.mode = MapReadMode::EDITOR});
        CHECK(picture.transparent_index == 1);
        CHECK(std::ranges::equal(std::span(picture.pixels).first(5), Bytes{1, 0, 2, 0, 4}));
        CHECK(picture.palette_count == 5);
    }

    SECTION("a grey picture with tRNS: WA.exe reads address 0") {
        PngBuilder png;
        png.ihdr(WIDTH, HEIGHT, 8, 0).chunk("tRNS", {0, 5}).idat(stream_of(pattern(2))).iend();
        const MapPngFailure failure = read_failure(png.take(), MapReadMode::EDITOR);
        CHECK(failure.error == MapPngError::TRNS_WITHOUT_PALETTE);
        CHECK_FALSE(wh::assets::original_result(failure, MapReadMode::EDITOR));
    }
}

TEST_CASE("map png editor: the large map question", "[map]") {
    const Bytes file = MapFile{}.build();
    MapPicture picture = read_ok(file, {.mode = MapReadMode::EDITOR, .large_map_area = std::uint64_t{WIDTH} * HEIGHT});
    CHECK_FALSE(picture.asked_large_map);
    picture = read_ok(file, {.mode = MapReadMode::EDITOR, .large_map_area = std::uint64_t{1000}});
    CHECK(picture.asked_large_map);
    const MapPngFailure failure =
        wh::assets::read_map_png(
            file, {.mode = MapReadMode::EDITOR, .large_map_area = std::uint64_t{1000}, .accept_large_map = false})
            .error();
    CHECK(failure.error == MapPngError::LARGE_MAP_DECLINED);
    CHECK(wh::assets::original_result(failure, MapReadMode::EDITOR) == 10);
    // Never asked in a match.
    CHECK_FALSE(read_ok(file, {.large_map_area = std::uint64_t{1000}, .accept_large_map = false}).asked_large_map);
}

// -------------------------------------------------------------------- .thm

TEST_CASE("thm: the three types", "[map]") {
    MapHeader header = sample_header();
    header.spawn_quota = 0;  // types 1 and 2 have none: 18
    BytesBuilder generated;
    generated.u32(2).bytes(header_bytes(header));
    auto thm = wh::assets::read_thm(generated.get());
    REQUIRE(thm);
    CHECK(thm->type == ThmType::GENERATED);
    CHECK(thm->header == sample_header());
    CHECK_FALSE(thm->picture);

    BytesBuilder png;
    png.u32(3).bytes(MapFile{}.build());
    thm = wh::assets::read_thm(png.get());
    REQUIRE(thm);
    CHECK(thm->type == ThmType::PNG);
    REQUIRE(thm->picture);
    CHECK(thm->picture.value().pixels == pattern(2));
    CHECK(thm->header == sample_header());

    BytesBuilder lead;
    lead.u32(1).bytes(header_bytes());
    lead.u32(0x4952544C).u32(0x41).u16(1).u16(1920).u16(696).u16(240).u16(240).u16(2).u32(0).u32(0xFFFFFF);
    lead.bytes({1, 2, 3});
    thm = wh::assets::read_thm(lead.get());
    REQUIRE(thm);
    CHECK(thm->type == ThmType::DRAWN);
    CHECK(thm->ltri_picture.size() == 28 + 3);
    CHECK(thm->ltri_picture[0] == 0x4C);
}

TEST_CASE("thm: a generated map's file, as the preview writes it", "[map]") {
    // The type word, then the header; the quota a generated map's file has
    // no room for reads back as 18.
    MapHeader header = sample_header();
    header.spawn_quota = 0;
    BytesBuilder expected;
    expected.u32(2).bytes(header_bytes(header));
    const std::vector<std::uint8_t> file = wh::assets::write_generated_thm(header);
    CHECK(file == expected.get());
    CHECK(file.size() == 44);
    const auto thm = wh::assets::read_thm(file);
    REQUIRE(thm);
    CHECK(thm->type == ThmType::GENERATED);
    CHECK(thm->header == sample_header());
}

TEST_CASE("thm: a drawn map's file reads back as its header and picture", "[map]") {
    constexpr std::size_t PIXELS = std::size_t{wh::assets::CLASSIC_MAP_WIDTH} * wh::assets::CLASSIC_MAP_HEIGHT;
    constexpr std::size_t EARTH_FROM = PIXELS / 4 * 3;
    MapHeader header = sample_header();
    header.spawn_quota = 0;
    Bytes pixels(PIXELS, 0);
    std::fill(pixels.begin() + EARTH_FROM, pixels.end(), std::uint8_t{1});

    const Bytes ltri_picture = wh::assets::ltri::encode(wh::assets::CLASSIC_MAP_WIDTH, pixels);
    const Bytes file = wh::assets::write_drawn_thm(header, ltri_picture);
    const auto thm = wh::assets::read_thm(file);
    REQUIRE(thm);
    CHECK(thm->type == ThmType::DRAWN);
    CHECK(thm->header == sample_header());
    CHECK(thm->ltri_picture == ltri_picture);
    const auto picture = wh::assets::ltri::decode(thm->ltri_picture);
    REQUIRE(picture);
    CHECK(picture->width == wh::assets::CLASSIC_MAP_WIDTH);
    CHECK(picture->height == wh::assets::CLASSIC_MAP_HEIGHT);
    CHECK(picture->pixels == pixels);
}

TEST_CASE("thm: failures", "[map]") {
    const auto failure = [](const Bytes& file) {
        const auto thm = wh::assets::read_thm(file);
        REQUIRE_FALSE(thm);
        return thm.error();
    };
    CHECK(failure(Bytes{2, 0, 0}).error == ThmError::SHORT_TYPE);
    CHECK(failure(BytesBuilder().u32(2).zeros(39).take()).error == ThmError::SHORT_HEADER);
    CHECK(failure(BytesBuilder().u32(4).bytes(header_bytes()).take()).error == ThmError::UNKNOWN_TYPE);
    CHECK(failure(BytesBuilder().u32(0).bytes(header_bytes()).take()).error == ThmError::UNKNOWN_TYPE);

    MapHeader bad = sample_header();
    bad.terrain_word = 28;
    const ThmFailure invalid = failure(BytesBuilder().u32(2).bytes(header_bytes(bad)).take());
    CHECK(invalid.error == ThmError::INVALID_HEADER);
    CHECK(invalid.header_problem == MapHeaderProblem::TERRAIN_OUT_OF_RANGE);

    MapFile no_chunk;
    no_chunk.before = {};
    const ThmFailure png = failure(BytesBuilder().u32(3).bytes(no_chunk.build()).take());
    CHECK(png.error == ThmError::PNG);
    REQUIRE(png.png);
    CHECK(png.png.value().error == MapPngError::MISSING_MAP_CHUNK);

    // The drawn map's picture header the game checks, field by field.
    struct Lead {
        std::uint32_t magic = 0x4952544C;
        std::uint32_t flags = 1;
        std::uint16_t one = 1;
        std::uint16_t w = 1920;
        std::uint16_t h = 696;
        std::uint16_t stride_b = 240;
        std::uint16_t two = 2;
        std::uint32_t zero = 0;
        std::uint32_t white = 0xFFFFFF;
    };

    const auto lead = [](const Lead& fields) {
        return BytesBuilder()
            .u32(1)
            .bytes(header_bytes())
            .u32(fields.magic)
            .u32(fields.flags)
            .u16(fields.one)
            .u16(fields.w)
            .u16(fields.h)
            .u16(240)
            .u16(fields.stride_b)
            .u16(fields.two)
            .u32(fields.zero)
            .u32(fields.white)
            .take();
    };
    CHECK(failure(BytesBuilder().u32(1).bytes(header_bytes()).u32(0x4952544C).take()).error ==
          ThmError::SHORT_LTRI_HEADER);
    CHECK(failure(lead({.magic = 0x4952544D})).error == ThmError::NOT_LTRI);
    CHECK(failure(lead({.flags = 3})).error == ThmError::LTRI_NOT_1920X696X1);
    CHECK(failure(lead({.one = 4})).error == ThmError::LTRI_NOT_1920X696X1);
    CHECK(failure(lead({.w = 1919})).error == ThmError::LTRI_NOT_1920X696X1);
    CHECK(failure(lead({.h = 695})).error == ThmError::LTRI_NOT_1920X696X1);
    CHECK(failure(lead({.stride_b = 241})).error == ThmError::LTRI_HEADER_MISMATCH);
    CHECK(failure(lead({.two = 1})).error == ThmError::LTRI_HEADER_MISMATCH);
    CHECK(failure(lead({.zero = 1})).error == ThmError::LTRI_HEADER_MISMATCH);
    CHECK(failure(lead({.white = 0xFFFFFE})).error == ThmError::LTRI_HEADER_MISMATCH);
    CHECK(wh::assets::read_thm(lead({})));
    CHECK(wh::assets::read_thm(lead({.flags = 0x41})));  // the compression flag is ignored
}

// --------------------------------------------------------- .lev and .cus

TEST_CASE("lev and cus", "[map]") {
    MapHeader header = sample_header();
    const auto lev = wh::assets::read_lev(header_bytes(header));
    REQUIRE(lev);
    CHECK(*lev == header);
    CHECK(wh::assets::read_lev(Bytes(39)).error() == EditorMapError::SHORT_HEADER);

    BytesBuilder cus;
    cus.bytes(header_bytes(header));

    for (std::uint8_t index = 0; index < 64; ++index) {
        cus.u8(index).u8(static_cast<std::uint8_t>(index + 1)).u8(static_cast<std::uint8_t>(index + 2)).u8(0);
    }

    cus.zeros(1920 * 696 - 1).u8(7);
    const auto map = wh::assets::read_cus(cus.get());
    REQUIRE(map);
    header.spawn_quota = 0;
    CHECK(map->header == header);
    CHECK(map->picture.width == 1920);
    CHECK(map->picture.height == 696);
    CHECK(map->picture.palette[0] == BLACK);
    CHECK(map->picture.palette[1] == Rgb{2, 1, 0});
    CHECK(map->picture.palette[64] == Rgb{65, 64, 63});
    CHECK(map->picture.palette_count == 65);
    CHECK(map->picture.pixels.size() == std::size_t{1920} * 696);
    CHECK(map->picture.pixels.back() == 7);

    Bytes short_cus = cus.take();
    short_cus.pop_back();
    CHECK(wh::assets::read_cus(short_cus).error() == EditorMapError::TRUNCATED_CUS);
    CHECK(wh::assets::read_cus(Bytes(39)).error() == EditorMapError::SHORT_HEADER);
}

// ------------------------------------------------- image landscapes, ImgHoles

TEST_CASE("image landscapes: the table and the paths", "[map]") {
    const auto images = wh::assets::image_landscapes();
    REQUIRE(images.size() == 52);
    CHECK(images.front().name == "ArtClass");
    CHECK(images.back().name == "Wormore");
    std::vector<std::string_view> flagged;

    for (const auto& image : images) {
        if (image.settings_flag) {
            flagged.push_back(image.name);
        }
    }

    CHECK(flagged == std::vector<std::string_view>{"Horny", "Junk", "Tech"});
    CHECK(wh::assets::image_landscape_path("DATA", "Beach") == "DATA\\Image\\Beach.img");
    CHECK(wh::assets::imgholes_path("Paris") == "data\\ImgHoles\\Paris.bin");
}

TEST_CASE("imgholes: the seed's first draw lands on a good draw", "[map]") {
    const Bytes every(1840, 18);

    for (const std::uint32_t random : {0U, 0x12345678U, 0xFFFFFFFFU, 0x9ABCDEF0U}) {
        const auto pick = wh::assets::pick_image_map_seed(every, random);
        REQUIRE(pick.draw);
        // One LCG step later: random's low word, and draw + 1840 * (quotient mod 36) above it.
        const std::uint32_t state = pick.seed * 1664525U + 1013904223U;
        const std::uint32_t quotient = (random >> 16) / 1840;
        CHECK((state & 0xFFFF) == (random & 0xFFFF));
        CHECK((state >> 16) == ((pick.draw.value() + 1840 * (quotient % 36)) & 0xFFFF));
    }

    CHECK(wh::assets::pick_image_map_seed(every, 0x12345678).seed == 0xDED5DA3D);
    CHECK(wh::assets::pick_image_map_seed(every, 0x12345678).draw == 0x3D4);

    Bytes two(1840, 0);
    two[5] = 18;
    two[1000] = 30;
    const auto pick = wh::assets::pick_image_map_seed(two, 0xABCD1234);
    CHECK(pick.draw == 1000);
    CHECK(pick.seed == 0x614DF1E9);

    CHECK(wh::assets::pick_image_map_seed(Bytes(1840, 17), 42).seed == 42);
    CHECK_FALSE(wh::assets::pick_image_map_seed(Bytes(1840, 17), 42).draw);
    CHECK(wh::assets::pick_image_map_seed(Bytes(1839, 18), 42).seed == 42);
}

namespace {

// A map file of `type` whose header has `water`, terrain version `terrain`
// and generator version `version`; a PNG of `width` x `height` with
// `colours` palette entries.
struct OldestCase {
    ThmType type = ThmType::GENERATED;
    std::int32_t water = 0;
    std::int32_t terrain = 0;
    std::uint16_t version = wh::assets::DEFAULT_SPAWN_QUOTA;
    std::uint32_t width = wh::assets::CLASSIC_MAP_WIDTH;
    std::uint32_t height = wh::assets::CLASSIC_MAP_HEIGHT;
    std::uint16_t colours = 65;
    std::int32_t cavern = 0;
};

std::int32_t oldest_of(const OldestCase& from) {
    wh::assets::ThmFile map;
    map.type = from.type;
    map.header.water_percent = from.water;
    // The word's high half is the terrain's version.
    constexpr std::uint32_t TERRAIN_INDEX = 3;
    map.header.terrain_word =
        (static_cast<std::uint32_t>(static_cast<std::uint16_t>(from.terrain)) << 16U) | TERRAIN_INDEX;
    map.header.spawn_quota = from.version;
    map.header.cavern = from.cavern;
    if (from.type == ThmType::PNG) {
        MapPicture picture;
        picture.header = map.header;
        picture.width = from.width;
        picture.height = from.height;
        picture.palette_count = from.colours;
        map.picture = std::move(picture);
    }

    return wh::assets::oldest_map_version(map);
}

}  // namespace

TEST_CASE("thm: the oldest version a map file plays on, as WA.exe gives it", "[map]") {
    // A generated or drawn map: its water, then its terrain's version.
    for (const ThmType type : {ThmType::GENERATED, ThmType::DRAWN}) {
        CHECK(oldest_of({.type = type}) == -1);
        CHECK(oldest_of({.type = type, .terrain = 1}) == 43);
        CHECK(oldest_of({.type = type, .terrain = -1}) == -2);
        CHECK(oldest_of({.type = type, .terrain = -2}) == -4);
        CHECK(oldest_of({.type = type, .water = 50, .terrain = 1}) == 43);
        CHECK(oldest_of({.type = type, .water = 51}) == 72);
        // The water is compared unsigned.
        CHECK(oldest_of({.type = type, .water = -1}) == 72);
    }

    // A PNG: its generator version first, then the water, its height, the
    // version again and its size.
    const OldestCase png{.type = ThmType::PNG};
    CHECK(oldest_of({.type = ThmType::PNG, .water = 60, .version = 256}) == 203);
    CHECK(oldest_of({.type = ThmType::PNG, .water = 60, .version = 255}) == 72);
    CHECK(oldest_of({.type = ThmType::PNG, .version = 33, .height = 30552}) == 60);
    CHECK(oldest_of({.type = ThmType::PNG, .version = 33, .height = 30551}) == 58);
    CHECK(oldest_of({.type = ThmType::PNG, .height = 32600, .cavern = 1}) == 60);
    CHECK(oldest_of({.type = ThmType::PNG, .height = 32599, .cavern = 1}) == 52);
    CHECK(oldest_of({.type = ThmType::PNG, .version = 33}) == 58);
    CHECK(oldest_of({.type = ThmType::PNG, .version = 32}) == 53);
    CHECK(oldest_of({.type = ThmType::PNG, .version = 19}) == 53);
    // Another size than 1920 x 696: 50 in steps of 64 by 232 from 1920 by
    // 232, else 52.
    CHECK(oldest_of({.type = ThmType::PNG, .width = 1984, .height = 696}) == 50);
    CHECK(oldest_of({.type = ThmType::PNG, .width = 1920, .height = 232}) == 50);
    CHECK(oldest_of({.type = ThmType::PNG, .width = 1921, .height = 696}) == 52);
    CHECK(oldest_of({.type = ThmType::PNG, .width = 1920, .height = 697}) == 52);
    CHECK(oldest_of({.type = ThmType::PNG, .width = 1856, .height = 696}) == 52);
    CHECK(oldest_of({.type = ThmType::PNG, .width = 1920, .height = 0}) == 52);
    // 1920 x 696: the terrain's version, and at 0 its colours.
    CHECK(oldest_of({.type = ThmType::PNG, .terrain = 1}) == 43);
    CHECK(oldest_of({.type = ThmType::PNG, .terrain = -1}) == -2);
    CHECK(oldest_of({.type = ThmType::PNG, .terrain = -2}) == -4);
    CHECK(oldest_of(png) == 4);
    CHECK(oldest_of({.type = ThmType::PNG, .colours = 66}) == 16);
    CHECK(oldest_of({.type = ThmType::PNG, .colours = 97}) == 16);
    CHECK(oldest_of({.type = ThmType::PNG, .colours = 98}) == 42);
    // An older generator's version, with few colours too, is 42 as well.
    CHECK(oldest_of({.type = ThmType::PNG, .version = 17}) == 42);
    // A terrain version the game refuses gives -1.
    CHECK(oldest_of({.type = ThmType::PNG, .terrain = -3}) == -1);
    // A PNG without its picture counts as no PNG.
    wh::assets::ThmFile pictureless;
    pictureless.type = ThmType::PNG;
    CHECK(wh::assets::oldest_map_version(pictureless) == -1);
}
