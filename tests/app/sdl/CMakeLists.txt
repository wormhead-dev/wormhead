# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-sdl-tests
    audio_stream_tests.cc
    audio_tests.cc
    folder_dialog_tests.cc
    gamepads_tests.cc
    log_tests.cc
    picture_file_tests.cc
    picture_header_tests.cc
    sdl_tests.cc
)
target_include_directories(wh-app-sdl-tests PRIVATE $<TARGET_PROPERTY:wh-app-sdl,SOURCE_DIR>/src)
target_link_libraries(wh-app-sdl-tests PRIVATE wh-app-sdl wh-test-support spdlog::spdlog)
wh_warnings(wh-app-sdl-tests)
wh_source_groups(wh-app-sdl-tests)
# The timeout keeps a hung swapchain wait from blocking the suite.
catch_discover_tests(wh-app-sdl-tests TEST_PREFIX "app-sdl: " DISCOVERY_MODE PRE_TEST
                     PROPERTIES TIMEOUT ${WH_APP_TEST_TIMEOUT})
