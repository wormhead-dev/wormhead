// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/bank/classic_bank.hh>

#include <wh/assets/sound/sound_tables.hh>
#include <wh/assets/sound/wav.hh>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <variant>

namespace wh::audio {

// As the game loads a sample: a file that opens and walks to its end
// succeeds; a "data" chunk becomes a DirectSound buffer only after a
// "fmt " DirectSound accepts. A RIFF WAVE with no "data" succeeds holding
// nothing; every other failure fails.
LoadedSample load_sample(const std::optional<std::vector<std::uint8_t>>& bytes) {
    if (!bytes) {
        return {};
    }

    const auto wav = assets::read_wav(*bytes, assets::WavReader::MATCH);
    if (wav) {
        return {.load = SampleLoad::LOADED, .pcm = pcm_from_wav(*wav)};
    }

    if (wav.error() == assets::WavError::NO_DATA) {
        return {.load = SampleLoad::EMPTY, .pcm = std::nullopt};
    }

    return {};
}

std::expected<ClassicBank, assets::SpeechBankError> ClassicBank::load(const FileSource& files,
                                                                      std::span<const assets::SpeechBankPlace> teams,
                                                                      const assets::SpeechBankPlace& common,
                                                                      const assets::LoadStep& step) {
    ClassicBank bank;
    bank.samples_.resize(std::size_t{assets::MAX_SAMPLE_ID} + 1);
    const auto take = [&bank, &files](std::string_view path, SampleId id) {
        LoadedSample loaded = load_sample(files(path));
        bank.samples_[id] = std::move(loaded.pcm);
        return loaded.load != SampleLoad::REFUSED;
    };

    // Every effect, failures ignored, each a step.
    for (const assets::EffectFile& effect : assets::effect_files()) {
        static_cast<void>(take(assets::effect_path(effect.id).value(), std::to_underlying(effect.id)));
        if (step) {
            step();
        }
    }

    // The teams' speech banks.
    auto speech = assets::load_team_speech(teams, common, take, step);
    if (!speech) {
        return std::unexpected(speech.error());
    }

    bank.speech_ = std::move(*speech);
    return bank;
}

std::optional<SampleId> ClassicBank::resolve(const ids::Sound& sound) const {
    if (const auto* effect = std::get_if<ids::EffectSample>(&sound)) {
        return std::to_underlying(*effect);
    }

    const auto& line = std::get<ids::SpeechLine>(sound);
    const std::size_t team = line.team;
    const std::size_t category = std::to_underlying(line.line);
    if (team == 0 || team > speech_.sample_ids.size() || category >= assets::SPEECH_CATEGORY_SLOTS) {
        return std::nullopt;
    }

    const SampleId id = speech_.sample_ids[team - 1][category];
    if (id == 0) {
        return std::nullopt;
    }

    return id;
}

const Pcm* ClassicBank::pcm(SampleId sample) const {
    if (sample >= samples_.size()) {
        return nullptr;
    }

    const std::optional<Pcm>& held = samples_[sample];
    return held ? &held.value() : nullptr;
}

}  // namespace wh::audio
