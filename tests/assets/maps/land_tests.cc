// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::read_land: the header, spawn points, the three pictures read
// back to back, the directories, and every error.
#include <wh/assets/maps/land.hh>

#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::assets::ImageError;
using wh::assets::Land;
using wh::assets::LandError;
using wh::assets::LandPoint;
using wh::assets::PaletteRegistry;
using wh::assets::Rgb;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

const Rgb SAND{210, 180, 120};

// An uncompressed picture; length = its own size.
Bytes picture(std::uint16_t flags, std::uint16_t width, std::uint16_t height, const Bytes& rows,
              const std::vector<Rgb>& colours = {}) {
    BytesBuilder image;
    image.u32(wh::assets::IMAGE_MAGIC).u32(0).u16(flags);

    if (!colours.empty()) {
        image.u16(static_cast<std::uint16_t>(colours.size()));

        for (const Rgb& colour : colours) {
            image.rgb(colour);
        }
    }

    image.u16(width).u16(height).bytes(rows);
    image.patch_u32(4, static_cast<std::uint32_t>(image.size()));
    return image.take();
}

BytesBuilder land_header(std::uint32_t spawn_count) {
    BytesBuilder file;
    file.u32(wh::assets::LAND_MAGIC).u32(0).u32(3).u32(2).u32(1).u32(25).u32(18).u32(spawn_count);
    return file;
}

// A 3x2 land: art with one colour (odd size, so nothing is aligned), two
// 1-bit masks, two spawn points and both directories.
BytesBuilder land_file(const Bytes& second_mask = picture(1, 3, 2, {0b011, 0b110})) {
    BytesBuilder file = land_header(2);
    file.u32(10).u32(20).u32(static_cast<std::uint32_t>(-5)).u32(1);
    file.bytes(picture(0x8008, 3, 2, {1, 0, 1, 0, 1, 1}, {SAND}));
    file.bytes(picture(1, 3, 2, {0b101, 0b010}));
    file.bytes(second_mask);
    file.u8(15).text("Data\\Level\\Snow").u8(15).text("Data\\water\\blue");
    file.patch_u32(4, static_cast<std::uint32_t>(file.size()));
    return file;
}

Land read(const Bytes& file, PaletteRegistry& registry) {
    auto land = wh::assets::read_land(file, registry);
    REQUIRE(land.has_value());
    return std::move(*land);
}

void check_error(const Bytes& file, LandError error, std::optional<ImageError> image_error = std::nullopt) {
    PaletteRegistry registry(1, 254);
    const auto land = wh::assets::read_land(file, registry);
    REQUIRE_FALSE(land.has_value());
    CHECK(land.error().error == error);
    CHECK(land.error().image_error == image_error);
}

}  // namespace

TEST_CASE("land.dat reads its header, spawn points, three pictures and directories", "[land]") {
    PaletteRegistry registry(1, 254);
    REQUIRE(registry.find_or_add(Rgb{1, 1, 1}) == 1);
    const Bytes file = land_file().take();
    const Land land = read(file, registry);
    CHECK(land.magic == wh::assets::LAND_MAGIC);
    CHECK(land.file_length == file.size());
    CHECK(land.width == 3);
    CHECK(land.height == 2);
    CHECK(land.border == 1);
    CHECK(land.water_bottom_percent == 25);
    CHECK(land.theme_art_flag == 18);
    CHECK(land.spawn_points == std::vector<LandPoint>{{10, 20}, {-5, 1}});
    // The art's colour went to the registry after the one already there.
    CHECK(land.art.bits_per_pixel == 8);
    CHECK(land.art.pixel(0, 0) == 2);
    CHECK(land.art.pixel(1, 0) == 0);
    CHECK(land.art.pixel(2, 1) == 2);
    REQUIRE(land.collision.has_value());
    const auto& collision = land.collision.value();
    CHECK(collision.pixel(0, 0) == 1);
    CHECK(collision.pixel(1, 0) == 0);
    CHECK(collision.pixel(1, 1) == 1);
    REQUIRE(land.mask.has_value());
    const auto& mask = land.mask.value();
    CHECK(mask.pixel(0, 0) == 1);
    CHECK(mask.pixel(0, 1) == 0);
    CHECK(land.theme_directory == "Data\\Level\\Snow");
    CHECK(land.water_directory == "Data\\water\\blue");
}

