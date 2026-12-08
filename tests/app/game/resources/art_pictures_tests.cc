// SPDX-License-Identifier: GPL-3.0-or-later
#include <resources/art_pictures.hh>

#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/renderer/art/hud_art.hh>
#include <wh/renderer/art/match_art.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/raster/image_view.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace {

using wh::assets::Image;
using wh::assets::PaletteRegistry;
using wh::game::art_picture;
using wh::game::art_picture_id;
using wh::game::ArtPicture;
using wh::renderer::ImageId;
using wh::renderer::ImageView;
using wh::renderer::MatchArt;

constexpr std::uint16_t WIDTH = 3;
constexpr std::uint16_t HEIGHT = 2;
constexpr std::size_t STRIDE = 4;
// The bytes WA keeps after a picture's rows.
constexpr std::size_t SLACK = 5;

// A picture whose every pixel is `colour`.
Image picture(std::uint8_t colour) {
    Image image;
    image.bits_per_pixel = 8;
    image.width = WIDTH;
    image.height = HEIGHT;
    image.stride = STRIDE;
    image.pixels.assign((STRIDE * HEIGHT) + SLACK, colour);
    return image;
}

// An art with no picture yet.
MatchArt empty_art() {
    return {.banks = {
                .sprites = PaletteRegistry(1, 2), .water = PaletteRegistry(3, 4), .landscape = PaletteRegistry(5, 6)}};
}

// The colour of the picture with number `image`, none for no picture.
std::optional<std::uint8_t> colour_of(const MatchArt& art, ImageId image) {
    const std::optional<ImageView> found = art_picture(art, image);
    return found ? found->at(0, 0) : std::nullopt;
}

}  // namespace

TEST_CASE("the art's pictures are found by their numbers", "[game]") {
    MatchArt art = empty_art();
    art.sky.picture = picture(1);
    art.flags.at(0) = picture(2);
    art.flags.at(5) = picture(3);
    art.graves.at(1) = {.standing = picture(4), .drowned = picture(5)};
    art.panel.stop_sign = picture(6);
    art.panel.short_girders.at(0) = picture(7);
    art.panel.short_girders.at(8) = picture(8);
    art.panel.long_girders.at(0) = picture(9);
    art.panel.long_girders.at(8) = picture(10);

    CHECK(colour_of(art, art_picture_id(ArtPicture::SKY)) == 1);
    CHECK(colour_of(art, art_picture_id(ArtPicture::FIRST_FLAG)) == 2);
    CHECK(colour_of(art, art_picture_id(ArtPicture::FIRST_FLAG, 5)) == 3);
    CHECK(colour_of(art, art_picture_id(ArtPicture::FIRST_GRAVE, 2)) == 4);
    CHECK(colour_of(art, art_picture_id(ArtPicture::FIRST_GRAVE, 3)) == 5);
    CHECK(colour_of(art, art_picture_id(ArtPicture::FIRST_TARGET)) == 6);
    CHECK(colour_of(art, art_picture_id(ArtPicture::FIRST_TARGET, 1)) == 7);
    CHECK(colour_of(art, art_picture_id(ArtPicture::FIRST_TARGET, 9)) == 8);
    CHECK(colour_of(art, art_picture_id(ArtPicture::FIRST_TARGET, 10)) == 9);
    CHECK(colour_of(art, art_picture_id(ArtPicture::FIRST_TARGET, 18)) == 10);
}

TEST_CASE("a picture the art lacks, or a number that isn't the art's, is no picture", "[game]") {
    const MatchArt art = empty_art();
    CHECK_FALSE(art_picture(art, art_picture_id(ArtPicture::SKY)));
    CHECK_FALSE(art_picture(art, art_picture_id(ArtPicture::FIRST_FLAG, 1)));
    CHECK_FALSE(art_picture(art, art_picture_id(ArtPicture::FIRST_GRAVE)));
    CHECK_FALSE(art_picture(art, art_picture_id(ArtPicture::FIRST_TARGET)));
    CHECK_FALSE(art_picture(art, art_picture_id(ArtPicture::FIRST_TARGET, 4)));

    // The wind bar and the weapon panel are the match's own, a text picture counts from 1, and
    // nothing comes after the targets.
    CHECK_FALSE(art_picture(art, art_picture_id(ArtPicture::WIND_BAR)));
    CHECK_FALSE(art_picture(art, art_picture_id(ArtPicture::WEAPON_PANEL)));
    CHECK_FALSE(art_picture(art, ImageId{1}));
    CHECK_FALSE(art_picture(art, art_picture_id(ArtPicture::END)));
}
