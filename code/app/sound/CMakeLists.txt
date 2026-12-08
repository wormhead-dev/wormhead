# SPDX-License-Identifier: GPL-3.0-or-later
# What the app plays: the menu's sounds and a match's, from the game's own
# files, mixed by wh-audio. Plain C++, neither SDL nor RmlUi: the app's audio
# stream (wh-app-sdl) pulls the frames.
add_library(wh-app-sound STATIC
    include/wh/sound/frontend_bank.hh
    include/wh/sound/locked_mixer.hh
    include/wh/sound/match_sound.hh
    include/wh/sound/menu_sound.hh
    include/wh/sound/sound_rate.hh
    include/wh/sound/volume.hh
    src/frontend_bank.cc
    src/locked_mixer.cc
    src/match_sound.cc
    src/menu_sound.cc
)
target_include_directories(wh-app-sound PUBLIC include)
target_compile_features(wh-app-sound PUBLIC cxx_std_23)
target_link_libraries(wh-app-sound PUBLIC wh-audio wh-assets wh-ids wh-sim PRIVATE wh-math)
wh_warnings(wh-app-sound)
wh_source_groups(wh-app-sound)
