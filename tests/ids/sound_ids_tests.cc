// SPDX-License-Identifier: GPL-3.0-or-later
// wh::ids::sound_ids: the numbers WA.exe 3.8.1 gives its sounds.
#include <wh/ids/sound_ids.hh>

#include <catch2/catch_test_macros.hpp>

#include <utility>

using wh::ids::EffectSample;
using wh::ids::SpeechCategory;

TEST_CASE("an effect's number is its slot in the match's effect table", "[sound_ids]") {
    CHECK(std::to_underlying(EffectSample::MORSE) == 1);
    CHECK(std::to_underlying(EffectSample::COUGH1) == 14);
    CHECK(std::to_underlying(EffectSample::WORM_LANDING) == 35);
    CHECK(std::to_underlying(EffectSample::CAMERA_PAN) == 46);
}

TEST_CASE("a speech category's number is the team speech table's, with 21 and 54 unused", "[sound_ids]") {
    CHECK(std::to_underlying(SpeechCategory::AMAZING) == 1);
    CHECK(std::to_underlying(SpeechCategory::HELLO) == 20);
    CHECK(std::to_underlying(SpeechCategory::HURRY) == 22);
    CHECK(std::to_underlying(SpeechCategory::WHAT_THE) == 53);
    CHECK(std::to_underlying(SpeechCategory::YES_SIR) == 55);
    CHECK(std::to_underlying(SpeechCategory::YOULL_REGRET_THAT) == 56);
}
