# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-wormnet-tests
    breaking_server.hh
    game_list_tests.cc
    hosted_game_tests.cc
    hosted_lobby_tests.cc
    joined_lobby_tests.cc
    leaving_streams_tests.cc
    lobby_round_tests.cc
    wire_text_tests.cc
)
# The server that breaks its connections works on the system's sockets, which
# the network library keeps to its own sources.
target_include_directories(wh-app-wormnet-tests
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} $<TARGET_PROPERTY:wh-app-wormnet,SOURCE_DIR>/src
            $<TARGET_PROPERTY:wh-app-network,SOURCE_DIR>/src)
target_link_libraries(wh-app-wormnet-tests PRIVATE wh-app-wormnet wh-app-wormnet-test-support wh-test-support)
wh_warnings(wh-app-wormnet-tests)
wh_source_groups(wh-app-wormnet-tests)
# The timeout keeps a connection that never ends from blocking the suite.
catch_discover_tests(wh-app-wormnet-tests TEST_PREFIX "app-wormnet: " DISCOVERY_MODE PRE_TEST
                     PROPERTIES TIMEOUT ${WH_APP_TEST_TIMEOUT})
