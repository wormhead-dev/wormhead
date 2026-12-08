// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/team_speech.hh>

#include <wh/assets/sound/sound_tables.hh>
#include <wh/assets/sound/speech_banks.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace wh::match_setup {

namespace {

// The bank a crate's pickup compares with (eight bytes with its 0).
constexpr std::string_view RUSSIAN = "Russian";

// The bank of the country of `team`'s player, from the country as the player's
// choice stores it; a slot with no player reads as country 0.
std::string_view player_bank(const sim::setup::MatchRequest& request, const sim::setup::TeamChoice& team) {
    std::uint32_t speech_country = 0;
    if (team.player >= 0 && std::cmp_less(team.player, request.players.size())) {
        if (const auto& player = request.players.at(static_cast<std::size_t>(team.player))) {
            speech_country = player->speech_country;
        }
    }

    // A country past the int's range is past the table too.
    return assets::default_speech_bank(static_cast<std::int32_t>(speech_country));
}

}  // namespace

SpeechPlaces speech_places(const sim::setup::MatchRequest& request, const filesystem::GameFolder& folder) {
    const std::string base(assets::DATA_SPEECH_BASE);
    const assets::SpeechBankPlace common{.base = base,
                                         .bank = std::string(assets::default_speech_bank(PLAYER_COUNTRY))};
    // Whether any player is named, as the match setup reads it.
    const bool players_named =
        std::ranges::any_of(request.players, [](const auto& player) { return player.has_value(); });
    SpeechPlaces places{.teams = {}, .common = common};
    for (const auto& team : request.teams) {
        if (!team) {
            continue;
        }

        assets::SpeechBankPlace place = assets::team_speech_place(team->speech_from_data_root, team->speech_bank);
        if (!folder.has_folder(place.base + "\\" + place.bank)) {
            place = players_named
                        ? assets::SpeechBankPlace{.base = base, .bank = std::string(player_bank(request, *team))}
                        : common;
        }

        places.teams.push_back(std::move(place));
    }

    return places;
}

std::array<bool, 6> russian_speech(const sim::setup::MatchRequest& request, const filesystem::GameFolder& folder) {
    std::array<bool, 6> russian_teams{};
    std::size_t roster_index = 0;
    for (const assets::SpeechBankPlace& place : speech_places(request, folder).teams) {
        russian_teams.at(roster_index++) = place.bank == RUSSIAN;
    }

    return russian_teams;
}

}  // namespace wh::match_setup
