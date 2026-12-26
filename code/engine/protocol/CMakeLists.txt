# SPDX-License-Identifier: GPL-3.0-or-later
# wh-protocol: WA.exe 3.8.1's network and replay formats as pure byte
# functions. Only wh-ids (header-only, for the logic versions' modes) from this
# project, no Windows headers in the public API, no global state.
add_library(wh-protocol STATIC
    include/wh/protocol/bytes.hh
    include/wh/protocol/commands.hh
    include/wh/protocol/framing.hh
    include/wh/protocol/lan/discovery.hh
    include/wh/protocol/lobby/chat_box.hh
    include/wh/protocol/lobby/client.hh
    include/wh/protocol/lobby/host.hh
    include/wh/protocol/lobby/messages.hh
    include/wh/protocol/lobby/round_over.hh
    include/wh/protocol/lobby/version_info.hh
    include/wh/protocol/lzss.hh
    include/wh/protocol/sha256.hh
    include/wh/protocol/session/block_queue.hh
    include/wh/protocol/session/packet.hh
    include/wh/protocol/session/round_exchange.hh
    include/wh/protocol/session/round_messages.hh
    include/wh/protocol/session/session.hh
    include/wh/protocol/session/stream_link.hh
    include/wh/protocol/wagame.hh
    include/wh/protocol/wagame_header.hh
    include/wh/protocol/wormnat/control.hh
    include/wh/protocol/wormnet/browse.hh
    include/wh/protocol/wormnet/host_address.hh
    include/wh/protocol/wormnet/http.hh
    include/wh/protocol/wormnet/irc.hh
    include/wh/protocol/wormnet/listing.hh
    include/wh/protocol/wormnet/page.hh
    src/commands.cc
    src/framing.cc
    src/lan/discovery.cc
    src/lobby/chat_box.cc
    src/lobby/client.cc
    src/lobby/host.cc
    src/lobby/messages.cc
    src/lobby/version_info.cc
    src/lzss.cc
    src/sha256.cc
    src/session/block_queue.cc
    src/session/packet.cc
    src/session/round_exchange.cc
    src/session/round_messages.cc
    src/session/session.cc
    src/session/stream_link.cc
    src/wagame.cc
    src/wagame_header.cc
    src/wormnat/control.cc
    src/wormnet/browse.cc
    src/wormnet/host_address.cc
    src/wormnet/http.cc
    src/wormnet/irc.cc
    src/wormnet/listing.cc
    src/wormnet/page.cc
    src/wormnet/text.hh
)
target_include_directories(wh-protocol PUBLIC include PRIVATE src)
target_link_libraries(wh-protocol PRIVATE wh-ids)
target_compile_features(wh-protocol PUBLIC cxx_std_23)
wh_warnings(wh-protocol)
wh_source_groups(wh-protocol)

if(WH_FUZZ)
    return()
endif()

# Checks every .WAgame in a directory, header chunk included (run it on the
# game's User/Games folder and on the replay dataset).
add_executable(wh-protocol-wagame-dataset tools/wagame_dataset.cc)
target_link_libraries(wh-protocol-wagame-dataset PRIVATE wh-protocol)
wh_warnings(wh-protocol-wagame-dataset)
wh_source_groups(wh-protocol-wagame-dataset)
