# SPDX-License-Identifier: GPL-3.0-or-later
# The interface's input, named by the interface, SDL's events turned into
# it, and the sounds it asks for. Neither RmlUi nor wh-controls: the pages'
# library (wh-app-rmlui) reads it, and the game has its own (wh-app-game).
add_library(wh-app-ui STATIC
    include/wh/ui/input.hh
    include/wh/ui/sound.hh
    include/wh/ui/ui_input.hh
    src/sound.cc
    src/ui_input.cc
)
target_include_directories(wh-app-ui PUBLIC include)
target_compile_features(wh-app-ui PUBLIC cxx_std_23)
target_link_libraries(wh-app-ui PUBLIC wh-app-sdl)
wh_warnings(wh-app-ui)
wh_source_groups(wh-app-ui)
