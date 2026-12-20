# SPDX-License-Identifier: GPL-3.0-or-later
add_library(wh-app-core STATIC
    include/wh/app/app.hh
    include/wh/app/command_line.hh
    include/wh/app/game_files.hh
    include/wh/app/hosting_options.hh
    include/wh/app/logging.hh
    include/wh/app/settings.hh
    include/wh/app/version.hh
    src/app.cc
    src/app_sound.cc
    src/app_sound.hh
    src/command_line.cc
    src/controls/control_asked.hh
    src/controls/control_question.cc
    src/controls/control_question.hh
    src/controls/control_rows.cc
    src/controls/control_rows.hh
    src/controls/held_modifiers.hh
    src/frame_pace.cc
    src/frame_pace.hh
    src/game_files.cc
    src/logging.cc
    src/match/match_maps.cc
    src/match/match_maps.hh
    src/match/match_rounds.hh
    src/match/offline_match.cc
    src/match/offline_match.hh
    src/match/replay_maps.cc
    src/match/replay_maps.hh
    src/match/rounds_played.cc
    src/match/rounds_played.hh
    src/minimized_wake.cc
    src/minimized_wake.hh
    src/online/game_schemes.cc
    src/online/game_schemes.hh
    src/online/host_game.cc
    src/online/host_game.hh
    src/online/host_place.hh
    src/online/join_end_text.cc
    src/online/join_end_text.hh
    src/online/join_games.cc
    src/online/join_games.hh
    src/online/joined_game.cc
    src/online/joined_game.hh
    src/online/lobby_game.hh
    src/online/lobby_start.cc
    src/online/lobby_start.hh
    src/online/online_match.cc
    src/online/online_match.hh
    src/online/password_window.hh
    src/online/refusal_text.cc
    src/online/refusal_text.hh
    src/overlays/fallback_notices.cc
    src/overlays/fallback_notices.hh
    src/overlays/match_mark.cc
    src/overlays/match_mark.hh
    src/overlays/shown_page.cc
    src/overlays/shown_page.hh
    src/overlays/simultaneous_hud.cc
    src/overlays/simultaneous_hud.hh
    src/overlays/toast.cc
    src/overlays/toast.hh
    src/pages/add_team_page.cc
    src/pages/add_team_page.hh
    src/pages/controls_page.cc
    src/pages/controls_page.hh
    src/pages/field_text.cc
    src/pages/field_text.hh
    src/pages/hints_page.cc
    src/pages/hints_page.hh
    src/pages/host_game_page.cc
    src/pages/host_game_page.hh
    src/pages/join_game_page.cc
    src/pages/join_game_page.hh
    src/pages/lobby_page.cc
    src/pages/lobby_page.hh
    src/pages/lobby_rounds.cc
    src/pages/lobby_rounds.hh
    src/pages/map_editor_page.cc
    src/pages/map_editor_page.hh
    src/pages/map_files_page.cc
    src/pages/map_files_page.hh
    src/pages/map_files_window.cc
    src/pages/map_files_window.hh
    src/pages/map_library_page.cc
    src/pages/map_library_page.hh
    src/pages/match_map_page.cc
    src/pages/match_map_page.hh
    src/pages/match_setup_page.cc
    src/pages/match_setup_page.hh
    src/pages/replays_page.cc
    src/pages/replays_page.hh
    src/pages/reset_step.hh
    src/pages/round_banner.cc
    src/pages/round_banner.hh
    src/pages/scheme_rules_page.cc
    src/pages/scheme_rules_page.hh
    src/pages/scheme_texts.cc
    src/pages/scheme_texts.hh
    src/pages/scheme_weapons_page.cc
    src/pages/scheme_weapons_page.hh
    src/pages/scheme_window.hh
    src/pages/scheme_window_page.cc
    src/pages/scheme_window_page.hh
    src/pages/sections_page.cc
    src/pages/sections_page.hh
    src/pages/settings_page.cc
    src/pages/settings_page.hh
    src/pages/team_editor_page.cc
    src/pages/team_editor_page.hh
    src/pages/team_steps.cc
    src/pages/team_steps.hh
    src/pages/team_texts.cc
    src/pages/team_texts.hh
    src/pages/update_line.cc
    src/pages/update_line.hh
    src/pages/version_line.cc
    src/pages/version_line.hh
    src/pages/weapon_names.cc
    src/pages/weapon_names.hh
    src/pages/welcome_page.cc
    src/pages/welcome_page.hh
    src/pages/welcome_shown.hh
    src/running_app.cc
    src/running_app.hh
    src/screens/loading_screen.cc
    src/screens/loading_screen.hh
    src/screens/match_exit.cc
    src/screens/match_exit.hh
    src/screens/match_screen.cc
    src/screens/match_screen.hh
    src/screens/match_zoom.cc
    src/screens/match_zoom.hh
    src/screens/menu_screen.cc
    src/screens/menu_screen.hh
    src/screens/menu_world.cc
    src/screens/menu_world.hh
    src/screens/porthole.cc
    src/screens/porthole.hh
    src/screens/screen.hh
    src/screens/screen_request.hh
    src/screens/simultaneous_round_loop.cc
    src/screens/simultaneous_round_loop.hh
    src/screens/stage_place.cc
    src/screens/stage_place.hh
    src/screens/stage_view.cc
    src/screens/stage_view.hh
    src/screens/wheel_notches.cc
    src/screens/wheel_notches.hh
    src/screens/world_picture.cc
    src/screens/world_picture.hh
    src/settings.cc
    src/update/release_json.cc
    src/update/release_json.hh
    src/update/update_check.cc
    src/update/update_check.hh
    src/update/update_url.cc
    src/update/update_url.hh
    src/version.cc
)
target_include_directories(wh-app-core PUBLIC include PRIVATE src)
target_compile_features(wh-app-core PUBLIC cxx_std_23)
target_link_libraries(wh-app-core
    PUBLIC wh-app-game wh-app-network wh-app-sdl wh-app-sound wh-app-wormnet wh-assets wh-controls wh-protocol
    PRIVATE wh-app-menu wh-app-gpu wh-app-rmlui wh-app-steam wh-app-ui wh-app-utils wh-audio
            wh-filesystem wh-match-setup wh-renderer wh-renderer-gpu wh-sim CURL::libcurl cpr::cpr cxxopts::cxxopts
            simdjson::simdjson spdlog::spdlog tomlplusplus::tomlplusplus)
