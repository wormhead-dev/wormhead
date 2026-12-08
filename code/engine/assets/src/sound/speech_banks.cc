// SPDX-License-Identifier: GPL-3.0-or-later
// The teams' speech banks, each bank's lines and each line's sample.
#include <wh/assets/sound/speech_banks.hh>

#include <wh/assets/sound/sound_tables.hh>

#include <algorithm>
#include <format>
#include <iterator>
#include <ranges>
#include <utility>

namespace wh::assets {

namespace {

constexpr std::size_t MAX_BASE_CHARACTERS = 128;
constexpr std::size_t MAX_BANK_CHARACTERS = 64;

class SpeechLoader {
public:
    SpeechLoader(const SampleLoader& load, const LoadStep& step) : load_(load), step_(step) {}

    // A line's sample: a key loaded before is reused, a new file takes the
    // next number when it loads. Either is a step of the loading.
    bool load_sample(std::size_t team, SpeechCategory category, const SpeechBankPlace& place, std::string_view name) {
        const std::string key = std::format("{}\\{}.wav", place.bank, name);
        const std::string path = std::format("{}\\{}", place.base, key);
        auto& slot = speech_.sample_ids[team][std::to_underlying(category)];
        const auto loaded = std::ranges::find(speech_.samples, key, &SpeechSample::key);
        if (loaded != speech_.samples.end()) {
            slot = loaded->id;
            settled();
            return true;
        }

        const auto id = static_cast<std::uint16_t>(FIRST_SPEECH_SAMPLE_ID + speech_.samples.size());
        if (!load_(path, id)) {
            return false;
        }

        slot = id;
        speech_.samples.push_back({.id = id, .key = key.substr(0, SPEECH_KEY_CHARACTERS), .path = path});
        settled();
        return true;
    }

    // One team's bank
    void load_bank(std::size_t team, const SpeechBankPlace& place, const SpeechBankPlace& common) {
        const auto files = speech_files();
        const auto same_category = [&](std::size_t index) {
            return index + 1 < files.size() && files[index + 1].category == files[index].category;
        };

        for (std::size_t index = 0; index < files.size(); ++index) {
            const SpeechFile& file = files[index];
            if (load_sample(team, file.category, place, file.name)) {
                while (same_category(index)) {
                    ++index;
                }
            } else if (!same_category(index)) {
                // The last alternative failed: its name in the common bank.
                load_sample(team, file.category, common, file.name);
            }
        }
    }

    TeamSpeech take() { return std::move(speech_); }

    TeamSpeech& speech() { return speech_; }

private:
    void settled() const {
        if (step_) {
            step_();
        }
    }

    const SampleLoader& load_;
    const LoadStep& step_;
    TeamSpeech speech_;
};

bool too_long(const SpeechBankPlace& place) {
    return place.base.size() > MAX_BASE_CHARACTERS || place.bank.size() > MAX_BANK_CHARACTERS;
}

}  // namespace

std::expected<TeamSpeech, SpeechBankError> load_team_speech(std::span<const SpeechBankPlace> teams,
                                                            const SpeechBankPlace& common, const SampleLoader& load,
                                                            const LoadStep& step) {
    if (teams.size() > MAX_SPEECH_TEAMS) {
        return std::unexpected(SpeechBankError::TOO_MANY_TEAMS);
    }

    if (too_long(common) || std::ranges::any_of(teams, too_long)) {
        return std::unexpected(SpeechBankError::NAME_TOO_LONG);
    }

    SpeechLoader loader(load, step);
    loader.speech().sample_ids.assign(teams.size(), {});

    for (std::size_t team = 0; team < teams.size(); ++team) {
        loader.load_bank(team, teams[team], common);
    }

    return loader.take();
}

SpeechBankPlace team_speech_place(bool built_in, std::span<const std::uint8_t> bank) {
    SpeechBankPlace place{.base = std::string(built_in ? DATA_SPEECH_BASE : USER_SPEECH_BASE), .bank = {}};
    std::ranges::transform(bank | std::views::take_while([](std::uint8_t byte) { return byte != 0; }),
                           std::back_inserter(place.bank), [](std::uint8_t byte) { return static_cast<char>(byte); });
    return place;
}

}  // namespace wh::assets
