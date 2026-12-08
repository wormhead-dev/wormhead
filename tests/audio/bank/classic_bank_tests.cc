// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::ClassicBank: WA.exe's effects and team speech, read as the
// game reads a sample, resolved by effect and by team line.
#include <wh/assets/sound/sound_tables.hh>
#include <wh/audio/bank/classic_bank.hh>

#include <support/wave_files.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using wh::assets::SpeechBankPlace;
using wh::audio::ClassicBank;
using wh::audio::load_sample;
using wh::audio::SampleLoad;
using wh::audio::test::Bytes;
using wh::audio::test::Folder;
using wh::audio::test::samples16;
using wh::audio::test::wave;
using wh::ids::EffectSample;
using wh::ids::SpeechCategory;
using wh::ids::SpeechLine;

namespace {

const SpeechBankPlace ENGLISH{.base = "Data\\user\\speech", .bank = "English"};
const SpeechBankPlace SCOTTISH{.base = "Data\\user\\speech", .bank = "Scottish"};

Bytes tone(std::int16_t value) { return wave({.data = samples16({value, value})}); }

}  // namespace

TEST_CASE("load_sample follows the game's verdicts on a sample file", "[classic_bank]") {
    CHECK(load_sample(std::nullopt).load == SampleLoad::REFUSED);
    CHECK(load_sample(Bytes{1, 2, 3}).load == SampleLoad::REFUSED);
    const auto empty = load_sample(wave({.with_data = false}));
    CHECK(empty.load == SampleLoad::EMPTY);
    CHECK_FALSE(empty.pcm.has_value());
    const auto loaded = load_sample(tone(5));
    REQUIRE(loaded.load == SampleLoad::LOADED);
    REQUIRE(loaded.pcm.has_value());
    CHECK(loaded.pcm.value().samples == std::vector<std::int16_t>{5, 5});
}

TEST_CASE("effects load at their own numbers from data\\wav\\Effects", "[classic_bank]") {
    Folder folder;
    folder.add(R"(data\wav\Effects\Explosion1.wav)", tone(11));
    folder.add(R"(DATA\WAV\EFFECTS\TIMERTICK.WAV)", tone(22));
    const auto bank = ClassicBank::load(folder.source(), {}, ENGLISH);
    REQUIRE(bank.has_value());
    const auto explosion = bank->resolve(EffectSample::EXPLOSION1);
    REQUIRE(explosion == std::to_underlying(EffectSample::EXPLOSION1));
    REQUIRE(bank->pcm(explosion.value()) != nullptr);
    CHECK(bank->pcm(explosion.value())->at(0, 0) == 11);
    CHECK(bank->pcm(std::to_underlying(EffectSample::TIMER_TICK))->at(1, 0) == 22);
    // A missing file resolves (WA.exe plays by number) but holds nothing.
    CHECK(bank->resolve(EffectSample::SPLASH) == std::to_underlying(EffectSample::SPLASH));
    CHECK(bank->pcm(std::to_underlying(EffectSample::SPLASH)) == nullptr);
    CHECK(bank->pcm(0) == nullptr);
    CHECK(bank->pcm(60000) == nullptr);
}

TEST_CASE("a team's line resolves through its speech table, falling back to the common bank", "[classic_bank]") {
    Folder folder;
    folder.add(R"(Data\user\speech\Scottish\Amazing.wav)", tone(1));
    folder.add(R"(Data\user\speech\English\Boring.wav)", tone(2));
    folder.add(R"(Data\user\speech\Scottish\Brilliant.wav)", wave({.with_data = false}));
    const std::vector<SpeechBankPlace> teams{SCOTTISH, ENGLISH};
    const auto bank = ClassicBank::load(folder.source(), teams, ENGLISH);
    REQUIRE(bank.has_value());

    const auto amazing = bank->resolve(SpeechLine{.team = 1, .line = SpeechCategory::AMAZING});
    REQUIRE(amazing.has_value());
    CHECK(amazing.value() >= wh::assets::FIRST_SPEECH_SAMPLE_ID);
    CHECK(bank->pcm(amazing.value())->at(0, 0) == 1);

    // Scottish has no Boring: the common bank's is used, and team 2 shares it.
    const auto boring1 = bank->resolve(SpeechLine{.team = 1, .line = SpeechCategory::BORING});
    const auto boring2 = bank->resolve(SpeechLine{.team = 2, .line = SpeechCategory::BORING});
    REQUIRE(boring1.has_value());
    CHECK(boring1 == boring2);
    CHECK(bank->pcm(boring1.value())->at(0, 0) == 2);

    // A file without data counts as loaded: the line has a number and no sound.
    const auto brilliant = bank->resolve(SpeechLine{.team = 1, .line = SpeechCategory::BRILLIANT});
    REQUIRE(brilliant.has_value());
    CHECK(bank->pcm(brilliant.value()) == nullptr);

    CHECK(bank->speech().sample_ids.size() == 2);
}

TEST_CASE("a line no bank has, or of a team past the table, resolves to nothing", "[classic_bank]") {
    Folder folder;
    const std::vector<SpeechBankPlace> teams{ENGLISH};
    const auto bank = ClassicBank::load(folder.source(), teams, ENGLISH);
    REQUIRE(bank.has_value());
    CHECK_FALSE(bank->resolve(SpeechLine{.team = 1, .line = SpeechCategory::AMAZING}).has_value());
    CHECK_FALSE(bank->resolve(SpeechLine{.team = 0, .line = SpeechCategory::AMAZING}).has_value());
    CHECK_FALSE(bank->resolve(SpeechLine{.team = 2, .line = SpeechCategory::AMAZING}).has_value());
    CHECK_FALSE(bank->resolve(SpeechLine{.team = 1, .line = static_cast<SpeechCategory>(60)}).has_value());
}

TEST_CASE("the bank fails as load_team_speech does", "[classic_bank]") {
    Folder folder;
    const std::vector<SpeechBankPlace> seven(7, ENGLISH);
    const auto bank = ClassicBank::load(folder.source(), seven, ENGLISH);
    REQUIRE_FALSE(bank.has_value());
    CHECK(bank.error() == wh::assets::SpeechBankError::TOO_MANY_TEAMS);
}

TEST_CASE("every effect is a step of the loading, loaded or not, then each line of speech settled", "[classic_bank]") {
    Folder folder;
    folder.add(R"(data\wav\Effects\LoadingTick.wav)", tone(3));
    folder.add(R"(Data\user\speech\English\Amazing.wav)", tone(1));
    folder.add(R"(Data\user\speech\English\Boring.wav)", tone(2));
    const std::vector<SpeechBankPlace> teams{ENGLISH, ENGLISH};
    std::size_t steps = 0;
    const auto bank = ClassicBank::load(folder.source(), teams, ENGLISH, [&steps] { ++steps; });
    REQUIRE(bank.has_value());
    // 126 effects, then two lines for each team: the second team's reuse
    // the first's files.
    CHECK(steps == wh::assets::effect_files().size() + 4);
    CHECK(wh::assets::effect_files().size() == 126);
    // Without a step the bank loads the same.
    CHECK(ClassicBank::load(folder.source(), teams, ENGLISH)->speech().samples.size() == 2);
}
