// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::Pcm -- a sample as the mixer plays it: signed 16-bit frames,
// one or two channels, at the rate it was recorded at.
#pragma once

#include <wh/assets/sound/wav.hh>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::audio {

struct Pcm {
    std::uint32_t rate = 0;  // frames per second as recorded (WAVEFORMATEX nSamplesPerSec)
    std::uint8_t channels = 1;
    // The frames the sample lasts. A WAV whose "data" declares more than the
    // file holds lasts as long as it declares; the frames past the file are
    // silence (WA.exe's DirectSound buffer is as long as "data" says).
    std::size_t frames = 0;
    std::vector<std::int16_t> samples;  // interleaved, at most frames * channels

    // The value of `channel` (0 or 1) at `frame`; silence past the samples
    // the file held. A mono sample has the same value on both channels.
    [[nodiscard]] std::int16_t at(std::size_t frame, std::size_t channel) const;

    friend bool operator==(const Pcm&, const Pcm&) = default;
};

// The frames of a WAV wh-assets read (8-bit samples become (x - 128) * 256),
// lasting as long as its "data" declares, in whole frames.
[[nodiscard]] Pcm pcm_from_wav(const assets::Wav& wav);

}  // namespace wh::audio
