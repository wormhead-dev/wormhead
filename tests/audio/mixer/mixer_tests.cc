// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::Mixer: voices played at their rate with linear interpolation,
// looped or finished, levelled and panned, summed and clipped.
#include <wh/audio/mixer/mixer.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

using wh::audio::Mixer;
using wh::audio::NO_VOICE;
using wh::audio::Pcm;
using wh::audio::SampleId;

namespace {

// A bank of hand-made samples, resolving nothing.
class Samples final : public wh::audio::SoundBank {
public:
    void add(SampleId id, Pcm pcm) { samples_[id] = std::move(pcm); }

    [[nodiscard]] std::optional<SampleId> resolve(const wh::ids::Sound&) const override { return std::nullopt; }

    [[nodiscard]] const Pcm* pcm(SampleId sample) const override {
        const auto found = samples_.find(sample);
        return found == samples_.end() ? nullptr : &found->second;
    }

private:
    std::map<SampleId, Pcm> samples_;
};

Pcm mono(std::uint32_t rate, std::vector<std::int16_t> values) {
    Pcm pcm{.rate = rate, .channels = 1, .frames = values.size(), .samples = std::move(values)};
    return pcm;
}

std::vector<std::int16_t> render(Mixer& mixer, std::size_t frames) {
    std::vector<std::int16_t> out(frames * 2);
    mixer.render(out);
    return out;
}

// The left channel of rendered frames.
std::vector<std::int16_t> left(const std::vector<std::int16_t>& stereo) {
    std::vector<std::int16_t> values;

    for (std::size_t index = 0; index < stereo.size(); index += 2) {
        values.push_back(stereo[index]);
    }

    return values;
}

}  // namespace

TEST_CASE("a mixer with no voices renders silence", "[mixer]") {
    const Samples samples;
    Mixer mixer(samples, 100);
    CHECK(render(mixer, 3) == std::vector<std::int16_t>(6, 0));
}

TEST_CASE("a voice at the output's rate plays its frames as they are, then finishes", "[mixer]") {
    Samples samples;
    samples.add(1, mono(100, {1000, -2000, 3000}));
    Mixer mixer(samples, 100);
    const auto voice = mixer.start({.sample = 1, .loop = false, .rate = 100, .level = 0, .pan = 0});
    REQUIRE(voice != NO_VOICE);
    CHECK(mixer.playing(voice));
    CHECK(render(mixer, 4) == std::vector<std::int16_t>{1000, 1000, -2000, -2000, 3000, 3000, 0, 0});
    CHECK_FALSE(mixer.playing(voice));
    CHECK(mixer.voices() == 1);  // finished, kept until stopped
    mixer.stop(voice);
    CHECK(mixer.voices() == 0);
    CHECK_FALSE(mixer.playing(voice));
}

TEST_CASE("half the output's rate interpolates between frames", "[mixer]") {
    Samples samples;
    samples.add(1, mono(50, {0, 1000}));
    Mixer mixer(samples, 100);
    static_cast<void>(mixer.start({.sample = 1, .loop = false, .rate = 50, .level = 0, .pan = 0}));
    // The last frame fades toward silence: the frame after it is not played.
    CHECK(left(render(mixer, 5)) == std::vector<std::int16_t>{0, 500, 1000, 500, 0});
}

TEST_CASE("a looping voice wraps to its first frame and keeps playing", "[mixer]") {
    Samples samples;
    samples.add(1, mono(100, {10, 20}));
    Mixer mixer(samples, 100);
    const auto voice = mixer.start({.sample = 1, .loop = true, .rate = 100, .level = 0, .pan = 0});
    CHECK(left(render(mixer, 5)) == std::vector<std::int16_t>{10, 20, 10, 20, 10});
    CHECK(mixer.playing(voice));
    // Interpolating across the wrap reaches toward the first frame again.
    mixer.set_rate(voice, 50);
    CHECK(left(render(mixer, 2)) == std::vector<std::int16_t>{20, 15});
}

