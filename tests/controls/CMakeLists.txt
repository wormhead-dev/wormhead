# SPDX-License-Identifier: GPL-3.0-or-later
# wh-controls's tests: one file per module, in the library's areas, and the
# matches WA.exe played from key scripts (the recordings, WH_RECORDINGS_DIR,
# and their scripts in tests/support/fixtures).
add_executable(wh-controls-tests
    actions/action_reader_tests.cc
    actions/action_tests.cc
    actions/binding_set_tests.cc
    actions/bindings_text_tests.cc
    actions/context_stack_tests.cc
    actions/context_tests.cc
    commands/action_recording_tests.cc
    commands/automatic_commands_tests.cc
    commands/cursor_commands_tests.cc
    commands/local_input_tests.cc
    commands/match_input_tests.cc
    commands/panel_commands_tests.cc
    commands/recorded_input_tests.cc
    commands/weapon_keys_tests.cc
    commands/worm_keys_tests.cc
    devices/devices_tests.cc
    devices/pointer_tests.cc
    devices/stick_pointer_tests.cc
    engine/chat_setup_tests.cc
    engine/chat_tests.cc
    engine/engine_keys_tests.cc
    events/control_name_tests.cc
    events/control_tests.cc
    focus/focus_stack_tests.cc
    panel/weapon_panel_tests.cc
    profile/default_bindings_tests.cc
    profile/wa_actions_tests.cc
    profile/wa_bindings_tests.cc
    profile/wa_virtual_keys_tests.cc
)
target_include_directories(wh-controls-tests PRIVATE $<TARGET_PROPERTY:wh-controls,SOURCE_DIR>/src)
target_link_libraries(wh-controls-tests PRIVATE wh-controls wh-test-support)
target_compile_definitions(wh-controls-tests PRIVATE WH_FIXTURES_DIR="${PROJECT_SOURCE_DIR}/tests/support/fixtures")
wh_warnings(wh-controls-tests)
wh_source_groups(wh-controls-tests)
catch_discover_tests(wh-controls-tests TEST_PREFIX "wh-controls: " DISCOVERY_MODE PRE_TEST)
