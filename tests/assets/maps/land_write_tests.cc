// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::write_land: the layout the game writes, the art palettised
// through the registry, the round trip through read_land, and every
// refusal.
#include <wh/assets/maps/land.hh>

#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

using wh::assets::Image;
using wh::assets::Land;
using wh::assets::LandWriteError;
using wh::assets::PaletteRegistry;
using wh::assets::Rgb;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

const Rgb SAND{210, 180, 120};
const Rgb ROCK{90, 90, 100};
const Rgb MOSS{20, 140, 30};

// A picture in memory, rows `rows` of `width` pixels (1-bit: one value a
// pixel, packed here).
Image memory_picture(std::uint8_t bits, std::uint16_t width, const std::vector<std::vector<std::uint8_t>>& rows) {
    Image picture;
    picture.bits_per_pixel = bits;
    picture.flags = bits;
    picture.width = width;
    picture.height = static_cast<std::uint16_t>(rows.size());
    picture.stride = ((std::size_t{bits} * width + 7) / 8 + 3) & ~std::size_t{3};
    picture.pixels.assign(picture.stride * rows.size() + wh::assets::IMAGE_SLACK, 0);

    for (std::size_t y = 0; y < rows.size(); ++y) {
        for (std::size_t x = 0; x < width; ++x) {
            if (bits == 8) {
                picture.pixels[y * picture.stride + x] = rows[y][x];
            } else if (rows[y][x] != 0) {
                picture.pixels[y * picture.stride + x / 8] |= static_cast<std::uint8_t>(1u << (x % 8));
            }
        }
    }

    return picture;
}

// A 5x2 land whose art uses registry indices 3 and 7 (and 0), in a registry
// that also holds an unused colour at index 5.
struct Sample {
    PaletteRegistry registry{3, 9};
    Land land;
};

Sample sample() {
    Sample sample;
    CHECK(sample.registry.find_or_add(ROCK) == 3);
    CHECK(sample.registry.find_or_add(MOSS) == 4);
    CHECK(sample.registry.find_or_add(Rgb{1, 2, 3}) == 5);
    CHECK(sample.registry.find_or_add(Rgb{4, 5, 6}) == 6);
    CHECK(sample.registry.find_or_add(SAND) == 7);
    Land& land = sample.land;
    land.border = 1;
    land.water_bottom_percent = 25;
    land.theme_art_flag = 18;
    land.spawn_points = {{.x = 10, .y = -20}, {.x = 300, .y = 40}};
    land.art = memory_picture(8, 5, {{7, 0, 3, 3, 7}, {0, 0, 7, 0, 3}});
    land.collision = memory_picture(1, 5, {{1, 0, 1, 1, 1}, {0, 0, 1, 0, 1}});
    land.mask = memory_picture(1, 5, {{0, 1, 0, 0, 0}, {1, 1, 0, 1, 0}});
    land.theme_directory = "Data\\Custom\\Snow";
    land.water_directory = "Data\\water\\blue";
    return sample;
}

Bytes expected_file() {
    BytesBuilder file;
    file.u32(wh::assets::LAND_MAGIC).u32(0).u32(5).u32(2).u32(1).u32(25).u32(18).u32(2);
    file.u32(10).u32(static_cast<std::uint32_t>(-20)).u32(300).u32(40);
    const std::size_t art = file.size();
    // Indices 3 and 7 are used: rock ranks 1, sand 2.
    file.u32(wh::assets::IMAGE_MAGIC).u32(0).u16(0x8008).u16(2).rgb(ROCK).rgb(SAND).u16(5).u16(2);
    file.bytes({2, 0, 1, 1, 2, 0, 0, 2, 0, 1});
    file.patch_u32(art + 4, static_cast<std::uint32_t>(file.size() - art));
    const std::size_t collision = file.size();
    file.u32(wh::assets::IMAGE_MAGIC).u32(0).u16(1).u16(5).u16(2).bytes({0b11101, 0b10100});
    file.patch_u32(collision + 4, static_cast<std::uint32_t>(file.size() - collision));
    const std::size_t mask = file.size();
    file.u32(wh::assets::IMAGE_MAGIC).u32(0).u16(1).u16(5).u16(2).bytes({0b00010, 0b01011});
    file.patch_u32(mask + 4, static_cast<std::uint32_t>(file.size() - mask));
    file.u8(16).text("Data\\Custom\\Snow").u8(15).text("Data\\water\\blue");
    file.patch_u32(4, static_cast<std::uint32_t>(file.size()));
    return file.take();
}

}  // namespace

