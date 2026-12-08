// SPDX-License-Identifier: GPL-3.0-or-later
// The Map editor's PNG: its chunks in the editor's order, the rows as
// libpng deflates them, and the map reading back as it was written.
#include <wh/assets/maps/map.hh>

#include <support/png_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>
#include <zlib.h>

using wh::assets::MAP_PNG_IDAT_BYTES;
using wh::assets::MapHeader;
using wh::assets::MapPicture;
using wh::assets::MapPngOptions;
using wh::assets::MapReadMode;
using wh::assets::Rgb;
using wh::assets::THM_TYPE_BYTES;
using wh::assets::ThmType;
using wh::assets::test::Bytes;

namespace {

constexpr std::uint32_t WIDTH = 640;
constexpr std::uint32_t HEIGHT = 40;
constexpr std::uint16_t COLOURS = 5;
constexpr std::size_t SIGNATURE_BYTES = 8;

struct Chunk {
    std::string name;
    Bytes data;
};

std::uint32_t big_u32(std::span<const std::uint8_t> bytes, std::size_t at) {
    return (std::uint32_t{bytes[at]} << 24U) | (std::uint32_t{bytes[at + 1]} << 16U) |
           (std::uint32_t{bytes[at + 2]} << 8U) | std::uint32_t{bytes[at + 3]};
}

// The file's chunks after the signature; each CRC must hold.
std::vector<Chunk> chunks_of(std::span<const std::uint8_t> file) {
    std::vector<Chunk> chunks;
    std::size_t at = SIGNATURE_BYTES;
    while (at < file.size()) {
        const std::uint32_t length = big_u32(file, at);
        const auto named = file.subspan(at + 4, 4 + std::size_t{length});
        CHECK(big_u32(file, at + 8 + length) == wh::assets::test::png_crc(named));
        std::string name;
        for (const std::uint8_t letter : named.first(4)) {
            name.push_back(static_cast<char>(letter));
        }
        chunks.push_back({.name = std::move(name), .data = Bytes(named.begin() + 4, named.end())});
        at += 12 + std::size_t{length};
    }
    return chunks;
}

MapHeader sample_header() {
    MapHeader header;
    header.seed = 0x1234'5678;
    header.object_seed = 0x9ABC;
    header.cavern = 1;
    header.objects_percent = 40;
    header.bridges_percent = 20;
    header.terrain_word = 0x10006;
    return header;
}

// A colour map as the editor holds one: entry 0 transparent black.
MapPicture sample_picture(std::uint32_t width = WIDTH, std::uint32_t height = HEIGHT) {
    MapPicture picture;
    picture.header = sample_header();
    picture.width = width;
    picture.height = height;
    picture.palette_count = COLOURS;
    picture.palette[1] = Rgb{.red = 200, .green = 100, .blue = 50};
    picture.palette[2] = Rgb{.red = 10, .green = 20, .blue = 30};
    picture.palette[3] = Rgb{.red = 255, .green = 255, .blue = 255};
    picture.palette[4] = Rgb{.red = 1, .green = 2, .blue = 3};
    picture.pixels.resize(std::size_t{width} * height);
    for (std::size_t i = 0; i < picture.pixels.size(); ++i) {
        picture.pixels[i] = static_cast<std::uint8_t>((i / 7 + i / width) % COLOURS);
    }
    return picture;
}

Bytes inflated(Bytes stream, std::size_t size) {
    Bytes out(size + 1);
    z_stream z{};
    CHECK(inflateInit(&z) == Z_OK);
    z.next_in = stream.data();
    z.avail_in = static_cast<uInt>(stream.size());
    z.next_out = out.data();
    z.avail_out = static_cast<uInt>(out.size());
    CHECK(inflate(&z, Z_FINISH) == Z_STREAM_END);
    out.resize(out.size() - z.avail_out);
    inflateEnd(&z);
    return out;
}

}  // namespace

TEST_CASE("map png writer: the editor's chunks, in its order", "[map]") {
    const MapPicture picture = sample_picture();
    const auto file = wh::assets::write_map_png(picture);
    REQUIRE(file);
    CHECK(Bytes(file.value().begin(), file.value().begin() + SIGNATURE_BYTES) ==
          Bytes{0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A});

    const auto chunks = chunks_of(file.value());
    REQUIRE(chunks.size() == 6);
    CHECK(chunks[0].name == "IHDR");
    Bytes ihdr;
    wh::assets::test::put_big_endian(ihdr, WIDTH);
    wh::assets::test::put_big_endian(ihdr, HEIGHT);
    ihdr.insert(ihdr.end(), {8, 3, 0, 0, 0});
    CHECK(chunks[0].data == ihdr);

    CHECK(chunks[1].name == "waLV");
    CHECK(chunks[1].data == wh::assets::write_map_chunk(picture.header));

    CHECK(chunks[2].name == "PLTE");
    CHECK(chunks[2].data == Bytes{0, 0, 0, 200, 100, 50, 10, 20, 30, 255, 255, 255, 1, 2, 3});
    CHECK(chunks[3].name == "tRNS");
    CHECK(chunks[3].data == Bytes{0, 255, 255, 255, 255});

    // The rows, unfiltered, at level 9 (the stream's second byte says so).
    CHECK(chunks[4].name == "IDAT");
    const Bytes rows = wh::assets::test::raw_rows(picture.pixels, WIDTH);
    CHECK(chunks[4].data == wh::assets::test::deflate_bytes(rows));
    CHECK(chunks[4].data.at(1) == 0xDA);
    CHECK(inflated(chunks[4].data, rows.size()) == rows);

    CHECK(chunks[5].name == "IEND");
    CHECK(chunks[5].data.empty());
}