TEST_CASE("a voice's position is read and moved, as a DirectSound play cursor is", "[mixer]") {
    Samples samples;
    samples.add(1, mono(100, {10, 20, 30, 40}));
    Mixer mixer(samples, 100);
    const auto voice = mixer.start({.sample = 1, .loop = false, .rate = 100, .level = 0, .pan = 0});
    CHECK(mixer.position(voice) == std::optional<std::size_t>{std::size_t{0}});
    static_cast<void>(render(mixer, 1));
    CHECK(mixer.position(voice) == std::optional<std::size_t>{std::size_t{1}});
    mixer.set_position(voice, 3);
    CHECK(left(render(mixer, 2)) == std::vector<std::int16_t>{40, 0});
    CHECK_FALSE(mixer.playing(voice));
    // Past the end a voice that does not loop has finished; one that loops
    // starts again from its first frame.
    mixer.set_position(voice, 1);
    CHECK(mixer.playing(voice));
    mixer.set_position(voice, 9);
    CHECK_FALSE(mixer.playing(voice));
    CHECK(mixer.position(voice) == std::optional<std::size_t>{std::size_t{4}});
    const auto looped = mixer.start({.sample = 1, .loop = true, .rate = 100, .level = 0, .pan = 0});
    mixer.set_position(looped, 2);
    CHECK(mixer.playing(looped));
    CHECK(mixer.position(looped) == std::optional<std::size_t>{std::size_t{2}});
    mixer.set_position(looped, 4);
    CHECK(mixer.playing(looped));
    CHECK(mixer.position(looped) == std::optional<std::size_t>{std::size_t{0}});
    samples.add(2, mono(100, {}));
    const auto empty = mixer.start({.sample = 2, .loop = true, .rate = 100, .level = 0, .pan = 0});
    mixer.set_position(empty, 0);
    CHECK_FALSE(mixer.playing(empty));
    // A voice not known has no position, and moving it changes nothing.
    CHECK(mixer.position(NO_VOICE) == std::nullopt);
    mixer.set_position(NO_VOICE, 2);
}

TEST_CASE("a fast voice skips frames and loops past several lengths in one step", "[mixer]") {
    Samples samples;
    samples.add(1, mono(100, {1, 2, 3}));
    Mixer mixer(samples, 100);
    static_cast<void>(mixer.start({.sample = 1, .loop = true, .rate = 700, .level = 0, .pan = 0}));
    CHECK(left(render(mixer, 3)) == std::vector<std::int16_t>{1, 2, 3});
}

TEST_CASE("level and pan scale each side", "[mixer]") {
    Samples samples;
    samples.add(1, mono(100, {20000, 20000}));
    Mixer mixer(samples, 100);
    const auto voice = mixer.start({.sample = 1, .loop = true, .rate = 100, .level = -602, .pan = 0});
    CHECK(render(mixer, 1) == std::vector<std::int16_t>{10000, 10000});
    mixer.set_pan(voice, -10000);
    CHECK(render(mixer, 1) == std::vector<std::int16_t>{10000, 0});
    mixer.set_level(voice, 0);
    CHECK(render(mixer, 1) == std::vector<std::int16_t>{20000, 0});
}

TEST_CASE("a stereo sample keeps its sides", "[mixer]") {
    Samples samples;
    samples.add(2, Pcm{.rate = 100, .channels = 2, .frames = 1, .samples = {100, -100}});
    Mixer mixer(samples, 100);
    static_cast<void>(mixer.start({.sample = 2, .loop = false, .rate = 100, .level = 0, .pan = 0}));
    CHECK(render(mixer, 1) == std::vector<std::int16_t>{100, -100});
}

TEST_CASE("voices sum and the sum is clipped to 16 bits", "[mixer]") {
    Samples samples;
    samples.add(1, mono(100, {30000}));
    samples.add(2, mono(100, {-30000}));
    Mixer mixer(samples, 100);
    static_cast<void>(mixer.start({.sample = 1, .loop = true, .rate = 100, .level = 0, .pan = 10000}));
    static_cast<void>(mixer.start({.sample = 1, .loop = true, .rate = 100, .level = 0, .pan = 10000}));
    static_cast<void>(mixer.start({.sample = 2, .loop = true, .rate = 100, .level = 0, .pan = -10000}));
    static_cast<void>(mixer.start({.sample = 2, .loop = true, .rate = 100, .level = 0, .pan = -10000}));
    CHECK(render(mixer, 1) == std::vector<std::int16_t>{-32768, 32767});
}

