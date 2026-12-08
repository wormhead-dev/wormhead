// SPDX-License-Identifier: GPL-3.0-or-later
// wh::math::RandGenerator: the game's srand and rand, the numbers the game
// draws outside a match's own generators.
#include <wh/math/rand_generator.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using wh::math::RandGenerator;

TEST_CASE("srand(1), the default seed, draws the well-known sequence", "[rand generator]") {
    RandGenerator random;
    CHECK(random.next() == 41);
    CHECK(random.next() == 18467);
    CHECK(random.next() == 6334);
    CHECK(random.next() == 26500);
    CHECK(random.next() == 19169);
    CHECK(RandGenerator(1) == RandGenerator());
}

TEST_CASE("srand(0) draws its own sequence", "[rand_generator]") {
    RandGenerator random(0);
    CHECK(random.next() == 38);
    CHECK(random.next() == 7719);
    CHECK(random.next() == 21238);
}

TEST_CASE("the state wraps modulo 2^32 and a draw is its bits 16..30", "[rand_generator]") {
    RandGenerator random(0xFFFFFFFFu);
    // 214013 * (2^32 - 1) + 2531011 is 2531011 - 214013 modulo 2^32.
    CHECK(random.next() == static_cast<std::int32_t>((2531011u - 214013u) >> 16));
    CHECK(random.state() == 2531011u - 214013u);

    // Bit 31 of the state never reaches the draw.
    RandGenerator high(0x80000000u);
    const std::int32_t draw = high.next();
    // 214013 is odd, so 0x80000000 * 214013 is 0x80000000 modulo 2^32.
    CHECK(high.state() == 0x80000000u + 2531011u);
    CHECK(draw == static_cast<std::int32_t>((high.state() >> 16) & 0x7FFFu));
}

TEST_CASE("a draw is never above 0x7FFF", "[rand_generator]") {
    RandGenerator random(0xDEADBEEFu);
    bool high_bit_seen = false;

    for (int draw = 0; draw < 100000; ++draw) {
        const std::int32_t value = random.next();
        high_bit_seen = high_bit_seen || (random.state() & 0x80000000u) != 0;
        REQUIRE(value >= 0);
        REQUIRE(value <= 0x7FFF);
    }

    CHECK(high_bit_seen);
}

TEST_CASE("generators are values: equal states draw alike", "[rand_generator]") {
    RandGenerator random(12345);
    random.next();
    RandGenerator copy = random;
    CHECK(copy == random);
    CHECK(copy.next() == random.next());
    random.next();
    CHECK_FALSE(copy == random);
}
