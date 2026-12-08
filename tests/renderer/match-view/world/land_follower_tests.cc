// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::LandFollower: the land's art kept up with a match
// for the checksum of logic versions before 33.
#include <wh/renderer/match_view/world/land_follower.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

using wh::math::Fixed;
using wh::renderer::match_view::LandFollower;

namespace {

constexpr std::uint16_t SIDE = 32;
constexpr std::uint8_t GROUND = 3;

wh::assets::Image eight_bit(std::uint16_t width, std::uint16_t height, std::uint8_t colour) {
    wh::assets::Image made;
    made.bits_per_pixel = 8;
    made.width = width;
    made.height = height;
    made.stride = width;
    made.pixels.assign((static_cast<std::size_t>(width) * height) + wh::assets::IMAGE_SLACK, colour);
    return made;
}

wh::assets::Image one_bit(std::uint16_t width, std::uint16_t height, std::uint8_t fill) {
    wh::assets::Image made;
    made.bits_per_pixel = 1;
    made.width = width;
    made.height = height;
    made.stride = 4;
    made.pixels.assign((made.stride * height) + wh::assets::IMAGE_SLACK, fill);
    return made;
}

// Land in the bottom half only.
wh::renderer::LandArt land() {
    wh::renderer::LandArt art;
    art.land.art = eight_bit(SIDE, SIDE, 0);
    art.land.collision = one_bit(SIDE, SIDE, 0);
    art.land.mask = one_bit(SIDE, SIDE, 0);

    for (std::uint16_t y = SIDE / 2; y < SIDE; ++y) {
        for (std::uint16_t x = 0; x < SIDE; ++x) {
            art.land.art.pixels[(static_cast<std::size_t>(y) * SIDE) + x] = GROUND;
        }
    }

    art.tile = eight_bit(256, 256, 5);
    art.fill_index = 7;
    return art;
}

// The hash as the game folds it, row by row.
std::uint32_t folded(std::span<const std::uint8_t> pixels, std::int32_t width, std::int32_t height,
                     std::int32_t stride) {
    std::uint32_t sum = 0;

    for (std::int32_t y = 0; y < height; ++y) {
        std::uint32_t fold = 0;

        for (std::int32_t x = 0; x < width; ++x) {
            fold =
                pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(stride)) + static_cast<std::size_t>(x)] +
                std::rotl(fold, 3);
        }

        sum += fold;
    }

    return sum;
}

}  // namespace

TEST_CASE("the art's checksum folds each row's pixels and sums the rows", "[land-follower]") {
    // Two rows of three pixels, a stride of four: the fourth byte is padding.
    const std::array<std::uint8_t, 8> pixels{1, 2, 3, 0xEE, 4, 5, 6, 0xEE};
    const wh::renderer::ImageView art{.width = 3, .height = 2, .stride = 4, .pixels = pixels};
    const std::uint32_t first = 3 + std::rotl(2 + std::rotl(1u, 3), 3);
    const std::uint32_t second = 6 + std::rotl(5 + std::rotl(4u, 3), 3);
    CHECK(wh::renderer::match_view::art_checksum(art) == first + second);
    CHECK(wh::renderer::match_view::art_checksum({.width = 3, .height = 0, .stride = 4, .pixels = pixels}) == 0);
    CHECK(wh::renderer::match_view::art_checksum({.width = 0, .height = 2, .stride = 4, .pixels = pixels}) == 0);
}

TEST_CASE("only logic versions before 33 hash the art", "[land-follower]") {
    CHECK(wh::renderer::match_view::checksum_hashes_art(0));
    CHECK(wh::renderer::match_view::checksum_hashes_art(32));
    CHECK_FALSE(wh::renderer::match_view::checksum_hashes_art(33));
}

