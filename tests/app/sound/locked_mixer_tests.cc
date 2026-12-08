// SPDX-License-Identifier: GPL-3.0-or-later
// wh::sound::LockedMixer: each call is the mixer's own, under its lock.
#include <wh/audio/bank/pcm.hh>
#include <wh/audio/bank/sound_bank.hh>
#include <wh/audio/mixer/mixer.hh>
#include <wh/sound/locked_mixer.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

using wh::audio::Pcm;
using wh::audio::SampleId;

namespace {

constexpr std::uint32_t RATE = 100;
constexpr SampleId SAMPLE = 1;

// A bank of one sample, resolving nothing.
class OneSample final : public wh::audio::SoundBank {
public:
    [[nodiscard]] std::optional<SampleId> resolve(const wh::ids::Sound& /*sound*/) const override {
        return std::nullopt;
    }

    [[nodiscard]] const Pcm* pcm(SampleId sample) const override { return sample == SAMPLE ? &pcm_ : nullptr; }

private:
    Pcm pcm_{.rate = RATE, .channels = 1, .frames = 4, .samples = {1000, 2000, 3000, 4000}};
};

std::vector<std::int16_t> rendered(auto& mixer, std::size_t frames) {
    std::vector<std::int16_t> stereo(2 * frames);
    mixer.render(stereo);
    return stereo;
}

// A voice and the music, each set and stopped, and what was heard.
std::vector<std::int16_t> played(auto& mixer, const Pcm& music, std::vector<bool>& sounding) {
    std::vector<std::int16_t> heard;
    const auto voice = mixer.start({.sample = SAMPLE, .loop = true, .rate = RATE});
    mixer.set_rate(voice, RATE / 2);
    mixer.set_level(voice, -600);
    mixer.set_pan(voice, 1000);
    mixer.play({.pcm = &music, .end = music.frames});
    mixer.set_music_level(-300);
    sounding.push_back(mixer.playing(voice));
    sounding.push_back(mixer.music_playing());
    heard.append_range(rendered(mixer, 2));

    mixer.stop(voice);
    sounding.push_back(mixer.playing(voice));
    heard.append_range(rendered(mixer, 1));

    mixer.stop();
    sounding.push_back(mixer.music_playing());
    heard.append_range(rendered(mixer, 1));
    return heard;
}

}  // namespace

TEST_CASE("a locked mixer plays as the mixer it holds", "[locked mixer]") {
    const OneSample bank;
    const Pcm music{.rate = RATE, .channels = 1, .frames = 4, .samples = {500, 500, 500, 500}};
    wh::audio::Mixer plain(bank, RATE);
    wh::sound::LockedMixer locked(bank, RATE);
    std::vector<bool> plain_sounding;
    std::vector<bool> locked_sounding;
    const std::vector<std::int16_t> heard = played(plain, music, plain_sounding);
    CHECK(played(locked, music, locked_sounding) == heard);
    CHECK(locked_sounding == plain_sounding);
    CHECK(plain_sounding == std::vector<bool>{true, true, false, false});
    CHECK(heard != std::vector<std::int16_t>(heard.size(), 0));
}
