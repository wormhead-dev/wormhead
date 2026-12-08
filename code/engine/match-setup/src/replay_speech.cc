// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/replay_speech.hh>

#include <wh/assets/sound/speech_banks.hh>

#include <string>
#include <string_view>
#include <utility>

namespace wh::match_setup {

SpeechPlaces speech_places(const protocol::wagame::Header& header, const FolderExists& exists,
                           std::string_view default_bank) {
    const assets::SpeechBankPlace fallback{.base = std::string(assets::DATA_SPEECH_BASE),
                                           .bank = std::string(default_bank)};
    SpeechPlaces places{.teams = {}, .common = fallback};

    for (const auto& team : header.teams) {
        if (!team) {
            continue;
        }

        assets::SpeechBankPlace place =
            assets::team_speech_place(team->speech_from_data_root != 0, team->speech_bank.bytes);

        if (!exists(place.base + "\\" + place.bank)) {
            place = fallback;
        }

        places.teams.push_back(std::move(place));
    }

    return places;
}

}  // namespace wh::match_setup