TEST_CASE("a sample the bank does not hold starts no voice", "[mixer]") {
    const Samples samples;
    Mixer mixer(samples, 100);
    CHECK(mixer.start({.sample = 9, .loop = false, .rate = 100, .level = 0, .pan = 0}) == NO_VOICE);
    CHECK(mixer.voices() == 0);
}

TEST_CASE("an empty sample starts a voice that has already finished", "[mixer]") {
    Samples samples;
    samples.add(1, mono(100, {}));
    Mixer mixer(samples, 100);
    const auto voice = mixer.start({.sample = 1, .loop = true, .rate = 100, .level = 0, .pan = 0});
    CHECK(voice != NO_VOICE);
    CHECK_FALSE(mixer.playing(voice));
    CHECK(render(mixer, 1) == std::vector<std::int16_t>{0, 0});
}

TEST_CASE("changes to an unknown voice change nothing", "[mixer]") {
    Samples samples;
    samples.add(1, mono(100, {500}));
    Mixer mixer(samples, 100);
    const auto voice = mixer.start({.sample = 1, .loop = true, .rate = 100, .level = 0, .pan = 0});
    mixer.set_rate(voice + 1, 1);
    mixer.set_level(voice + 1, -10000);
    mixer.set_pan(voice + 1, 10000);
    mixer.stop(voice + 1);
    CHECK(render(mixer, 1) == std::vector<std::int16_t>{500, 500});
}

TEST_CASE("an odd last value of the output is silence", "[mixer]") {
    Samples samples;
    samples.add(1, mono(100, {700}));
    Mixer mixer(samples, 100);
    static_cast<void>(mixer.start({.sample = 1, .loop = true, .rate = 100, .level = 0, .pan = 0}));
    std::vector<std::int16_t> out(3, 1);
    mixer.render(out);
    CHECK(out == std::vector<std::int16_t>{700, 700, 0});
}

TEST_CASE("the music plays beside the voices up to its end, looping from its loop's start", "[mixer]") {
    Samples samples;
    samples.add(1, mono(100, {1000}));
    Mixer mixer(samples, 100);
    const Pcm track = mono(100, {10, 20, 30, 40, 50});
    CHECK_FALSE(mixer.music_playing());
    mixer.set_music_level(-10000);  // nothing to level
    static_cast<void>(mixer.start({.sample = 1, .loop = false, .rate = 100, .level = 0, .pan = 0}));
    mixer.play({.pcm = &track, .end = 4, .loop = true, .loop_start = 2, .level = 0});
    CHECK(mixer.music_playing());
    CHECK(left(render(mixer, 7)) == std::vector<std::int16_t>{1010, 20, 30, 40, 30, 40, 30});
    mixer.set_music_level(-10000);
    CHECK(left(render(mixer, 1))[0] < 40);
    mixer.stop();
    CHECK_FALSE(mixer.music_playing());
    CHECK(left(render(mixer, 1)) == std::vector<std::int16_t>{0});
}

TEST_CASE("music that does not loop finishes at its end; odd ends and loops are mended", "[mixer]") {
    const Samples samples;
    Mixer mixer(samples, 100);
    const Pcm track = mono(100, {10, 20, 30});
    mixer.play({.pcm = &track, .end = 2, .loop = false, .loop_start = 0, .level = 0});
    CHECK(left(render(mixer, 3)) == std::vector<std::int16_t>{10, 20, 0});
    CHECK_FALSE(mixer.music_playing());
    // An end past the frames is the frames' end; a loop starting at or past
    // the end starts at the first frame.
    mixer.play({.pcm = &track, .end = 9, .loop = true, .loop_start = 5, .level = 0});
    CHECK(left(render(mixer, 4)) == std::vector<std::int16_t>{10, 20, 30, 10});
    mixer.play({.pcm = &track, .end = 0, .loop = true, .loop_start = 0, .level = 0});
    CHECK_FALSE(mixer.music_playing());
}
