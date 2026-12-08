// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::sound_tables: the generated effect, speech and front-end
// tables, paths, and the country defaults.
#include <wh/assets/sound/sound_tables.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <set>
#include <utility>

using wh::assets::EffectSample;
using wh::assets::SpeechCategory;

TEST_CASE("the effect table numbers 126 effects once each, in WA.exe's load order", "[sound_tables]") {
    const auto effects = wh::assets::effect_files();
    REQUIRE(effects.size() == 126);
    std::set<std::uint16_t> ids;

    for (const auto& effect : effects) {
        ids.insert(std::to_underlying(effect.id));
    }

    CHECK(ids.size() == 126);
    CHECK(*ids.begin() == 1);
    CHECK(*ids.rbegin() == 126);
    CHECK(effects[0].id == EffectSample::LOADING_TICK);
    CHECK(effects[1].name == "Morse");
    CHECK(std::to_underlying(EffectSample::COUGH1) == 14);
    CHECK(wh::assets::effect_path(EffectSample::COUGH1) == "data\\wav\\Effects\\Cough1.wav");
    CHECK_FALSE(wh::assets::effect_path(static_cast<EffectSample>(400)).has_value());
}

TEST_CASE("the speech table holds 54 categories with adjacent alternatives", "[sound_tables]") {
    const auto speech = wh::assets::speech_files();
    REQUIRE(speech.size() == 61);
    std::set<std::uint8_t> categories;

    for (const auto& file : speech) {
        categories.insert(std::to_underlying(file.category));
    }

    CHECK(categories.size() == 54);
    CHECK_FALSE(categories.contains(21));
    CHECK_FALSE(categories.contains(54));
    const auto oh_dear = std::ranges::find(speech, SpeechCategory::OH_DEAR, &wh::assets::SpeechFile::category);
    REQUIRE(oh_dear != speech.end());
    CHECK(oh_dear[0].name == "OhDear");
    CHECK(oh_dear[1].name == "Oh Dear");
    CHECK(oh_dear[2].name == "OhDeer");
    CHECK(oh_dear[3].category == SpeechCategory::OI_NUTTER);
    CHECK(std::to_underlying(SpeechCategory::YOULL_REGRET_THAT) == 56);
}

TEST_CASE("the front end loads 28 samples, the menu loop only in the foreground", "[sound_tables]") {
    const auto samples = wh::assets::frontend_sample_files();
    REQUIRE(samples.size() == 28);
    CHECK(samples[0].path == "fesfx\\borderoff.wav");
    const auto loop = std::ranges::find(samples, "fesfx\\menu-loop.wav", &wh::assets::FrontendSampleFile::path);
    REQUIRE(loop != samples.end());
    CHECK(loop->focus == -1);
}

TEST_CASE("a country picks the default speech bank and fanfare", "[sound_tables]") {
    CHECK(wh::assets::default_speech_bank(2) == "Hispanic");
    CHECK(wh::assets::default_speech_bank(49) == "American");
    CHECK(wh::assets::default_speech_bank(12) == "Danish-Pyrus");
    CHECK(wh::assets::default_speech_bank(7) == "English");
    CHECK(wh::assets::default_speech_bank(1) == "English");
    CHECK(wh::assets::default_speech_bank(50) == "English");
    CHECK(wh::assets::default_fanfare(1) == "UK");
    CHECK(wh::assets::default_fanfare(23) == "Psycho Laugh");
    CHECK(wh::assets::default_fanfare(49) == "USA");
    CHECK(wh::assets::default_fanfare(9) == "Simple");
    CHECK(wh::assets::default_fanfare(0) == "Simple");
    CHECK(wh::assets::default_fanfare(50) == "Simple");
}

TEST_CASE("the match plays tracks 1 to 13", "[sound_tables]") {
    CHECK(wh::assets::match_track_file(1) == "ingame-01-generic.wav");
    CHECK(wh::assets::match_track_file(13) == "suddendeath1-loop.wav");
    CHECK_FALSE(wh::assets::match_track_file(0).has_value());
    CHECK_FALSE(wh::assets::match_track_file(14).has_value());
}
