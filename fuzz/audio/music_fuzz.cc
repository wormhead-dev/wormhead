// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::audio::MusicPlayer and the mixer's music stream: the
// input's first byte picks the operations, the rest is the track's file, read
// as the game reads a music track. Invariants: a stream starts only with a
// track open, its end and loop lie within its frames, and rendering a second of
// it never reads past them (the sanitizers watch the reads).
#include <wh/audio/mixer/mixer.hh>
#include <wh/audio/music/music_player.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <string_view>
#include <vector>

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

class NoSamples final : public wh::audio::SoundBank {
public:
    [[nodiscard]] std::optional<wh::audio::SampleId> resolve(const wh::ids::Sound&) const override {
        return std::nullopt;
    }

    [[nodiscard]] const wh::audio::Pcm* pcm(wh::audio::SampleId) const override { return nullptr; }
};

// The mixer, with the starts checked on the way.
class Checked final : public wh::audio::MusicSink {
public:
    explicit Checked(wh::audio::Mixer& mixer) : mixer_(&mixer) {}

    void play(const wh::audio::MusicStart& music) override {
        require(music.pcm != nullptr);
        require(music.end <= music.pcm->frames);
        mixer_->play(music);
    }

    void stop() override { mixer_->stop(); }

    void set_music_level(std::int32_t level) override {
        require(level >= -10000 && level <= 0);
        mixer_->set_music_level(level);
    }

    [[nodiscard]] bool music_playing() const override { return mixer_->music_playing(); }

private:
    wh::audio::Mixer* mixer_;
};

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if (size == 0) {
        return 0;
    }

    const std::uint8_t operations = data[0];
    const std::vector<std::uint8_t> file(data + 1, data + size);
    const NoSamples bank;
    wh::audio::Mixer mixer(bank, 22050);
    Checked sink(mixer);
    const wh::audio::FileSource files = [&file](std::string_view) -> std::optional<std::vector<std::uint8_t>> {
        return file;
    };
    wh::audio::MusicPlayer player(files, "Streams", sink);
    constexpr std::array<std::int32_t, 3> PLAYLIST{1, 2, 3};

    if ((operations & 1U) != 0) {
        player.start(PLAYLIST);
    } else {
        player.play_looped(13);
    }

    std::vector<std::int16_t> second(std::size_t{2} * 22050);

    for (unsigned round = 0; round < 3; ++round) {
        player.set_volume(static_cast<std::int32_t>(operations) << (8 + round));
        mixer.render(second);
        player.turn_started();

        if ((operations & (2U << round)) != 0) {
            player.stop();
        }
    }

    return 0;
}