TEST_CASE("map png writer: a long stream goes out in IDATs of the compression buffer's size", "[map]") {
    // Noise doesn't compress, so the stream runs over several buffers.
    MapPicture picture = sample_picture(WIDTH, 240);
    std::mt19937 noise(7);
    for (auto& pixel : picture.pixels) {
        pixel = static_cast<std::uint8_t>(noise() % COLOURS);
    }
    const auto file = wh::assets::write_map_png(picture);
    REQUIRE(file);

    Bytes stream;
    std::vector<std::size_t> sizes;
    for (const Chunk& chunk : chunks_of(file.value())) {
        if (chunk.name == "IDAT") {
            sizes.push_back(chunk.data.size());
            stream.insert(stream.end(), chunk.data.begin(), chunk.data.end());
        }
    }
    REQUIRE(sizes.size() > 2);
    // The game's PNG files use 15360-byte compressed chunks, where stock libpng uses 8192.
    CHECK(sizes.front() == 15'360);
    for (std::size_t i = 0; i + 1 < sizes.size(); ++i) {
        CHECK(sizes[i] == MAP_PNG_IDAT_BYTES);
    }
    CHECK(sizes.back() > 0);
    CHECK(sizes.back() <= MAP_PNG_IDAT_BYTES);

    const Bytes rows = wh::assets::test::raw_rows(picture.pixels, WIDTH);
    CHECK(stream == wh::assets::test::deflate_bytes(rows));
}

TEST_CASE("map png writer: the map reads back as it was written", "[map]") {
    MapPicture picture = sample_picture();

    SECTION("the classic version: a 40-byte chunk") { picture.header.spawn_quota = wh::assets::DEFAULT_SPAWN_QUOTA; }
    SECTION("a version below 256: 41 bytes") { picture.header.spawn_quota = 40; }
    SECTION("a version of 256 or more: 42 bytes") { picture.header.spawn_quota = 300; }

    const auto file = wh::assets::write_map_png(picture);
    REQUIRE(file);
    const auto match = wh::assets::read_map_png(file.value());
    REQUIRE(match);
    CHECK(match->header == picture.header);
    CHECK(match->width == WIDTH);
    CHECK(match->height == HEIGHT);
    CHECK(match->palette_count == COLOURS);
    CHECK(match->palette == picture.palette);
    CHECK(match->pixels == picture.pixels);
    CHECK(match->warnings.empty());
    const auto again = wh::assets::read_map_png(file.value());
    REQUIRE(again);
    CHECK(*again == *match);

    const auto editor = wh::assets::read_map_png(file.value(), MapPngOptions{.mode = MapReadMode::EDITOR});
    REQUIRE(editor);
    CHECK(editor->header == picture.header);
    CHECK(editor->palette_count == COLOURS);
    CHECK(editor->pixels == picture.pixels);
}

TEST_CASE("map png writer: current.thm of a colour map is type 3 and the PNG", "[map]") {
    const MapPicture picture = sample_picture();
    const auto thm = wh::assets::write_png_thm(picture);
    REQUIRE(thm);
    CHECK(Bytes(thm.value().begin(), thm.value().begin() + THM_TYPE_BYTES) == Bytes{3, 0, 0, 0});
    CHECK(Bytes(thm.value().begin() + THM_TYPE_BYTES, thm.value().end()) == wh::assets::write_map_png(picture).value());

    const auto read = wh::assets::read_thm(thm.value());
    REQUIRE(read);
    CHECK(read->type == ThmType::PNG);
    CHECK(read->header == picture.header);
    REQUIRE(read->picture);
    CHECK(read.value().picture.value().pixels == picture.pixels);

    // Its PNG is what follows the type; another type, or a file under 4
    // bytes, has none.
    const auto png = wh::assets::thm_png(thm.value());
    REQUIRE(png);
    CHECK(Bytes(png.value().begin(), png.value().end()) == wh::assets::write_map_png(picture).value());
    CHECK_FALSE(wh::assets::thm_png(wh::assets::write_generated_thm(picture.header)));
    CHECK_FALSE(wh::assets::thm_png(Bytes{3, 0, 0}));
}

TEST_CASE("map png writer: the rows deflated once take any header after it", "[map]") {
    const MapPicture picture = sample_picture();
    const auto image = wh::assets::write_map_png_image(picture);
    REQUIRE(image);
    CHECK(wh::assets::write_map_png(picture.header, image.value()) == wh::assets::write_map_png(picture).value());

    // Another header: the same file as the picture written with it.
    MapPicture changed = picture;
    changed.header.seed = 0x0BAD'F00D;
    changed.header.terrain_word = 0x2000B;
    changed.header.no_indestructible_border = 1;
    CHECK(wh::assets::write_map_png(changed.header, image.value()) == wh::assets::write_map_png(changed).value());
    CHECK(wh::assets::write_png_thm(changed.header, image.value()) == wh::assets::write_png_thm(changed).value());

    MapPicture short_rows = picture;
    short_rows.pixels.pop_back();
    CHECK_FALSE(wh::assets::write_map_png_image(short_rows));
}

TEST_CASE("map png writer: pixels that are not width * height, or over 256 colours, write nothing", "[map]") {
    MapPicture short_rows = sample_picture();
    short_rows.pixels.pop_back();
    CHECK_FALSE(wh::assets::write_map_png(short_rows));
    CHECK_FALSE(wh::assets::write_png_thm(short_rows));

    MapPicture too_many = sample_picture();
    too_many.palette_count = 257;
    CHECK_FALSE(wh::assets::write_map_png(too_many));

    MapPicture all = sample_picture();
    all.palette_count = 256;
    const auto file = wh::assets::write_map_png(all);
    REQUIRE(file);
    CHECK(chunks_of(file.value())[2].data.size() == 768);
}
