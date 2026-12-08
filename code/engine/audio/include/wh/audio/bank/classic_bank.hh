// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::ClassicBank -- WA.exe 3.8.1's own match sounds: the 126 effects
// under data\wav\Effects, loaded as a match starts, and each team's speech
// bank with WA.exe's fallbacks and numbering (through wh-assets'
// load_team_speech), each file read as the game reads a sample.
//
// The files come from the caller, by WA.exe's own relative path with
// backslashes ("data\wav\Effects\Explosion1.wav"), so the bank needs no file
// system; the caller resolves the path without regard to case, as Windows
// does for WA.exe.
#pragma once

#include <wh/assets/load_step.hh>
#include <wh/assets/sound/speech_banks.hh>
#include <wh/audio/bank/sound_bank.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace wh::audio {

// A file of the game folder by WA.exe's relative path, folders split at '\'
// ("DATA\Streams\ingame-04-battlezone.wav"): its bytes, or nothing when it
// cannot be opened. The source finds the path on the disk: its separators,
// and its names in any case, as Windows matches them.
using FileSource = std::function<std::optional<std::vector<std::uint8_t>>(std::string_view path)>;

// What the game makes of a sample file.
enum class SampleLoad : std::uint8_t {
    LOADED,   // returns 1 and holds the sample
    EMPTY,    // returns 1 and holds nothing: a RIFF WAVE without "data" (it never plays)
    REFUSED,  // returns 0: no file, not a WAV it reads, or a format DirectSound refuses
};

// The game's verdict on `bytes` as a sample (nothing: the file did not
// open), and the frames when it holds the sample.
struct LoadedSample {
    SampleLoad load = SampleLoad::REFUSED;
    std::optional<Pcm> pcm;
};

[[nodiscard]] LoadedSample load_sample(const std::optional<std::vector<std::uint8_t>>& bytes);

class ClassicBank final : public SoundBank {
public:
    // Loads the effects, then the speech of `teams` (at most six, WA.exe's
    // order) with `common` as the fallback bank. Fails only as
    // load_team_speech does (too many teams, a name too long); a missing or
    // unreadable file is a silent sound, as in WA.exe. `step` is called after
    // each effect, whether it loaded or not, and for each line of speech
    // settled (load_team_speech), as the loading screen counts them.
    [[nodiscard]] static std::expected<ClassicBank, assets::SpeechBankError> load(
        const FileSource& files, std::span<const assets::SpeechBankPlace> teams, const assets::SpeechBankPlace& common,
        const assets::LoadStep& step = {});

    [[nodiscard]] std::optional<SampleId> resolve(const ids::Sound& sound) const override;
    [[nodiscard]] const Pcm* pcm(SampleId sample) const override;

    // The speech sample numbers as WA.exe numbers them: per team, per
    // category, 0 for a silent line.
    [[nodiscard]] const assets::TeamSpeech& speech() const { return speech_; }

private:
    ClassicBank() = default;

    std::vector<std::optional<Pcm>> samples_;  // by SampleId, 0..max_sample_id
    assets::TeamSpeech speech_;
};

}  // namespace wh::audio