TEST_CASE("the follower hashes the art as the match edits it", "[land-follower]") {
    const auto match = std::make_unique<wh::sim::MatchState>();
    match->settings.logic_version = 0;
    match->landscape.clip_right = SIDE;
    match->landscape.clip_bottom = SIDE;
    match->data.frame.water_level = SIDE;
    const wh::renderer::LandArt art = land();
    wh::renderer::PanelArt panel;
    panel.short_girders.at(0) = eight_bit(4, 2, 9);
    const LandFollower::AimArrows arrows{};
    LandFollower follower(art, panel, arrows, *match);
    const std::uint32_t start = follower.checksum();
    CHECK(start == folded(art.land.art.pixels, SIDE, SIDE, SIDE));

    // A girder lands its picture.
    follower.on_event(wh::sim::LandImaged{.kind = wh::sim::LandImageKind::GIRDER, .index = 1, .x = 8, .y = 4});
    std::vector<std::uint8_t> girdered(art.land.art.pixels);

    for (std::size_t y = 3; y < 5; ++y) {
        for (std::size_t x = 6; x < 10; ++x) {
            girdered[(y * SIDE) + x] = 9;
        }
    }

    const std::uint32_t with_girder = follower.checksum();
    CHECK(with_girder == folded(girdered, SIDE, SIDE, SIDE));
    // A handle or sector past the art, and a missing picture, land nothing.
    follower.on_event(wh::sim::LandImaged{.kind = wh::sim::LandImageKind::GIRDER, .index = -1, .x = 8, .y = 20});
    follower.on_event(wh::sim::LandImaged{.kind = wh::sim::LandImageKind::GIRDER, .index = 99, .x = 8, .y = 20});
    follower.on_event(wh::sim::LandImaged{.kind = wh::sim::LandImageKind::ARROW, .index = 99, .x = 8, .y = 20});
    follower.on_event(wh::sim::LandImaged{.kind = wh::sim::LandImageKind::ARROW, .index = 0, .x = 8, .y = 20});
    CHECK(follower.checksum() == with_girder);
    CHECK(follower.refused_lands() == 0);

    // A crater carves the land.
    follower.on_event(
        wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(16), .y = Fixed::from_int(20)}, .crater_radius = 6});
    const std::uint32_t cratered = follower.checksum();
    CHECK(cratered != with_girder);

    // The water's rise clears the rows it covers once the step is over.
    match->data.frame.water_level = SIDE - 2;
    follower.after_step(*match);
    CHECK(follower.checksum() != cratered);
}

TEST_CASE("the follower lands the stop sign and the long girders, and counts the pictures it cannot land",
          "[land-follower]") {
    const auto match = std::make_unique<wh::sim::MatchState>();
    match->settings.logic_version = 0;
    match->landscape.clip_right = SIDE;
    match->landscape.clip_bottom = SIDE;
    match->data.frame.water_level = SIDE;
    const wh::renderer::LandArt art = land();
    wh::renderer::PanelArt panel;
    panel.stop_sign = eight_bit(2, 2, 5);
    panel.long_girders.at(0) = eight_bit(6, 2, 7);
    // Rows longer than its stride: its last row runs past its pixels.
    wh::assets::Image short_rows = eight_bit(4, 2, 8);
    short_rows.width = 8;
    panel.short_girders.at(0) = short_rows;
    const LandFollower::AimArrows arrows{};
    LandFollower follower(art, panel, arrows, *match);
    const std::uint32_t start = follower.checksum();
    // Handle 0 is the stop sign.
    follower.on_event(wh::sim::LandImaged{.kind = wh::sim::LandImageKind::GIRDER, .index = 0, .x = 4, .y = 4});
    const std::uint32_t with_sign = follower.checksum();
    CHECK(with_sign != start);
    // The long girders follow the short ones.
    follower.on_event(wh::sim::LandImaged{.kind = wh::sim::LandImageKind::GIRDER,
                                          .index = 1 + static_cast<std::int32_t>(wh::renderer::GIRDER_COUNT),
                                          .x = 16,
                                          .y = 4});
    const std::uint32_t with_long = follower.checksum();
    CHECK(with_long != with_sign);
    CHECK(follower.refused_lands() == 0);
    // A picture that would read past its pixels is counted.
    follower.on_event(wh::sim::LandImaged{.kind = wh::sim::LandImageKind::GIRDER, .index = 1, .x = 24, .y = 4});
    CHECK(follower.refused_lands() == 1);
}
