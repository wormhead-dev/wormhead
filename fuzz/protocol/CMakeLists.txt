# SPDX-License-Identifier: GPL-3.0-or-later
# wh-protocol's libFuzzer targets. They share the tests' helpers
# (<support/x.hh>) but not Catch2.
foreach(target commands framing lan_discovery lobby_client lobby_host lobby_messages lobby_version_info lzss round_exchange round_messages session_receive wagame wagame_header wormnat_control wormnet_browse wormnet_http wormnet_irc wormnet_listing wormnet_page)
    add_executable(wh-protocol-${target}-fuzz ${target}_fuzz.cc)
    target_include_directories(wh-protocol-${target}-fuzz PRIVATE ${PROJECT_SOURCE_DIR}/tests/support/include)
    wh_warnings(wh-protocol-${target}-fuzz)
    wh_source_groups(wh-protocol-${target}-fuzz)
    target_link_libraries(wh-protocol-${target}-fuzz PRIVATE wh-protocol)
    target_link_options(wh-protocol-${target}-fuzz PRIVATE ${WH_FUZZER_LINK_OPTIONS})
endforeach()
