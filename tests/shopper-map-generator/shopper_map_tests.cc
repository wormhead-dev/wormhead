// SPDX-License-Identifier: GPL-3.0-or-later
// Whole Shopper maps: a seed gives the same map on every machine, and every
// map can be played on.
#include <drawing/mask.hh>
#include <measures/land_regions.hh>
#include <shopper_draw.hh>

#include <wh/shopper_map_generator/land_picture.hh>
#include <wh/shopper_map_generator/shopper_map.hh>

#include <support/png_builder.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <cstdint>

using wh::assets::test::png_crc;
using wh::shopper_map_generator::draw_shopper_map;
using wh::shopper_map_generator::fill_pockets;
using wh::shopper_map_generator::generate_shopper_map;
using wh::shopper_map_generator::LandPicture;
using wh::shopper_map_generator::Mask;
using wh::shopper_map_generator::ShopperMapRequest;
using wh::shopper_map_generator::ShopperStyle;

namespace {

struct KnownMap {
    ShopperStyle style = ShopperStyle::CITY;
    std::uint64_t seed = 0;
    std::uint32_t checksum = 0;
};

}  // namespace

TEST_CASE("a seed always gives the same map", "[shopper_map]") {
    // The land's CRC-32. A change to a style changes them all; seeds players
    // share stop giving the maps they gave.
    const auto known = GENERATE(values<KnownMap>({
        {ShopperStyle::CITY, 1, 0x4AA64B44},      {ShopperStyle::CITY, 2, 0x2EFF3973},
        {ShopperStyle::CITY, 3, 0x2759508A},      {ShopperStyle::CITY, 4, 0x62AC088F},
        {ShopperStyle::CITY, 5, 0x199EBFBD},      {ShopperStyle::CITY, 6, 0xC1B5CD52},
        {ShopperStyle::ROOMS, 1, 0x88D29D5A},     {ShopperStyle::ROOMS, 2, 0x28BBA3F8},
        {ShopperStyle::ROOMS, 3, 0xBB89E1A7},     {ShopperStyle::ROOMS, 4, 0xC3081C56},
        {ShopperStyle::ROOMS, 5, 0x91A9E9EF},     {ShopperStyle::ROOMS, 6, 0x9B7C72C1},
        {ShopperStyle::PLATFORMS, 1, 0xAD287487}, {ShopperStyle::PLATFORMS, 2, 0x9B7AC825},
        {ShopperStyle::PLATFORMS, 3, 0x37EADFF5}, {ShopperStyle::PLATFORMS, 4, 0xBC9D9356},
        {ShopperStyle::PLATFORMS, 5, 0x055E7786}, {ShopperStyle::PLATFORMS, 6, 0xA6742C1D},
        {ShopperStyle::FLY, 1, 0x91E2714F},       {ShopperStyle::FLY, 2, 0xBDC9FBB2},
        {ShopperStyle::FLY, 3, 0x3D5C8C5D},       {ShopperStyle::FLY, 4, 0x6A09D9C2},
        {ShopperStyle::FLY, 5, 0x73BE2473},       {ShopperStyle::FLY, 6, 0xEC76D96B},
    }));
    CAPTURE(static_cast<int>(known.style), known.seed);
    const LandPicture map = generate_shopper_map({.style = known.style, .seed = known.seed}).value();
    REQUIRE(map.pixels.size() == std::size_t{LandPicture::WIDTH} * LandPicture::HEIGHT);
    CHECK(png_crc(map.pixels) == known.checksum);
}

