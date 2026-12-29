# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-update-tests
    release_check_tests.cc
    release_json_tests.cc
    release_version_tests.cc
    update_check_tests.cc
    update_url_tests.cc
)
# The parsers and the one exchange are the library's own, in src/.
target_include_directories(wh-app-update-tests PRIVATE $<TARGET_PROPERTY:wh-app-update,SOURCE_DIR>/src)
target_link_libraries(wh-app-update-tests
    PRIVATE wh-app-update wh-app-network wh-test-support)
wh_warnings(wh-app-update-tests)
wh_source_groups(wh-app-update-tests)
# The timeout keeps a connection that never ends from blocking the suite.
catch_discover_tests(wh-app-update-tests TEST_PREFIX "app-update: " DISCOVERY_MODE PRE_TEST
                     PROPERTIES TIMEOUT ${WH_APP_TEST_TIMEOUT})
