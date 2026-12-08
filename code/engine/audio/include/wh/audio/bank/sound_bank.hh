// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::SoundBank -- what a sound the match asks for sounds like: the
// sample a Sound resolves to and that sample's frames. The classic bank
// (classic_bank.hh) is WA.exe's own files; another bank (better recordings, a
// modded voice set) is another implementation, with nothing above it changed.
#pragma once

#include <wh/audio/bank/pcm.hh>
#include <wh/ids/sound.hh>

#include <cstdint>
#include <optional>

namespace wh::audio {

// A bank's number for a sample. The classic bank keeps WA.exe's: effects at
// their EffectSample value, team speech from 127 in load order, at most 499.
using SampleId = std::uint16_t;

class SoundBank {
public:
    virtual ~SoundBank() = default;

    // The sample `sound` plays, or nothing when the bank has no sample for
    // it (a line the team's bank lacks and the common bank too).
    [[nodiscard]] virtual std::optional<SampleId> resolve(const ids::Sound& sound) const = 0;

    // The frames of `sample`, or null for a sample the bank does not hold
    // (never loaded, or a file WA.exe counts as loaded that has no data).
    [[nodiscard]] virtual const Pcm* pcm(SampleId sample) const = 0;

protected:
    SoundBank() = default;
    SoundBank(const SoundBank&) = default;
    SoundBank(SoundBank&&) = default;
    SoundBank& operator=(const SoundBank&) = default;
    SoundBank& operator=(SoundBank&&) = default;
};

}  // namespace wh::audio
