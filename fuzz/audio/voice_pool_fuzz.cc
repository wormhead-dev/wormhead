// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::audio::classic::VoicePool and the stereo falloff.
// The input is a run of operations, each an opcode byte and its words, on a
// pool whose sink finishes voices when told. Invariants: at most eight
// voices sound at once and every voice the pool stops was started; a handle
// is 0 or 1-64 and never given twice while in use; a stopped handle is free;
// the falloff stays within 0..1 and -1..1 and mirrors with the source.
#include <wh/audio/classic/stereo.hh>
#include <wh/audio/classic/voice_pool.hh>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <set>
#include <span>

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

    std::int32_t word() {
        std::uint32_t value = 0;

        for (int index = 0; index < 4; ++index) {
            value = (value << 8U) | byte();
        }

        return static_cast<std::int32_t>(value);
    }

private:
    std::span<const std::uint8_t> bytes_;
};

class Sink final : public wh::audio::VoiceSink {
public:
    std::set<wh::audio::VoiceId> live;
    std::set<wh::audio::VoiceId> finished;

    wh::audio::VoiceId start(const wh::audio::VoiceStart&) override {
        live.insert(next_);
        require(live.size() <= wh::audio::classic::PLAYING_SLOTS);
        return next_++;
    }

    void stop(wh::audio::VoiceId voice) override {
        require(live.erase(voice) == 1);
        finished.erase(voice);
    }

    void set_rate(wh::audio::VoiceId voice, std::uint32_t) override { require(live.contains(voice)); }

    void set_level(wh::audio::VoiceId voice, std::int32_t level) override {
        require(live.contains(voice) && level <= 0 && level >= -10000);
    }

    void set_pan(wh::audio::VoiceId voice, std::int32_t pan) override {
        require(live.contains(voice) && pan <= 10000 && pan >= -10000);
    }

    [[nodiscard]] bool playing(wh::audio::VoiceId voice) const override {
        return live.contains(voice) && !finished.contains(voice);
    }

private:
    wh::audio::VoiceId next_ = 1;
};

class Bank final : public wh::audio::SoundBank {
public:
    [[nodiscard]] std::optional<wh::audio::SampleId> resolve(const wh::ids::Sound&) const override {
        return std::nullopt;
    }

    [[nodiscard]] const wh::audio::Pcm* pcm(wh::audio::SampleId sample) const override {
        return sample % 7 == 3 ? nullptr : &pcm_;
    }

private:
    wh::audio::Pcm pcm_{.rate = 22050, .channels = 1, .frames = 1, .samples = {0}};
};

void check_stereo(Input& input) {
    const wh::audio::classic::Point listener{.x = input.word(), .y = input.word()};
    const std::int32_t dx = input.word() / 4;
    const std::int32_t dy = input.word() / 4;
    const std::int32_t width = input.word();
    const std::int32_t separation = input.word();
    const auto heard = wh::audio::classic::hear_stereo({.x = 0, .y = 0}, {.x = dx, .y = dy}, width, separation);
    require(heard.volume >= 0 && heard.volume <= 0x10000);
    require(heard.pan >= -0x10000 && heard.pan <= 0x10000);
    const auto mirrored = wh::audio::classic::hear_stereo({.x = 0, .y = 0}, {.x = -dx, .y = dy}, width, separation);
    require(mirrored.volume == heard.volume && mirrored.pan == -heard.pan);
    static_cast<void>(wh::audio::classic::hear(listener, {.x = dx, .y = dy}, width, separation));
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    Input input(std::span(data, size));
    const Bank bank;
    Sink sink;
    wh::audio::classic::VoicePool pool(bank, sink);
    std::set<std::int32_t> held;
    constexpr std::uint8_t OPERATIONS = 11;

    while (!input.empty()) {
        const std::uint8_t operation = input.byte() % OPERATIONS;
        const wh::audio::classic::PlayRequest request{.sample = static_cast<wh::audio::SampleId>(input.word()),
                                                      .loop = (operation & 1U) != 0,
                                                      .full_volume = (input.byte() & 1U) != 0,
                                                      .priority = input.byte() % 12,
                                                      .pitch = input.word(),
                                                      .volume = input.word(),
                                                      .pan = input.word()};
        const std::int32_t handle = held.empty() ? input.word() : *held.begin();
        switch (operation) {
        case 0:
            static_cast<void>(pool.play_untracked(request));
            break;
        case 1: {
            const std::int32_t taken = pool.play_tracked(request);
            require(taken >= 0 && taken <= wh::audio::classic::HANDLE_COUNT);

            if (taken != 0) {
                require(held.insert(taken).second);
            }

            break;
        }
        case 2:
            if (pool.stop(handle)) {
                require(held.erase(handle) == 1);
                require(pool.is_free(handle));
            }

            break;
        case 3:
            static_cast<void>(pool.set_volume(handle, request.volume));
            break;
        case 4:
            static_cast<void>(pool.set_pan(handle, request.pan));
            break;
        case 5:
            pool.set_master_volume(request.volume);
            break;
        case 6:
            if (request.pitch != 0) {
                pool.set_rate_scale(request.pitch, request.volume);
            }

            break;
        case 7:
            pool.release_finished();
            break;
        case 8:
            static_cast<void>(pool.release_untracked_playing());
            break;
        case 9:
            if (!sink.live.empty()) {
                sink.finished.insert(*sink.live.rbegin());
            }

            break;
        default:
            check_stereo(input);
            break;
        }
    }

    return 0;
}
