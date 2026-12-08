// SPDX-License-Identifier: GPL-3.0-or-later
// Test helpers: a VoiceSink that writes down every operation, lets a test
// say which voices have finished, and a bank of silent samples at chosen
// rates.
#pragma once

#include <wh/audio/bank/sound_bank.hh>
#include <wh/audio/mixer/voice_sink.hh>

#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace wh::audio::test {

class RecordingSink final : public VoiceSink {
public:
    std::vector<std::string> log;

    VoiceId start(const VoiceStart& voice) override {
        const VoiceId id = next_++;
        log.push_back(std::format("start {} sample={} loop={} rate={} level={} pan={}", id, voice.sample,
                                  voice.loop ? 1 : 0, voice.rate, voice.level, voice.pan));
        live_.insert(id);
        return id;
    }

    void stop(VoiceId voice) override {
        log.push_back(std::format("stop {}", voice));
        live_.erase(voice);
        finished_.erase(voice);
    }

    void set_rate(VoiceId voice, std::uint32_t rate) override { log.push_back(std::format("rate {} {}", voice, rate)); }

    void set_level(VoiceId voice, std::int32_t level) override {
        log.push_back(std::format("level {} {}", voice, level));
    }

    void set_pan(VoiceId voice, std::int32_t pan) override { log.push_back(std::format("pan {} {}", voice, pan)); }

    [[nodiscard]] bool playing(VoiceId voice) const override {
        return live_.contains(voice) && !finished_.contains(voice);
    }

    // The voice has played its last frame.
    void finish(VoiceId voice) { finished_.insert(voice); }

    [[nodiscard]] std::size_t live() const { return live_.size(); }

    // The log since the last call.
    std::vector<std::string> take() { return std::exchange(log, {}); }

private:
    VoiceId next_ = 1;
    std::set<VoiceId> live_;
    std::set<VoiceId> finished_;
};

// Samples 1..499 that hold one frame each at `rate`, except those left out.
// An effect resolves to its own number; team 1's lines to 200 + the line.
class RatedBank final : public SoundBank {
public:
    explicit RatedBank(std::uint32_t rate = 22050) : pcm_{.rate = rate, .channels = 1, .frames = 1, .samples = {0}} {}

    void leave_out(SampleId sample) { missing_.insert(sample); }

    void set_rate(SampleId sample, std::uint32_t rate) {
        rated_[sample] = Pcm{.rate = rate, .channels = 1, .frames = 1, .samples = {0}};
    }

    [[nodiscard]] std::optional<SampleId> resolve(const ids::Sound& sound) const override {
        if (const auto* effect = std::get_if<ids::EffectSample>(&sound)) {
            return std::to_underlying(*effect);
        }

        const auto& line = std::get<ids::SpeechLine>(sound);
        if (line.team != 1) {
            return std::nullopt;
        }

        return static_cast<SampleId>(200 + std::to_underlying(line.line));
    }

    [[nodiscard]] const Pcm* pcm(SampleId sample) const override {
        if (missing_.contains(sample)) {
            return nullptr;
        }

        const auto found = rated_.find(sample);
        return found == rated_.end() ? &pcm_ : &found->second;
    }

private:
    Pcm pcm_;
    std::map<SampleId, Pcm> rated_;
    std::set<SampleId> missing_;
};

}  // namespace wh::audio::test
