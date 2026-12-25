# SPDX-License-Identifier: GPL-3.0-or-later
# wh-protocol's tests: one file per module, in the library's areas.
add_executable(wh-protocol-tests
    bytes_tests.cc
    commands_tests.cc
    framing_tests.cc
    lan/discovery_tests.cc
    lobby/chat_box_tests.cc
    lobby/client_tests.cc
    lobby/host_tests.cc
    lobby/messages_tests.cc
    lobby/version_info_tests.cc
    lzss_tests.cc
    sha256_tests.cc
    session/block_queue_tests.cc
    session/packet_tests.cc
    session/round_exchange_tests.cc
    session/round_messages_tests.cc
    session/session_tests.cc
    session/stream_link_tests.cc
    wagame_header_tests.cc
    wagame_tests.cc
    wormnat/control_tests.cc
    wormnet/browse_tests.cc
    wormnet/host_address_tests.cc
    wormnet/http_tests.cc
    wormnet/irc_tests.cc
    wormnet/listing_tests.cc
    wormnet/page_tests.cc
)
target_link_libraries(wh-protocol-tests PRIVATE wh-protocol wh-test-support)
# The tracked replays and header vectors; the players' replays come from
# WH_REPLAYS_DIR (support/datasets.hh).
target_compile_definitions(wh-protocol-tests PRIVATE WH_PROTOCOL_DATASET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/dataset")
wh_warnings(wh-protocol-tests)
wh_source_groups(wh-protocol-tests)
catch_discover_tests(wh-protocol-tests TEST_PREFIX "wh-protocol: " DISCOVERY_MODE PRE_TEST)