TEST_CASE("write_land writes the header, the palettised art, both masks and the directories", "[land]") {
    const Sample input = sample();
    const auto file = wh::assets::write_land(input.land, input.registry);
    REQUIRE(file);
    CHECK(*file == expected_file());
}

TEST_CASE("write_land takes the size and length from the art, not from the land's header fields", "[land]") {
    Sample input = sample();
    input.land.magic = 1;
    input.land.file_length = 2;
    input.land.width = 3;
    input.land.height = 4;
    const auto file = wh::assets::write_land(input.land, input.registry);
    REQUIRE(file);
    CHECK(*file == expected_file());
}

TEST_CASE("a written land reads back with a fresh registry and writes the same bytes again", "[land]") {
    const Sample input = sample();
    const auto file = wh::assets::write_land(input.land, input.registry);
    REQUIRE(file);
    PaletteRegistry fresh(1, 255);
    const auto land = wh::assets::read_land(*file, fresh);
    REQUIRE(land);
    CHECK(land->spawn_points == input.land.spawn_points);
    CHECK(land->art.palette == std::vector<Rgb>{ROCK, SAND});
    CHECK(land->theme_directory == input.land.theme_directory);
    const auto again = wh::assets::write_land(*land, fresh);
    REQUIRE(again);
    CHECK(*again == *file);
}

TEST_CASE("write_land refuses what WA.exe's writer cannot write faithfully", "[land]") {
    const auto refusal = [](const Sample& input) {
        const auto file = wh::assets::write_land(input.land, input.registry);
        REQUIRE_FALSE(file);
        return file.error();
    };
    Sample input = sample();
    input.land.art.bits_per_pixel = 1;
    CHECK(refusal(input) == LandWriteError::ART_NOT_8_BIT);

    input = sample();
    input.land.collision.reset();
    CHECK(refusal(input) == LandWriteError::MASK_MISSING);
    input = sample();
    input.land.collision.value().bits_per_pixel = 8;
    CHECK(refusal(input) == LandWriteError::MASK_MISSING);
    input = sample();
    input.land.mask.reset();
    CHECK(refusal(input) == LandWriteError::MASK_MISSING);
    input = sample();
    input.land.mask.value().bits_per_pixel = 8;
    CHECK(refusal(input) == LandWriteError::MASK_MISSING);

    input = sample();
    input.land.art.stride = 4;
    CHECK(refusal(input) == LandWriteError::PICTURE_TOO_SHORT);
    input = sample();
    input.land.art.pixels.resize(10);
    CHECK(refusal(input) == LandWriteError::PICTURE_TOO_SHORT);
    input = sample();
    input.land.collision.value().pixels.resize(3);
    CHECK(refusal(input) == LandWriteError::PICTURE_TOO_SHORT);
    input = sample();
    input.land.mask.value().pixels.clear();
    CHECK(refusal(input) == LandWriteError::PICTURE_TOO_SHORT);

    input = sample();
    input.land.spawn_points.resize(wh::assets::MAX_LAND_SPAWN_POINTS + 1);
    CHECK(refusal(input) == LandWriteError::TOO_MANY_SPAWN_POINTS);

    input = sample();
    input.land.theme_directory = std::string(256, 'a');
    CHECK(refusal(input) == LandWriteError::DIRECTORY_TOO_LONG);
    input = sample();
    input.land.water_directory = std::string(256, 'a');
    CHECK(refusal(input) == LandWriteError::DIRECTORY_TOO_LONG);

    input = sample();
    input.land.art.pixels[1] = 8;  // never handed out
    CHECK(refusal(input) == LandWriteError::UNREGISTERED_COLOUR);
}

TEST_CASE("the longest directories write", "[land]") {
    Sample input = sample();
    input.land.theme_directory = std::string(255, 't');
    input.land.water_directory = std::string(255, 'w');
    input.land.spawn_points.resize(wh::assets::MAX_LAND_SPAWN_POINTS);
    const auto file = wh::assets::write_land(input.land, input.registry);
    REQUIRE(file);
    PaletteRegistry fresh(1, 255);
    const auto land = wh::assets::read_land(*file, fresh);
    REQUIRE(land);
    CHECK(land->theme_directory == input.land.theme_directory);
    CHECK(land->water_directory == input.land.water_directory);
    CHECK(land->spawn_points.size() == wh::assets::MAX_LAND_SPAWN_POINTS);
}
