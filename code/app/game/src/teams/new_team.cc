// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/teams/new_team.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/assets/sound/sound_tables.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/team_flags.hh>
#include <wh/match_setup/team_speech.hh>

#include <cstdint>

namespace wh::game {

namespace {

constexpr std::uint8_t BUILT_IN = 1;

}  // namespace

assets::Team new_team(const filesystem::GameFolder& folder) {
    assets::Team team;
    team.speech_bank = assets::make_team_path(assets::default_speech_bank(match_setup::PLAYER_COUNTRY));
    team.speech_bank_built_in = BUILT_IN;
    team.fanfare = assets::make_team_path(assets::default_fanfare(match_setup::PLAYER_COUNTRY));
    team.fanfare_built_in = BUILT_IN;
    team.flag_file = assets::make_team_path(DEFAULT_FLAG);
    team.flag_built_in = BUILT_IN;
    if (const auto bytes = folder.read(flag_file(team))) {
        if (const auto read = assets::read_flag_picture(*bytes)) {
            team.flag = read->picture;
        }
    }

    return team;
}

}  // namespace wh::game
