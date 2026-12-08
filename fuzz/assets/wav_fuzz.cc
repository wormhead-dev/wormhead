// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets::read_wav. Every input goes through the
// three readers; a WAV that reads has its samples inside the input and no
// more of them than its "data" declares, and converts to 16-bit samples.
#include <wh/assets/sound/wav.hh>

#include <cstdint>
#include <exception>
#include <span>

namespace assets = wh::assets;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);

    for (const auto reader : {assets::WavReader::MATCH, assets::WavReader::FRONTEND, assets::WavReader::STREAM}) {
        const auto wav = assets::read_wav(input, reader);
        if (!wav) {
            continue;
        }

        require(wav->data_offset <= input.size());
        require(wav->samples.size() <= input.size() - wav->data_offset);
        require(wav->samples.empty() || wav->samples.data() == input.data() + wav->data_offset);
        require(wav->samples.size() <= wav->data_size);
        require(wav->format.format_tag == 1);

        if (reader == assets::WavReader::FRONTEND) {
            require(wav->samples.size() == wav->data_size);
        }

        if (reader == assets::WavReader::STREAM) {
            require(wav->data_size >= assets::STREAM_UNPLAYED_TAIL);
        }

        const auto samples = assets::pcm16_samples(*wav);

        if (wav->format.bits_per_sample == 8) {
            require(samples.size() == wav->samples.size());
        } else if (wav->format.bits_per_sample == 16) {
            require(samples.size() == wav->samples.size() / 2);
        }
    }

    return 0;
}
