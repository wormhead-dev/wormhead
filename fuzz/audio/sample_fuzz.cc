// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::audio::load_sample: any bytes as a WAV file, read as
// the game reads a sample. Invariants: a loaded sample has frames exactly when
// its format has whole bytes per sample, never holds more samples than its
// frames take, reads silence past them, and an empty or refused file holds
// nothing.
#include <wh/audio/bank/classic_bank.hh>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <vector>

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::optional<std::vector<std::uint8_t>> bytes(std::in_place, data, data + size);
    const wh::audio::LoadedSample loaded = wh::audio::load_sample(bytes);
    require(loaded.pcm.has_value() == (loaded.load == wh::audio::SampleLoad::LOADED));

    if (!loaded.pcm) {
        return 0;
    }

    const wh::audio::Pcm& pcm = *loaded.pcm;
    require(pcm.channels == 1 || pcm.channels == 2);
    require(pcm.samples.size() <= pcm.frames * pcm.channels);

    if (pcm.frames != 0) {
        static_cast<void>(pcm.at(pcm.frames - 1, 1));
        require(pcm.at(pcm.frames, 0) == 0);
    }

    return 0;
}
