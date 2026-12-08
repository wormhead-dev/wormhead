// SPDX-License-Identifier: GPL-3.0-or-later
// wh::sound::FrontendBank -- the samples Worms Armageddon's front end loads
// as it starts, the ones the menu plays, each under its place among them
// (wh-assets' frontend_sample_files) as its sample id. A match's sounds are
// another bank's.
#pragma once

#include <wh/audio/bank/classic_bank.hh>
#include <wh/audio/bank/pcm.hh>
#include <wh/audio/bank/sound_bank.hh>
#include <wh/ids/sound.hh>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>

namespace wh::sound {

class FrontendBank final : public audio::SoundBank {
public:
    // Reads the start-up sample at `entry` from the game's files, as the
    // front end reads a WAV. Whether it was read: not a file that is
    // missing, one that is no such WAV, or a place past the samples.
    bool load(const audio::FileSource& files, std::size_t entry);

    // Reads `wav` as the front end reads a WAV, under `sample`, over what
    // the bank held there. Whether it was read.
    bool load_wav(std::span<const std::uint8_t> wav, audio::SampleId sample);

    // No sound of a match is the front end's.
    [[nodiscard]] std::optional<audio::SampleId> resolve(const ids::Sound& sound) const override;
    [[nodiscard]] const audio::Pcm* pcm(audio::SampleId sample) const override;

private:
    std::map<audio::SampleId, audio::Pcm> samples_;
};

}  // namespace wh::sound
