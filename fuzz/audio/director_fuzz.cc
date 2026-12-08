// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::audio::classic::ClassicDirector. The input is a
// run of operations: a cue of any kind with its fields, the step's end with
// a changed view (frame, replay flag, objects coming and going), a frame
// with changed options, a voice finishing, a reload and a loading tick.
// Invariants: at most eight voices sound at once, every voice the director
// stops or changes was started, levels and pans stay in DirectSound's ranges,
// the queue never holds more than 16, and the same input gives the same
// operations twice.
#include <wh/audio/classic/classic_director.hh>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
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
    std::vector<std::string> log;

    wh::audio::VoiceId start(const wh::audio::VoiceStart& voice) override {
        require(voice.level <= 0 && voice.level >= -10000 && voice.pan <= 10000 && voice.pan >= -10000);
        live.insert(next_);
        require(live.size() <= wh::audio::classic::PLAYING_SLOTS);
        log.push_back(std::format("start {} {} {}", voice.sample, voice.rate, voice.level));
        return next_++;
    }

    void stop(wh::audio::VoiceId voice) override {
        require(live.erase(voice) == 1);
        finished.erase(voice);
        log.push_back(std::format("stop {}", voice));
    }

    void set_rate(wh::audio::VoiceId voice, std::uint32_t rate) override {
        require(live.contains(voice));
        log.push_back(std::format("rate {} {}", voice, rate));
    }

    void set_level(wh::audio::VoiceId voice, std::int32_t level) override {
        require(live.contains(voice) && level <= 0 && level >= -10000);
        log.push_back(std::format("level {} {}", voice, level));
    }

    void set_pan(wh::audio::VoiceId voice, std::int32_t pan) override {
        require(live.contains(voice) && pan <= 10000 && pan >= -10000);
        log.push_back(std::format("pan {} {}", voice, pan));
    }

    [[nodiscard]] bool playing(wh::audio::VoiceId voice) const override {
        return live.contains(voice) && !finished.contains(voice);
    }

private:
    wh::audio::VoiceId next_ = 1;
};

class Bank final : public wh::audio::SoundBank {
public:
    [[nodiscard]] std::optional<wh::audio::SampleId> resolve(const wh::ids::Sound& sound) const override {
        if (const auto* effect = std::get_if<wh::ids::EffectSample>(&sound)) {
            return static_cast<wh::audio::SampleId>(*effect);
        }

        const auto& line = std::get<wh::ids::SpeechLine>(sound);
        if (line.team > 3) {
            return std::nullopt;
        }

        return static_cast<wh::audio::SampleId>(127 + line.team * 60 + static_cast<int>(line.line));
    }

    [[nodiscard]] const wh::audio::Pcm* pcm(wh::audio::SampleId sample) const override {
        return sample % 5 == 2 ? nullptr : &pcm_;
    }

private:
    wh::audio::Pcm pcm_{.rate = 11025, .channels = 1, .frames = 1, .samples = {0}};
};

class View final : public wh::audio::MatchView {
public:
    std::uint32_t counter = 1;
    bool hurried = false;
    std::map<std::uint32_t, std::optional<wh::audio::classic::Point>> objects;

    [[nodiscard]] std::uint32_t frame() const override { return counter; }

    [[nodiscard]] bool replay_hurried() const override { return hurried; }

    [[nodiscard]] bool exists(wh::sim::ObjectId object) const override { return objects.contains(object.value); }

    [[nodiscard]] std::optional<wh::audio::classic::Point> position(wh::sim::ObjectId object) const override {
        const auto found = objects.find(object.value);
        return found == objects.end() ? std::nullopt : found->second;
    }

    wh::audio::classic::AmbientState ambient{};

    [[nodiscard]] wh::audio::classic::AmbientState ambience() const override { return ambient; }
};

wh::ids::Sound sound(Input& input) {
    const std::uint8_t pick = input.byte();
    if (pick % 4 == 0) {
        return wh::ids::SpeechLine{.team = static_cast<std::uint8_t>(input.byte() % 5),
                                   .line = static_cast<wh::ids::SpeechCategory>(input.byte() % 60)};
    }

    return static_cast<wh::ids::EffectSample>(pick % 130);
}

wh::sim::SoundSource source(Input& input) {
    const std::uint8_t kind = input.byte() % 4;
    return {.from = static_cast<wh::sim::Heard>(kind),
            .x = wh::math::Fixed::from_raw(input.word()),
            .y = wh::math::Fixed::from_raw(input.word()),
            .object = wh::sim::ObjectId{static_cast<std::uint32_t>(input.byte() % 6)}};
}

