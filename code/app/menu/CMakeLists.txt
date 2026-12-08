# SPDX-License-Identifier: GPL-3.0-or-later
# The menu's state and what its pages ask of it, in plain C++: neither RmlUi
# nor SDL. wh-app-core's MenuScreen keeps it and shows its pages.
add_library(wh-app-menu STATIC
    include/wh/menu/menu.hh
    include/wh/menu/menu_action.hh
    include/wh/menu/menu_page.hh
    src/menu.cc
    src/menu_action.cc
    src/menu_page.cc
)
target_include_directories(wh-app-menu PUBLIC include)
target_compile_features(wh-app-menu PUBLIC cxx_std_23)
wh_warnings(wh-app-menu)
wh_source_groups(wh-app-menu)
