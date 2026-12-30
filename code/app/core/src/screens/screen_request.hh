// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace wh::app {

// What a screen asks of the app, past the screen itself.
enum class ScreenRequest : std::uint8_t {
    NONE,
    QUIT,
    // The system's folder dialog, to choose the game's folder.
    CHOOSE_GAME_FOLDER,
    ENTER_FULLSCREEN,
    LEAVE_FULLSCREEN,
    // The folder the Welcome page shows, as WA's folder.
    USE_FOUND_FOLDER,
    // The saved teams, for Add a team as it opens (MenuScreen::list_saved_teams).
    LIST_SAVED_TEAMS,
    // The Team editor's team, saved in the game folder's team file
    // (MenuScreen::team_edit, then MenuScreen::team_saved).
    SAVE_TEAM,
    // A new team for the Team editor, as the game's editor starts one
    // (MenuScreen::edit_new_team).
    NEW_TEAM,
    // The Team editor's team deleted from the game folder's team file
    // (MenuScreen::team_edit, then MenuScreen::team_deleted or
    // MenuScreen::team_kept).
    DELETE_TEAM,
    // Random names for the Team editor's worms that asked for them
    // (MenuScreen::give_random_names).
    RANDOM_NAMES,
    // The scheme stepped, through the built-ins and the player's scheme
    // files the app reads (MenuScreen::step_scheme).
    STEP_SCHEME,
    // The scheme saved as the name its window asks for
    // (MenuScreen::scheme_save, then ask_save_over or scheme_saved).
    SAVE_SCHEME,
    // The scheme's file deleted (MenuScreen::scheme_deleted).
    DELETE_SCHEME,
    // A new random map for the match (MenuScreen::new_map), or over the
    // lobby for the game hosted (HostGame::choose_own_map).
    NEW_MAP,
    // A new map of the Map editor's shape, from new seeds
    // (MenuScreen::roll_map); a Shopper map is then made while the frames go
    // on (MenuScreen::shopper_map_made).
    ROLL_MAP,
    // The seed of the map the Map library asked to choose
    // (MenuScreen::library_pick, then choose_library_map).
    PICK_LIBRARY_MAP,
    // The Map editor's map over the lobby, for the game hosted
    // (MenuScreen::used_map, then HostGame::choose_own_map).
    USE_LOBBY_MAP,
    // The lobby's scheme edited on the scheme's rules or weapons page
    // (MenuScreen::lobby_scheme, then HostGame::set_scheme).
    CHANGE_LOBBY_SCHEME,
    // The rows of the folder the Map editor's saved maps window shows
    // (MenuScreen::map_files, then show_saved_maps).
    LIST_SAVED_MAPS,
    // The pictures in User\Import, for the window's Import
    // (MenuScreen::show_import_pictures).
    LIST_IMPORT_PICTURES,
    // The saved map the window asks for, loaded into the editor
    // (MenuScreen::saved_map_loaded).
    LOAD_SAVED_MAP,
    // The editor's map saved as the name the window asks for
    // (MenuScreen::ask_save_map_over or map_saved).
    SAVE_MAP,
    // The saved map the window asks of, deleted
    // (MenuScreen::saved_map_deleted, then the rows listed again).
    DELETE_SAVED_MAP,
    // The player the host's lobby asked to send away
    // (MenuScreen::take_player_removed).
    REMOVE_PLAYER,
    // The match Match setup chose, played on this machine
    // (MenuScreen::choices).
    START_MATCH,
};

}  // namespace wh::app
