// SPDX-License-Identifier: GPL-3.0-or-later
// wh::ids::Sound: an effect or a team's line, compared as values.
#include <wh/ids/sound.hh>

#include <catch2/catch_test_macros.hpp>

#include <variant>

using wh::ids::EffectSample;
using wh::ids::Sound;
using wh::ids::SpeechCategory;
using wh::ids::SpeechLine;

TEST_CASE("a sound is an effect or a team's line", "[sound]") {
    const Sound effect = EffectSample::SPLASH;
    const Sound line = SpeechLine{.team = 2, .line = SpeechCategory::BYE_BYE};
    CHECK(std::holds_alternative<EffectSample>(effect));
    CHECK(std::get<SpeechLine>(line).team == 2);
    CHECK(line == Sound{SpeechLine{.team = 2, .line = SpeechCategory::BYE_BYE}});
    CHECK(line != Sound{SpeechLine{.team = 3, .line = SpeechCategory::BYE_BYE}});
    CHECK(effect != line);
}
