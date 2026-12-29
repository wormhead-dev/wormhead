// SPDX-License-Identifier: GPL-3.0-or-later
// The words a frame's lights are sent to the shaders in, which need no GPU
// to check: the tile lists, the records and the limits they are held to.
#include <colour/light_words.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/renderer/gpu/lighting.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using wh::assets::Rgb;
using wh::gpu::lighting_most;
using wh::gpu::lighting_rig;
using wh::gpu::LightWords;
using wh::gpu::pack_lights;
using wh::renderer::gpu::Light;
using wh::renderer::gpu::Lighting;

namespace {

// A picture of two tiles by two, 64 pixels a tile, whose headers take four
// words a tile.
constexpr std::int32_t WIDTH = 100;
constexpr std::int32_t HEIGHT = 70;
constexpr std::size_t HEADER_WORDS = 16;
constexpr std::size_t WORDS_A_LIGHT = 4;
constexpr std::uint32_t BYTES_A_WORD = 4;
constexpr std::uint32_t STRENGTH_SHIFT = 16;
constexpr std::uint32_t WHOLE = 256;
constexpr Rgb WHITE{.red = 255, .green = 255, .blue = 255};
constexpr std::uint32_t WHITE_WORD = 0xFFFFFF;

using Row = std::array<std::uint32_t, 4>;

// The words of `rows`: a tile's header, four entries of the lists or a record
// each.
std::vector<std::uint32_t> words_of(std::initializer_list<Row> rows) {
    std::vector<std::uint32_t> words;
    for (const Row& row : rows) {
        words.insert(words.end(), row.begin(), row.end());
    }

    return words;
}

}  // namespace

TEST_CASE("a frame without lights, or a picture without pixels, packs no light words", "[gpu]") {
    std::vector<std::uint32_t> words{1, 2, 3};
    const LightWords none = pack_lights({}, WIDTH, HEIGHT, words);
    CHECK(none.count == 0);
    CHECK_FALSE(none.emits);
    CHECK(words.empty());

    const std::vector<Light> lights{Light{.x = 10, .y = 10, .radius = 5, .colour = WHITE, .strength = WHOLE}};
    words = {1, 2, 3};
    CHECK(pack_lights(lights, 0, HEIGHT, words).count == 0);
    CHECK(words.empty());
    words = {1, 2, 3};
    CHECK(pack_lights(lights, WIDTH, 0, words).count == 0);
    CHECK(words.empty());
}

TEST_CASE("a light is listed in the tile it reaches, and its record follows the lists", "[gpu]") {
    const std::vector<Light> lights{
        Light{.x = 10, .y = 20, .radius = 5, .colour = Rgb{.red = 1, .green = 2, .blue = 3}, .strength = 128}};
    std::vector<std::uint32_t> words;

    const LightWords packed = pack_lights(lights, WIDTH, HEIGHT, words);

    // Each tile's header gives where its list starts and how many lights it
    // holds. The lists are filled up to a whole record, and the records
    // follow.
    const std::vector<std::uint32_t> expected = words_of({
        {0, 1, 0, 0},                                          // the first tile: one light, from entry 0
        {1, 0, 0, 0},                                          // the tile right of it: none
        {1, 0, 0, 0},                                          // the tile under it: none
        {1, 0, 0, 0},                                          // the last tile: none
        {0, 0, 0, 0},                                          // the lists: light 0, then filler
        {10, 20, 5U | (128U << STRENGTH_SHIFT), 0x030201},     // centre, radius under strength, red lowest
    });
    CHECK(words == expected);
    CHECK(packed.count == 1);
    CHECK(packed.records_offset == (HEADER_WORDS + 4) * BYTES_A_WORD);
    CHECK(packed.emits);
    CHECK(packed.left == 5);
    CHECK(packed.top == 15);
    CHECK(packed.right == 15);
    CHECK(packed.bottom == 25);
}

TEST_CASE("a light is listed in every tile its radius reaches, in the frame's order", "[gpu]") {
    // The first reaches over the corner where the four tiles meet, the second
    // only the first tile.
    const std::vector<Light> lights{Light{.x = 64, .y = 64, .radius = 10, .colour = WHITE, .strength = WHOLE},
                                    Light{.x = 10, .y = 10, .radius = 4, .colour = WHITE, .strength = WHOLE}};
    std::vector<std::uint32_t> words;

    const LightWords packed = pack_lights(lights, WIDTH, HEIGHT, words);

    const std::vector<std::uint32_t> expected = words_of({
        {0, 2, 0, 0},                                            // the first tile: both, from entry 0
        {2, 1, 0, 0},                                            // the tile right of it: the first light
        {3, 1, 0, 0},                                            // the tile under it: the first light
        {4, 1, 0, 0},                                            // the last tile: the first light
        {0, 1, 0, 0},                                            // the lists: lights 0 and 1, then 0, 0
        {0, 0, 0, 0},                                            // and 0, then filler
        {64, 64, 10U | (WHOLE << STRENGTH_SHIFT), WHITE_WORD},   // the first light's record
        {10, 10, 4U | (WHOLE << STRENGTH_SHIFT), WHITE_WORD},    // the second's
    });
    CHECK(words == expected);
    CHECK(packed.count == 2);
    CHECK(packed.records_offset == (HEADER_WORDS + 8) * BYTES_A_WORD);
    CHECK(packed.emits);
    CHECK(packed.left == 6);
    CHECK(packed.top == 6);
    CHECK(packed.right == 74);
    CHECK(packed.bottom == 74);
}

