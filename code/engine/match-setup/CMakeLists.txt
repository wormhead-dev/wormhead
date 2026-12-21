# SPDX-License-Identifier: GPL-3.0-or-later
# wh-match-setup: the game's files, read from the game folder (wh-filesystem),
# and a replay's header and map block (wh-protocol), into the inputs wh-sim's
# setup takes (docs/design/setup.md, section 4.9).
add_library(wh-match-setup STATIC
    include/wh/match_setup/game_data_loader.hh
    include/wh/match_setup/game_schemes.hh
    include/wh/match_setup/live_request.hh
    include/wh/match_setup/match_land.hh
    include/wh/match_setup/match_setup.hh
    include/wh/match_setup/online_request.hh
    include/wh/match_setup/quick_options.hh
    include/wh/match_setup/replay_map.hh
    include/wh/match_setup/replay_request.hh
    include/wh/match_setup/replay_speech.hh
    include/wh/match_setup/scheme_rules.hh
    include/wh/match_setup/scheme_weapons.hh
    include/wh/match_setup/team_speech.hh
    include/wh/match_setup/wormhead_rules.hh
    src/control_steps.cc
    src/control_steps.hh
    src/game_data_loader.cc
    src/game_schemes.cc
    src/live_request.cc
    src/match_land.cc
    src/match_setup.cc
    src/online_request.cc
    src/quick_options.cc
    src/replay_map.cc
    src/replay_request.cc
    src/replay_speech.cc
    src/rule_bytes.hh
    src/scheme_rules.cc
    src/scheme_weapons.cc
    src/team_speech.cc
    src/wormhead_apply.hh
    src/wormhead_rules.cc
)
target_include_directories(wh-match-setup PUBLIC include PRIVATE src)
target_compile_features(wh-match-setup PUBLIC cxx_std_23)
target_link_libraries(wh-match-setup PUBLIC wh-sim wh-assets wh-filesystem wh-protocol)
wh_warnings(wh-match-setup)
wh_source_groups(wh-match-setup)
