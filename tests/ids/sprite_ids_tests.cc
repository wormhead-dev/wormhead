// SPDX-License-Identifier: GPL-3.0-or-later
// wh::ids::sprite_ids: the numbers WA.exe 3.8.1 registers its sprites under.
#include <wh/ids/sprite_ids.hh>

#include <catch2/catch_test_macros.hpp>

#include <utility>

using wh::ids::Sprite;

TEST_CASE("a sprite's number is the one its table entry registers it under", "[sprite_ids]") {
    CHECK(std::to_underlying(Sprite::CRSHAIRR) == 2);
    CHECK(std::to_underlying(Sprite::GRAVE1) == 14);
    CHECK(std::to_underlying(Sprite::WROLL) == 148);
    CHECK(std::to_underlying(Sprite::WDROWN) == 640);
}

TEST_CASE("the sprites registered one by one keep their numbers", "[sprite_ids]") {
    CHECK(std::to_underlying(Sprite::CDROM) == 1);
    CHECK(std::to_underlying(Sprite::LAYER) == 620);
    CHECK(std::to_underlying(Sprite::BACK) == 621);
    CHECK(std::to_underlying(Sprite::DEBRIS) == 622);
}

TEST_CASE("a file registered under a second number names it with the number", "[sprite_ids]") {
    CHECK(std::to_underlying(Sprite::GRAVE1_628) == 628);
    CHECK(std::to_underlying(Sprite::MINEON_643) == 643);
}
