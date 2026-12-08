// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/bank/pcm.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace wh::audio {

std::int16_t Pcm::at(std::size_t frame, std::size_t channel) const {
    const std::size_t index = channels == 1 ? frame : frame * 2 + channel;
    return index < samples.size() ? samples[index] : std::int16_t{0};
}

Pcm pcm_from_wav(const assets::Wav& wav) {
    // WA.exe's DirectSound buffer is "data"'s declared size; a frame is the
    // format's block, and a partial last frame is never played.
    const std::size_t block = static_cast<std::size_t>(wav.format.channels) * (wav.format.bits_per_sample / 8U);
    Pcm pcm;
    pcm.rate = wav.format.samples_per_second;
    pcm.channels = static_cast<std::uint8_t>(wav.format.channels);
    pcm.frames = block == 0 ? 0 : wav.data_size / block;
    pcm.samples = assets::pcm16_samples(wav);
    pcm.samples.resize(std::min(pcm.samples.size(), pcm.frames * pcm.channels));
    return pcm;
}

}  // namespace wh::audio
