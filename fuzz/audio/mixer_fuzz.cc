// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::audio::Mixer. The input is a few samples (a
// length byte and their values) and then a run of voice operations, each an
// opcode byte and its words. Invariants: nothing outside a voice's sample is
// read (the sanitizers watch), the voice count follows starts and stops, a
// stopped or unknown voice never plays, and the same operations on a second
// mixer render the same bytes.
#include <wh/audio/mixer/mixer.hh>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

class Input {
public:
    explicit Input(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    [[nodiscard]] bool empty() const { return bytes_.empty(); }

    std::uint8_t byte() {
        if (bytes_.empty()) {
            return 0;
        }

        const std::uint8_t value = bytes_.front();
        bytes_ = bytes_.subspan(1);
        return value;
    }

    std::uint32_t word() {
        std::uint32_t value = 0;

        for (int index = 0; index < 4; ++index) {
            value = (value << 8U) | byte();
        }

        return value;
    }

private:
    std::span<const std::uint8_t> bytes_;
};

class Samples final : public wh::audio::SoundBank {
public:
    std::map<wh::audio::SampleId, wh::audio::Pcm> held;

    [[nodiscard]] std::optional<wh::audio::SampleId> resolve(const wh::ids::Sound&) const override {
        return std::nullopt;
    }

    [[nodiscard]] const wh::audio::Pcm* pcm(wh::audio::SampleId sample) const override {
        const auto found = held.find(sample);
        return found == held.end() ? nullptr : &found->second;
    }
};

enum class Operation : std::uint8_t {
    START,
    STOP,
    RATE,
    LEVEL,
    PAN,
    RENDER
};
constexpr std::uint8_t OPERATION_COUNT = 6;

void apply(Input& input, wh::audio::Mixer& mixer, std::vector<wh::audio::VoiceId>& voices,
           std::vector<std::int16_t>& output) {
    const auto operation = static_cast<Operation>(input.byte() % OPERATION_COUNT);
    const std::uint32_t argument = input.word();
    const std::size_t pick = voices.empty() ? 0 : argument % voices.size();
    switch (operation) {
    case Operation::START: {
        const wh::audio::VoiceStart start{.sample = static_cast<wh::audio::SampleId>(argument % 4),
                                          .loop = (argument & 0x100U) != 0,
                                          .rate = input.word() % 400000,
                                          .level = static_cast<std::int32_t>(input.word()),
                                          .pan = static_cast<std::int32_t>(input.word())};
        const std::size_t before = mixer.voices();
        const auto voice = mixer.start(start);
        require((voice == wh::audio::NO_VOICE) == (mixer.voices() == before));

        if (voice != wh::audio::NO_VOICE) {
            voices.push_back(voice);
        }

        return;
    }
    case Operation::STOP:
        if (!voices.empty()) {
            const auto voice = voices[pick];
            mixer.stop(voice);
            require(!mixer.playing(voice));
            voices.erase(voices.begin() + static_cast<std::ptrdiff_t>(pick));
        }

        require(mixer.voices() == voices.size());
        return;
    case Operation::RATE:
        mixer.set_rate(voices.empty() ? argument : voices[pick], input.word() % 400000);
        return;
    case Operation::LEVEL:
        mixer.set_level(voices.empty() ? argument : voices[pick], static_cast<std::int32_t>(input.word()));
        return;
    case Operation::PAN:
        mixer.set_pan(voices.empty() ? argument : voices[pick], static_cast<std::int32_t>(input.word()));
        return;
    case Operation::RENDER: {
        std::vector<std::int16_t> frames(argument % 64);
        mixer.render(frames);
        output.insert(output.end(), frames.begin(), frames.end());
        return;
    }
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    Input input(std::span(data, size));
    Samples samples;

    for (wh::audio::SampleId id = 1; id < 4; ++id) {
        const std::size_t length = input.byte() % 16;
        wh::audio::Pcm pcm{.rate = 22050,
                           .channels = static_cast<std::uint8_t>(1 + (input.byte() & 1U)),
                           .frames = length,
                           .samples = {}};
        for (std::size_t index = 0; index < length * pcm.channels; ++index) {
            pcm.samples.push_back(static_cast<std::int16_t>(input.word()));
        }

        samples.held.emplace(id, std::move(pcm));
    }

    const Input script = input;

    std::vector<std::int16_t> first;
    {
        wh::audio::Mixer mixer(samples, 44100);
        std::vector<wh::audio::VoiceId> voices;
        Input run = script;
        while (!run.empty()) {
            apply(run, mixer, voices, first);
        }
    }

    std::vector<std::int16_t> second;
    {
        wh::audio::Mixer mixer(samples, 44100);
        std::vector<wh::audio::VoiceId> voices;
        Input run = script;
        while (!run.empty()) {
            apply(run, mixer, voices, second);
        }
    }

    require(first == second);
    return 0;
}
