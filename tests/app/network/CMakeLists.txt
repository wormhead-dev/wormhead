# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-network-tests
    endpoint_tests.cc
    host_name_tests.cc
    name_lookup_tests.cc
    tcp_tests.cc
    udp_socket_tests.cc
)
target_link_libraries(wh-app-network-tests PRIVATE wh-app-network wh-test-support $<$<PLATFORM_ID:Windows>:ws2_32>)
wh_warnings(wh-app-network-tests)
wh_source_groups(wh-app-network-tests)
# The timeout keeps a connection that never ends from blocking the suite.
catch_discover_tests(wh-app-network-tests TEST_PREFIX "app-network: " DISCOVERY_MODE PRE_TEST
                     PROPERTIES TIMEOUT ${WH_APP_TEST_TIMEOUT})
