# SPDX-License-Identifier: GPL-3.0-or-later
# wh-app-wormnet-test-support: a WormNET, a WormNAT2 proxy and a local network
# host of a test's own on this machine, for the tests that read the games to
# join and host one, included as <support/fake_wormnet.hh>,
# <support/fake_wormnat.hh> and <support/fake_lan_host.hh>; a player who
# joins a hosted game, <support/lobby_player.hh>; a host the test plays
# message by message, <support/scripted_host.hh>; and this machine's
# addresses as a test names them, <support/looked_up.hh>; and a test's end
# of a loopback connection that answers at once, <support/quick_loopback.hh>.
# A library of its own beside wh-test-support, because it links
# wh-app-network.
add_library(wh-app-wormnet-test-support STATIC
    include/support/fake_lan_host.hh
    include/support/fake_wormnat.hh
    include/support/fake_wormnet.hh
    include/support/lobby_player.hh
    include/support/looked_up.hh
    include/support/loopback_ports.hh
    include/support/quick_loopback.hh
    include/support/scripted_host.hh
    src/quick_loopback.cc
)
target_include_directories(wh-app-wormnet-test-support PUBLIC include)
target_link_libraries(wh-app-wormnet-test-support PUBLIC wh-app-network wh-protocol wh-test-support
                      PRIVATE $<$<PLATFORM_ID:Windows>:ws2_32>)
wh_warnings(wh-app-wormnet-test-support)
wh_source_groups(wh-app-wormnet-test-support)
