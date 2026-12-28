# SPDX-License-Identifier: GPL-3.0-or-later
# What the app does on WormNET and the local network: wh-protocol's
# conversations, carried by wh-app-network's sockets.
add_library(wh-app-wormnet STATIC
    include/wh/wormnet/game_list.hh
    include/wh/wormnet/hosted_game.hh
    include/wh/wormnet/listed_game.hh
    include/wh/wormnet/lobby/hosted_lobby.hh
    include/wh/wormnet/lobby/joined_lobby.hh
    include/wh/wormnet/lobby/lobby_refusal.hh
    include/wh/wormnet/lobby/lobby_round.hh
    include/wh/wormnet/lobby/lobby_rows.hh
    include/wh/wormnet/lobby/lobby_start.hh
    include/wh/wormnet/server/listed_room.hh
    src/game_list.cc
    src/hosted_game.cc
    src/lan_games.cc
    src/lan_games.hh
    src/lan_record.cc
    src/lan_record.hh
    src/leaving_streams.cc
    src/leaving_streams.hh
    src/lobby/hosted_lobby.cc
    src/lobby/hosted_round.cc
    src/lobby/hosted_round.hh
    src/lobby/joined_lobby.cc
    src/lobby/lobby_view.cc
    src/lobby/lobby_view.hh
    src/lobby/round_choices.cc
    src/lobby/round_choices.hh
    src/lobby/round_link.cc
    src/lobby/round_link.hh
    src/server/http_fetch.cc
    src/server/http_fetch.hh
    src/server/proxy_link.cc
    src/server/proxy_link.hh
    src/server/server_games.cc
    src/server/server_games.hh
    src/server/server_listing.cc
    src/server/server_listing.hh
    src/wire_text.cc
    src/wire_text.hh
)
target_include_directories(wh-app-wormnet PUBLIC include PRIVATE src)
target_compile_features(wh-app-wormnet PUBLIC cxx_std_23)
target_link_libraries(wh-app-wormnet PUBLIC wh-app-network wh-protocol wh-match-setup PRIVATE wh-app-utils)
wh_warnings(wh-app-wormnet)
wh_source_groups(wh-app-wormnet)
