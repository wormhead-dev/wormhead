// SPDX-License-Identifier: GPL-3.0-or-later
// The words a frame's particles are sent to the shaders in, which need no
// GPU to check: the tile lists, the records and the limits they are held to.
#include <colour/particle_words.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/renderer/gpu/particles.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using wh::assets::Rgb;
using wh::gpu::pack_particles;
using wh::gpu::ParticleWords;
using wh::renderer::gpu::Blend;
using wh::renderer::gpu::Particle;

namespace {

// A picture of three tiles by two, 16 pixels a tile, whose headers take four
// words a tile.
constexpr std::int32_t WIDTH = 40;
constexpr std::int32_t HEIGHT = 20;
constexpr std::size_t HEADER_WORDS = 24;
constexpr std::size_t WORDS_A_PARTICLE = 4;
constexpr std::uint32_t BYTES_A_WORD = 4;
constexpr std::uint32_t ADDS = 1U << 8U;
constexpr std::uint32_t STRENGTH_SHIFT = 16;
constexpr std::uint32_t WHOLE = 256;
// A particle's centre is in 16ths of a pixel.
constexpr std::int32_t SIXTEENTHS = 16;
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

TEST_CASE("a frame without particles, or a picture without pixels, packs no particle words", "[gpu]") {
    std::vector<std::uint32_t> words{1, 2, 3};
    CHECK(pack_particles({}, WIDTH, HEIGHT, words).count == 0);
    CHECK(words.empty());

    const std::vector<Particle> particles{
        Particle{.x = 8, .y = 8, .radius = 1, .colour = WHITE, .strength = WHOLE, .blend = Blend::MIX}};
    words = {1, 2, 3};
    CHECK(pack_particles(particles, 0, HEIGHT, words).count == 0);
    CHECK(words.empty());
    words = {1, 2, 3};
    CHECK(pack_particles(particles, WIDTH, 0, words).count == 0);
    CHECK(words.empty());
}

TEST_CASE("a particle is listed in the tile it reaches, and its record follows the lists", "[gpu]") {
    const std::vector<Particle> particles{Particle{.x = 8 * SIXTEENTHS,
                                                   .y = 8 * SIXTEENTHS,
                                                   .radius = 1,
                                                   .colour = Rgb{.red = 4, .green = 5, .blue = 6},
                                                   .strength = 128,
                                                   .blend = Blend::ADD}};
    std::vector<std::uint32_t> words;

    const ParticleWords packed = pack_particles(particles, WIDTH, HEIGHT, words);

    // Each tile's header gives where its list starts and how many particles
    // it holds. The lists are filled up to a whole record, and the records
    // follow.
    const std::vector<std::uint32_t> expected = words_of({
        {0, 1, 0, 0},  // the first tile: one particle, from entry 0
        {1, 0, 0, 0},  // the five other tiles: none
        {1, 0, 0, 0},
        {1, 0, 0, 0},
        {1, 0, 0, 0},
        {1, 0, 0, 0},
        {0, 0, 0, 0},  // the lists: particle 0, then filler
        {128, 128, 1U | ADDS | (128U << STRENGTH_SHIFT), 0x060504},  // centre, radius, blend, strength, red lowest
    });
    CHECK(words == expected);
    CHECK(packed.count == 1);
    CHECK(packed.records_offset == (HEADER_WORDS + 4) * BYTES_A_WORD);
}

TEST_CASE("a particle is listed in every tile its radius reaches, in the frame's order", "[gpu]") {
    // The first lies on the line between the first two tiles of the top row,
    // the second in the last tile of the bottom row.
    const std::vector<Particle> particles{Particle{.x = 16 * SIXTEENTHS,
                                                   .y = 4 * SIXTEENTHS,
                                                   .radius = 2,
                                                   .colour = WHITE,
                                                   .strength = WHOLE,
                                                   .blend = Blend::MIX},
                                          Particle{.x = 16 * SIXTEENTHS,
                                                   .y = 4 * SIXTEENTHS,
                                                   .radius = 1,
                                                   .colour = WHITE,
                                                   .strength = WHOLE,
                                                   .blend = Blend::MIX}};
    std::vector<std::uint32_t> words;

    const ParticleWords packed = pack_particles(particles, WIDTH, HEIGHT, words);

    REQUIRE(packed.count == 2);
    // Both are in the first two tiles' lists, the frame's first one first.
    CHECK(words.at(0) == 0);
    CHECK(words.at(1) == 2);
    CHECK(words.at(4) == 2);
    CHECK(words.at(5) == 2);
    CHECK(words.at(9) == 0);
    CHECK(words.at(HEADER_WORDS) == 0);
    CHECK(words.at(HEADER_WORDS + 1) == 1);
    CHECK(words.at(HEADER_WORDS + 2) == 0);
    CHECK(words.at(HEADER_WORDS + 3) == 1);
    CHECK(packed.records_offset == (HEADER_WORDS + 4) * BYTES_A_WORD);
    CHECK(words.size() == HEADER_WORDS + 4 + (2 * WORDS_A_PARTICLE));
}

TEST_CASE("a particle's centre, radius and strength are held to the particles' limits", "[gpu]") {
    const std::vector<Particle> particles{
        Particle{.x = 1 << 24, .y = -(1 << 24), .radius = 100, .colour = WHITE, .strength = 999, .blend = Blend::MIX},
        Particle{.x = 8 * SIXTEENTHS,
                 .y = 8 * SIXTEENTHS,
                 .radius = 0,
                 .colour = WHITE,
                 .strength = WHOLE,
                 .blend = Blend::MIX}};
    std::vector<std::uint32_t> words;

    const ParticleWords packed = pack_particles(particles, WIDTH, HEIGHT, words);

    REQUIRE(packed.count == 2);
    const std::size_t records = packed.records_offset / BYTES_A_WORD;
    CHECK(words.at(records) == static_cast<std::uint32_t>(wh::renderer::gpu::PARTICLE_CENTRE_BOUND));
    CHECK(words.at(records + 1) == static_cast<std::uint32_t>(-wh::renderer::gpu::PARTICLE_CENTRE_BOUND));
    CHECK(words.at(records + 2) ==
          (static_cast<std::uint32_t>(wh::renderer::gpu::MOST_PARTICLE_RADIUS) | (WHOLE << STRENGTH_SHIFT)));
    CHECK(words.at(records + 3) == WHITE_WORD);
    // A particle is never smaller than one pixel.
    CHECK(words.at(records + WORDS_A_PARTICLE + 2) == (1U | (WHOLE << STRENGTH_SHIFT)));
    // The first, far off the picture, is in no tile's list: the first tile
    // lists only the second.
    CHECK(words.at(1) == 1);
    CHECK(words.at(HEADER_WORDS) == 1);
}

TEST_CASE("the particles past the most a frame shows are left out", "[gpu]") {
    const std::vector<Particle> particles(
        wh::renderer::gpu::MOST_PARTICLES + 3,
        Particle{.x = 1 << 24, .y = 1 << 24, .radius = 1, .colour = WHITE, .strength = WHOLE, .blend = Blend::MIX});
    std::vector<std::uint32_t> words;

    const ParticleWords packed = pack_particles(particles, WIDTH, HEIGHT, words);

    CHECK(packed.count == wh::renderer::gpu::MOST_PARTICLES);
    CHECK(words.size() == HEADER_WORDS + (wh::renderer::gpu::MOST_PARTICLES * WORDS_A_PARTICLE));
}
