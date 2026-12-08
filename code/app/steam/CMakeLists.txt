# SPDX-License-Identifier: GPL-3.0-or-later
add_library(wh-app-steam STATIC
    include/wh/steam/app_folders.hh
    include/wh/steam/install_folders.hh
    src/app_folders.cc
    src/install_folders.cc
    src/vdf.cc
    src/vdf.hh
)
target_include_directories(wh-app-steam PUBLIC include PRIVATE src)
target_compile_features(wh-app-steam PUBLIC cxx_std_23)
target_link_libraries(wh-app-steam PRIVATE wh-app-utils spdlog::spdlog)
# Steam's folder is in the registry on Windows, under the home folder elsewhere.
if(WIN32)
    target_link_libraries(wh-app-steam PRIVATE wh-app-windows)
else()
    target_link_libraries(wh-app-steam PRIVATE wh-app-sdl)
endif()
wh_warnings(wh-app-steam)
wh_source_groups(wh-app-steam)
