// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sound/frontend_bank.hh>

#include <wh/assets/sound/sound_tables.hh>
#include <wh/assets/sound/wav.hh>

#include <cstdint>
#include <span>

namespace wh::sound {

bool FrontendBank::load(const audio::FileSource& files, std::size_t entry) {
    const auto samples = assets::frontend_sample_files();
    if (entry >= samples.size()) {
        return false;
    }

    const auto bytes = files(samples[entry].path);
    if (!bytes) {
        return false;
    }

    return load_wav(*bytes, static_cast<audio::SampleId>(entry));
}

bool FrontendBank::load_wav(std::span<const std::uint8_t> wav, audio::SampleId sample) {
    const auto read = assets::read_wav(wav, assets::WavReader::FRONTEND);
    if (!read) {
        return false;
    }

    samples_.insert_or_assign(sample, audio::pcm_from_wav(*read));
    return true;
}

std::optional<audio::SampleId> FrontendBank::resolve(const ids::Sound& /*sound*/) const { return std::nullopt; }

const audio::Pcm* FrontendBank::pcm(audio::SampleId sample) const {
    const auto held = samples_.find(sample);
    return held == samples_.end() ? nullptr : &held->second;
}

}  // namespace wh::sound