TEST_CASE("a light's centre, radius and strength are held to the lighting's limits", "[gpu]") {
    const std::vector<Light> lights{
        Light{.x = 100000, .y = -100000, .radius = 5000, .colour = WHITE, .strength = 1000}};
    std::vector<std::uint32_t> words;

    const LightWords packed = pack_lights(lights, WIDTH, HEIGHT, words);

    REQUIRE(words.size() == HEADER_WORDS + WORDS_A_LIGHT);
    CHECK(words.at(HEADER_WORDS) == static_cast<std::uint32_t>(wh::renderer::gpu::LIGHT_CENTRE_BOUND));
    CHECK(words.at(HEADER_WORDS + 1) == static_cast<std::uint32_t>(-wh::renderer::gpu::LIGHT_CENTRE_BOUND));
    CHECK(words.at(HEADER_WORDS + 2) ==
          (static_cast<std::uint32_t>(wh::renderer::gpu::MOST_LIGHT_RADIUS) | (WHOLE << STRENGTH_SHIFT)));
    // So far off the picture, it is in no tile's list and lights nothing.
    for (std::size_t tile = 0; tile < HEADER_WORDS / 4; ++tile) {
        CHECK(words.at((tile * 4) + 1) == 0);
    }

    CHECK(packed.count == 1);
    CHECK_FALSE(packed.emits);
}

TEST_CASE("only a light that can light a pixel counts towards the lit bounds", "[gpu]") {
    const Light black{
        .x = 50, .y = 50, .radius = 30, .colour = Rgb{.red = 0, .green = 0, .blue = 0}, .strength = WHOLE};
    const Light weak{.x = 50, .y = 50, .radius = 30, .colour = WHITE, .strength = 0};
    const Light no_radius{.x = 50, .y = 50, .radius = 0, .colour = WHITE, .strength = WHOLE};
    const Light away{.x = -40, .y = 50, .radius = 30, .colour = WHITE, .strength = WHOLE};
    const Light lit{.x = 90, .y = 60, .radius = 3, .colour = WHITE, .strength = 1};
    std::vector<std::uint32_t> words;

    const std::vector<Light> dark{black, weak, no_radius, away};
    const LightWords none = pack_lights(dark, WIDTH, HEIGHT, words);
    CHECK(none.count == 4);
    CHECK_FALSE(none.emits);

    const std::vector<Light> one{black, weak, no_radius, away, lit};
    const LightWords packed = pack_lights(one, WIDTH, HEIGHT, words);
    CHECK(packed.count == 5);
    CHECK(packed.emits);
    CHECK(packed.left == 87);
    CHECK(packed.top == 57);
    CHECK(packed.right == 93);
    CHECK(packed.bottom == 63);
}

TEST_CASE("the lights past the most a frame shows are left out", "[gpu]") {
    // Lights without a radius are in no tile's list, so the words are the
    // headers and the records.
    const std::vector<Light> lights(wh::renderer::gpu::MOST_LIGHTS + 3,
                                    Light{.x = 1, .y = 1, .radius = 0, .colour = WHITE, .strength = WHOLE});
    std::vector<std::uint32_t> words;

    const LightWords packed = pack_lights(lights, WIDTH, HEIGHT, words);

    CHECK(packed.count == wh::renderer::gpu::MOST_LIGHTS);
    CHECK(words.size() == HEADER_WORDS + (wh::renderer::gpu::MOST_LIGHTS * WORDS_A_LIGHT));
}

TEST_CASE("a lighting's ambient light, background share and ceiling are held to their ranges", "[gpu]") {
    const Lighting wild{.ambient = {0, 200, 999}, .back_share = 300, .most = 100};
    const std::array<std::uint32_t, 4> rig = lighting_rig(wild);
    CHECK(rig.at(0) == wh::renderer::gpu::LEAST_AMBIENT);
    CHECK(rig.at(1) == 200);
    CHECK(rig.at(2) == WHOLE);
    CHECK(rig.at(3) == WHOLE);
    CHECK(lighting_most(wild) == WHOLE);

    const Lighting bright{.ambient = {208, 208, 224}, .back_share = 96, .most = 5000};
    CHECK(lighting_rig(bright).at(3) == 96);
    CHECK(lighting_most(bright) == wh::gpu::MOST_LIGHT);

    const Lighting plain{.ambient = {208, 208, 224}, .back_share = 96, .most = 300};
    CHECK(lighting_most(plain) == 300);
}