wh_warnings(wh-app-core)
wh_source_groups(wh-app-core)
# build_version(), written on every build. It is added after
# wh_source_groups, whose tree holds only the source folder.
wh_build_version(wh-app-core)

# Copies the menu's fonts, with their licences, and its pages next to
# `target`, where the app opens them (app.cc and menu_screen.cc).
function(wh_app_files target)
    set(folder ${CMAKE_CURRENT_FUNCTION_LIST_DIR})
    wh_rmlui_fonts(${target} ${folder}/fonts/Nunito-Bold.ttf ${folder}/fonts/Nunito-OFL.txt
                   ${folder}/fonts/LilitaOne-Regular.ttf ${folder}/fonts/LilitaOne-OFL.txt
                   ${folder}/fonts/JetBrainsMono-Bold.ttf ${folder}/fonts/JetBrainsMono-OFL.txt)
    wh_rmlui_pages(${target} ${folder}/pages/menu.rcss ${folder}/pages/menu-frame.rml ${folder}/pages/game.rml
                   ${folder}/pages/replays.rml ${folder}/pages/settings-general.rml
                   ${folder}/pages/settings-display.rml ${folder}/pages/settings-match.rml
                   ${folder}/pages/settings-sound.rml ${folder}/pages/settings-controls.rml ${folder}/pages/toast.rcss
                   ${folder}/pages/kind-local.png ${folder}/pages/kind-wormnet.png ${folder}/pages/kind-steam.png
                   ${folder}/pages/toast.rml ${folder}/pages/match-mark.rml ${folder}/pages/match-mark.rcss
                   ${folder}/pages/simultaneous-hud.rml ${folder}/pages/simultaneous-hud.rcss
                   ${folder}/pages/please-wait.rml ${folder}/pages/please-wait.rcss
                   ${folder}/pages/loading-spinner.rml ${folder}/pages/loading-spinner.rcss ${folder}/pages/spinner.rcss
                   ${folder}/pages/welcome.rml ${folder}/pages/match-setup.rml
                   ${folder}/pages/add-team.rml ${folder}/pages/team-editor.rml
                   ${folder}/pages/teams.rml ${folder}/pages/scheme-rules.rml ${folder}/pages/map-editor.rml
                   ${folder}/pages/map-library.rml
                   ${folder}/pages/scheme-weapons.rml ${folder}/pages/join-game.rml
                   ${folder}/pages/host-game.rml ${folder}/pages/lobby.rml)
endfunction()

add_executable(wormhead main.cc)
target_link_libraries(wormhead PRIVATE wh-app-core wh-app-game wh-app-network wh-app-sdl wh-app-steam wh-app-utils
                                       wh-app-wormnet wh-controls wh-filesystem wh-match-setup wh-protocol
                                       spdlog::spdlog)
wh_warnings(wormhead)
wh_source_groups(wormhead)
wh_app_files(wormhead)
# On Windows the executable carries the icon and the version (wormhead.rc.in). The resource
# file is made in the build folder, with the icon's full path written in. It
# is added after wh_source_groups, whose tree holds only the source folder.
if(WIN32)
    cmake_path(SET WH_APP_ICON NORMALIZE ${CMAKE_CURRENT_SOURCE_DIR}/../../../branding/wormhead.ico)
    # The file's version is four numbers, the last always 0.
    string(REPLACE "." "," WH_APP_FILE_VERSION "${WH_VERSION},0")
    set(resource_file ${CMAKE_CURRENT_BINARY_DIR}/wormhead.rc)
    configure_file(wormhead.rc.in ${resource_file} @ONLY)
    target_sources(wormhead PRIVATE ${resource_file})
    set_source_files_properties(${resource_file} PROPERTIES OBJECT_DEPENDS ${WH_APP_ICON})
    source_group(Resources FILES ${resource_file})
    # A Release build opens no console window behind the game. Debug keeps the
    # console, where its log is read. The app still starts in main, through
    # the C runtime's entry point, so redirected output still works.
    set_target_properties(wormhead PROPERTIES WIN32_EXECUTABLE "$<CONFIG:Release>")
    if(MSVC)
        target_link_options(wormhead PRIVATE "$<$<CONFIG:Release>:/ENTRY:mainCRTStartup>")
    endif()
endif()
# Setting up a match keeps about half a megabyte on the stack. Windows gives
# the main thread 1 MB and Linux 8 MB, and the tests run with 8 MB.
if(MSVC)
    target_link_options(wormhead PRIVATE /STACK:8388608)
endif()
