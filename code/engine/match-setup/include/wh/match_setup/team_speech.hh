// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup's team speech -- where the match setup leaves each team's
// speech bank, outside the settings block wh-sim models. The bank is the
// team's own when its folder is there (Data\user\speech for a built-in bank,
// user\speech for any other). When it is not, a match with no players named
// (offline, a recording of one too) gives the team the default bank, the
// player's country's; one with players (online) gives it the bank of its own
// player's country, as the request names it. The match's sounds load the lines
// from there, and a crate's pickup asks whether a team speaks Russian.
#pragma once

#include <wh/assets/sound/speech_banks.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/sim/setup/match_request.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::match_setup {

// The player's country, whose bank is the default one. WORMHEAD doesn't ask
// for a country yet: none, whose bank is English.
inline constexpr std::int32_t PLAYER_COUNTRY = 0;

struct SpeechPlaces {
    // The teams that are there, in their slots' order.
    std::vector<assets::SpeechBankPlace> teams;
    // The bank of the lines a team's lacks: the default bank in
    // Data\user\speech.
    assets::SpeechBankPlace common;
};

[[nodiscard]] SpeechPlaces speech_places(const sim::setup::MatchRequest& request, const filesystem::GameFolder& folder);

// By the roster's order: the request's teams that are there, in their slots'
// order.
[[nodiscard]] std::array<bool, 6> russian_speech(const sim::setup::MatchRequest& request,
                                                 const filesystem::GameFolder& folder);

}  // namespace wh::match_setup