TEST_CASE("the styles draw the maps they drew before", "[shopper_map]") {
    // One attempt each, whether or not the map would be kept. Together these
    // seeds reach every piece the styles have. After a change to a style,
    // look for seeds that do so again.
    const auto known = GENERATE(values<KnownMap>({
        {ShopperStyle::CITY, 13, 0x6D55397B},        {ShopperStyle::CITY, 23, 0xEFD9C591},
        {ShopperStyle::CITY, 44, 0xE1A38B14},        {ShopperStyle::CITY, 79, 0x7B052751},
        {ShopperStyle::CITY, 100, 0x6CD51AE2},       {ShopperStyle::CITY, 138, 0xCCFA56C1},
        {ShopperStyle::CITY, 140, 0xBBC2A883},       {ShopperStyle::CITY, 169, 0xBC4A3A8C},
        {ShopperStyle::CITY, 176, 0x4B4F87F4},       {ShopperStyle::CITY, 198, 0xD8D989A4},
        {ShopperStyle::CITY, 256, 0xEE2007A8},       {ShopperStyle::ROOMS, 100, 0x71508CD1},
        {ShopperStyle::ROOMS, 117, 0xEE8B5D21},      {ShopperStyle::ROOMS, 122, 0xF60445EA},
        {ShopperStyle::ROOMS, 215, 0x2EEA53A7},      {ShopperStyle::ROOMS, 228, 0x2055AFF4},
        {ShopperStyle::ROOMS, 252, 0xE8B525F3},      {ShopperStyle::ROOMS, 351, 0x2EA35240},
        {ShopperStyle::ROOMS, 382, 0x59413396},      {ShopperStyle::ROOMS, 487, 0xCEFB210A},
        {ShopperStyle::ROOMS, 3772, 0x960759D0},     {ShopperStyle::PLATFORMS, 11, 0x294773E3},
        {ShopperStyle::PLATFORMS, 24, 0xEBA91F47},   {ShopperStyle::PLATFORMS, 51, 0xC479C2A9},
        {ShopperStyle::PLATFORMS, 66, 0xFD92533C},   {ShopperStyle::PLATFORMS, 96, 0xB85BEF9A},
        {ShopperStyle::PLATFORMS, 103, 0xFC39C6EC},  {ShopperStyle::PLATFORMS, 116, 0x1B76E91B},
        {ShopperStyle::PLATFORMS, 119, 0xBEAD9CB4},  {ShopperStyle::PLATFORMS, 128, 0x759A6579},
        {ShopperStyle::PLATFORMS, 131, 0x81C64ACA},  {ShopperStyle::PLATFORMS, 153, 0x36ACC5C4},
        {ShopperStyle::PLATFORMS, 161, 0x08D27416},  {ShopperStyle::PLATFORMS, 220, 0xC566EBC3},
        {ShopperStyle::PLATFORMS, 2089, 0xC09C57D7}, {ShopperStyle::FLY, 2, 0x7E70DAE3},
        {ShopperStyle::FLY, 18, 0x290E391C},         {ShopperStyle::FLY, 43, 0x826CFDAA},
        {ShopperStyle::FLY, 80, 0x0CDE5EBA},         {ShopperStyle::FLY, 92, 0xD1CCFC1B},
        {ShopperStyle::FLY, 101, 0xE346E4EA},        {ShopperStyle::FLY, 130, 0xDDF5FF53},
        {ShopperStyle::FLY, 156, 0x5BD840E9},        {ShopperStyle::FLY, 182, 0x85619273},
        {ShopperStyle::FLY, 188, 0xA8410ECD},        {ShopperStyle::FLY, 245, 0xA8C76855},
        {ShopperStyle::FLY, 258, 0xF91DFAAB},        {ShopperStyle::FLY, 263, 0xC785608F},
    }));
    CAPTURE(static_cast<int>(known.style), known.seed);
    CHECK(png_crc(draw_shopper_map(known.style, known.seed).cells()) == known.checksum);
}

TEST_CASE("another try is made for a map that does not play well", "[shopper_map]") {
    // Too few of the crates come down in the lower part of the first one.
    const ShopperMapRequest once{.style = ShopperStyle::PLATFORMS, .seed = 5, .attempts = 1};
    CHECK_FALSE(generate_shopper_map(once));
    CHECK(generate_shopper_map({.style = once.style, .seed = once.seed, .attempts = 2}));
    CHECK_FALSE(generate_shopper_map({.style = once.style, .seed = once.seed, .attempts = 0}));
}

TEST_CASE("a map has no small rooms without a way out", "[shopper_map]") {
    const auto style = GENERATE(ShopperStyle::CITY, ShopperStyle::ROOMS, ShopperStyle::PLATFORMS, ShopperStyle::FLY);
    const Mask land = draw_shopper_map(style, 77);
    CHECK(fill_pockets(land).cells() == land.cells());
}