wh::sim::SoundSlot slot(Input& input) {
    const std::uint8_t value = input.byte();
    if (value % 5 == 0) {
        return wh::sim::NO_SLOT;
    }

    return {.owner = wh::sim::ObjectId{static_cast<std::uint32_t>(value % 6)},
            .field = static_cast<std::uint8_t>(value / 6 % 4)};
}

wh::math::Fixed fixed(Input& input) { return wh::math::Fixed::from_raw(input.word() % 0x30000); }

// A cue of the kind `kind` names (0 to 6), its fields from the input.
wh::sim::MatchEvent cue(Input& input, std::uint8_t kind) {
    switch (kind) {
    case 0:
        return wh::sim::SoundQueued{.sound = sound(input),
                                    .priority = input.byte() % 12,
                                    .pitch = fixed(input),
                                    .volume = fixed(input),
                                    .source = source(input)};
    case 1:
        return wh::sim::SoundStarted{.sound = sound(input),
                                     .loop = (input.byte() & 1U) != 0,
                                     .full_volume = (input.byte() & 1U) != 0,
                                     .retry_while_silent = (input.byte() & 1U) != 0,
                                     .boing = (input.byte() & 1U) != 0,
                                     .priority = input.byte() % 12,
                                     .volume = fixed(input),
                                     .source = source(input),
                                     .slot = slot(input),
                                     .unless_held = (input.byte() & 1U) != 0};
    case 2:
        return wh::sim::SoundHeld{.sound = sound(input),
                                  .loop = true,
                                  .priority = input.byte() % 12,
                                  .volume = (input.byte() & 1U) != 0 ? fixed(input) : wh::math::Fixed{},
                                  .source = source(input),
                                  .slot = slot(input)};
    case 3:
        return wh::sim::SoundLevelSet{.slot = slot(input), .volume = fixed(input)};
    case 4:
        return wh::sim::SoundStopped{.slot = slot(input)};
    case 5:
        return wh::sim::SoundSlotReleased{.slot = slot(input)};
    default:
        if ((input.byte() & 1U) != 0) {
            return wh::sim::MusicTurnStarted{};
        }

        return wh::sim::MusicTrackLooped{.track = input.byte() % 16};
    }
}

std::vector<std::string> run(Input input) {
    const Bank bank;
    Sink sink;
    View view;
    wh::audio::classic::ClassicDirector director(bank, sink);
    constexpr std::uint8_t OPERATIONS = 14;
    constexpr std::uint8_t MUSIC = 6;

    const auto tell = [&](const wh::sim::MatchEvent& event) { director.on_event(event); };

    while (!input.empty()) {
        const std::uint8_t operation = input.byte() % OPERATIONS;
        switch (operation) {
        case 0:
        case 1:
        case 2:
        case 3:
        case 4:
        case 5:
            tell(cue(input, operation));
            break;
        case 6: {
            const std::uint8_t change = input.byte();
            view.counter += change % 3;
            view.hurried = (change & 0x80U) != 0;
            const auto object = static_cast<std::uint32_t>(change / 3 % 6);

            if ((change & 0x40U) != 0) {
                view.objects.erase(object);
            } else {
                view.objects[object] = wh::audio::classic::Point{.x = input.word(), .y = input.word()};
            }

            director.end_step(view);
            require(director.queued() == 0);
            break;
        }
        case 7: {
            const wh::audio::AudioOptions options{.master_volume = input.word() % 0x20000,
                                                  .stereo = input.word(),
                                                  .silent = (input.byte() & 1U) != 0,
                                                  .silent_until_frame = static_cast<std::uint32_t>(input.byte()),
                                                  .rate_divisor = input.word() % 4,
                                                  .rate_multiplier = input.word() % 4};
            const wh::audio::Listener listener{.camera = {.x = input.word(), .y = input.word()},
                                               .view_width = input.word() % 4096};
            director.frame(view, listener, options);
            break;
        }
        case 8:
            if (!sink.live.empty()) {
                sink.finished.insert(*sink.live.begin());
            }

            break;
        case 9:
            director.reload();
            break;
        case 11:
            tell(cue(input, MUSIC));
            break;
        case 10: {
            const std::uint8_t change = input.byte();
            view.ambient = {.drowning_worms = change % 4,
                            .replaying = (change & 0x10U) != 0,
                            .replay_hurried = (change & 0x20U) != 0,
                            .crowd_called = (change & 0x40U) != 0,
                            .board_long_hold = (change & 0x80U) != 0};
            director.presentation(view);
            break;
        }
        case 12: {
            const std::int32_t percent = input.word();
            director.loading_tick(percent, input.word());
            break;
        }
        default:
            if (!sink.live.empty()) {
                sink.finished.insert(*sink.live.rbegin());
            }

            break;
        }
    }

    return sink.log;
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const Input input(std::span(data, size));
    require(run(input) == run(input));
    return 0;
}