TEST_CASE("a mask that is not 1-bit is kept as none", "[land]") {
    PaletteRegistry registry(1, 254);
    const Land land = read(land_file(picture(8, 3, 2, {0, 0, 0, 0, 0, 0})).take(), registry);
    CHECK(land.collision.has_value());
    CHECK_FALSE(land.mask.has_value());
}

TEST_CASE("a file ending before a directory's length gives empty directories", "[land]") {
    PaletteRegistry registry(1, 254);
    Bytes file = land_file().take();
    file.resize(file.size() - 32);
    const Land land = read(file, registry);
    CHECK(land.theme_directory.empty());
    CHECK(land.water_directory.empty());
    // A theme of 15 bytes and no water length.
    file.resize(file.size() + 16);
    file[file.size() - 16] = 15;
    PaletteRegistry other(1, 254);
    const auto theme_only = wh::assets::read_land(file, other);
    REQUIRE(theme_only.has_value());
    CHECK(theme_only->theme_directory.size() == 15);
    CHECK(theme_only->water_directory.empty());
}

TEST_CASE("every malformed land.dat fails with its reason", "[land]") {
    check_error({}, LandError::TRUNCATED_HEADER);
    // Seven words: no spawn count.
    check_error(BytesBuilder().zeros(28).take(), LandError::TRUNCATED_HEADER);
    check_error(land_header(1).take(), LandError::TRUNCATED_HEADER);
    check_error(land_header(1).u32(5).take(), LandError::TRUNCATED_HEADER);
    check_error(land_header(302).take(), LandError::TOO_MANY_SPAWN_POINTS);
    check_error(land_header(0).take(), LandError::ART_UNREADABLE, ImageError::TRUNCATED_HEADER);
    check_error(land_header(0).bytes(picture(9, 1, 1, {0})).take(), LandError::ART_UNREADABLE,
                ImageError::UNSUPPORTED_BIT_DEPTH);
    check_error(land_header(0).bytes(picture(8, 1, 1, {0})).take(), LandError::COLLISION_UNREADABLE,
                ImageError::TRUNCATED_HEADER);
    check_error(land_header(0).bytes(picture(8, 1, 1, {0})).bytes(picture(1, 1, 1, {0})).u32(0).take(),
                LandError::MASK_UNREADABLE, ImageError::BAD_MAGIC);
    Bytes short_water = land_file().take();
    short_water.resize(short_water.size() - 3);
    check_error(short_water, LandError::TRUNCATED_DIRECTORY);
    // The theme's 15 bytes cut to 10.
    Bytes short_theme = land_file().take();
    short_theme.resize(short_theme.size() - 16 - 5);
    check_error(short_theme, LandError::TRUNCATED_DIRECTORY);
}

TEST_CASE("land.dat's pictures may pass max_image_bytes up to max_land_image_bytes", "[land]") {
    // 4100 x 4100 at 8 bits is past 16 MB; its missing rows read as 0, and
    // the reading goes on to the collision mask.
    check_error(land_header(0).bytes(picture(8, 4100, 4100, {})).take(), LandError::COLLISION_UNREADABLE,
                ImageError::TRUNCATED_HEADER);
    check_error(land_header(0).bytes(picture(8, 0xFFFF, 0xFFFF, {})).take(), LandError::ART_UNREADABLE,
                ImageError::TOO_LARGE);
}

TEST_CASE("301 spawn points fit", "[land]") {
    BytesBuilder file = land_header(301);
    file.zeros(std::size_t{301} * 8);
    check_error(file.get(), LandError::ART_UNREADABLE, ImageError::TRUNCATED_HEADER);
}
