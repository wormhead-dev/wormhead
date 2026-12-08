// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::Pcm: frames from wh-assets' WAVs, the declared length and the
// silence past the file.
#include <wh/audio/bank/pcm.hh>

#include <support/wave_files.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::audio::pcm_from_wav;
using wh::audio::test::Bytes;
using wh::audio::test::samples16;
using wh::audio::test::wave;

namespace {

wh::assets::Wav read(const Bytes& file) {
    const auto wav = wh::assets::read_wav(file, wh::assets::WavReader::MATCH);
    REQUIRE(wav.has_value());
    return *wav;
}

}  // namespace

TEST_CASE("a 16-bit mono sample keeps its values and its rate", "[pcm]") {
    const Bytes file = wave({.data = samples16({100, -200, 300})});
    const auto pcm = pcm_from_wav(read(file));
    CHECK(pcm.rate == 11025);
    CHECK(pcm.channels == 1);
    CHECK(pcm.frames == 3);
    CHECK(pcm.samples == std::vector<std::int16_t>{100, -200, 300});
    CHECK(pcm.at(1, 0) == -200);
    CHECK(pcm.at(1, 1) == -200);  // mono: the same on both sides
}

TEST_CASE("an 8-bit sample is centred on 128 and scaled to 16 bits", "[pcm]") {
    const Bytes file = wave({.bits = 8, .data = Bytes{128, 255, 0, 129}});
    const auto pcm = pcm_from_wav(read(file));
    CHECK(pcm.frames == 4);
    CHECK(pcm.samples == std::vector<std::int16_t>{0, 127 * 256, -128 * 256, 256});
}

TEST_CASE("a stereo sample interleaves left and right", "[pcm]") {
    const Bytes file = wave({.channels = 2, .data = samples16({1, 2, 3, 4})});
    const auto pcm = pcm_from_wav(read(file));
    CHECK(pcm.channels == 2);
    CHECK(pcm.frames == 2);
    CHECK(pcm.at(1, 0) == 3);
    CHECK(pcm.at(1, 1) == 4);
}

TEST_CASE("a data chunk declaring more than the file holds lasts as declared, in silence", "[pcm]") {
    const Bytes file = wave({.data = samples16({7, 8}), .declared_data = 12, .declared_riff = 48});
    const auto pcm = pcm_from_wav(read(file));
    CHECK(pcm.frames == 6);
    CHECK(pcm.at(1, 0) == 8);
    CHECK(pcm.at(5, 0) == 0);
}

TEST_CASE("a partial last frame is not played", "[pcm]") {
    const Bytes file = wave({.channels = 2, .data = samples16({1, 2, 3, 4, 5})});
    const auto pcm = pcm_from_wav(read(file));
    CHECK(pcm.frames == 2);
    CHECK(pcm.samples.size() == 4);
}

TEST_CASE("a format without whole bytes per sample has no frames", "[pcm]") {
    wh::assets::Wav wav;
    wav.format.channels = 1;
    wav.format.bits_per_sample = 4;
    wav.data_size = 8;
    CHECK(pcm_from_wav(wav).frames == 0);
}
