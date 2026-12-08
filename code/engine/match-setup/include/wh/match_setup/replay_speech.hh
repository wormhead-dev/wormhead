// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup's replay speech -- where a replay's teams' speech banks are,
// as the match setup sets the match's speech places
// (docs/formats/assets/sounds.md, "team speech"): a team marked as having a
// built-in bank reads it from "Data\user\speech\<bank>", any other from
// "user\speech\<bank>" in the game folder; when that folder does not exist the
// team takes the default bank from "Data\user\speech". The common bank, the
// fallback for a line a team's bank lacks, is the default bank there too.
#pragma once

#include <wh/match_setup/team_speech.hh>
#include <wh/protocol/wagame_header.hh>

#include <functional>
#include <string_view>

namespace wh::match_setup {

// The default speech bank for a player whose country picks English, the
// replay's own players' countries being out of reach.
inline constexpr std::string_view DEFAULT_SPEECH_BANK = "English";

// Whether a folder of the game's exists, by its path from the game folder
// ("Data\user\speech\English").
using FolderExists = std::function<bool(std::string_view relative)>;

// The places' teams are the header's teams, in order.
[[nodiscard]] SpeechPlaces speech_places(const protocol::wagame::Header& header, const FolderExists& exists,
                                         std::string_view default_bank = DEFAULT_SPEECH_BANK);

}  // namespace wh::match_setup
