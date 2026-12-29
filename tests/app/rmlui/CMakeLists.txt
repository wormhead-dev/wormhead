# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-rmlui-tests
    page_scale_tests.cc
    renderer_tests.cc
    rml_names_tests.cc
    ui_tests.cc
)
target_include_directories(wh-app-rmlui-tests PRIVATE $<TARGET_PROPERTY:wh-app-rmlui,SOURCE_DIR>/src)
target_link_libraries(wh-app-rmlui-tests PRIVATE wh-app-rmlui RmlUi::Core rmlui_sdl_gpu wh-app-gpu-test-support
                                             wh-app-rmlui-test-support wh-test-support spdlog::spdlog)
wh_warnings(wh-app-rmlui-tests)
wh_source_groups(wh-app-rmlui-tests)
# The tests' pages are in RmlUi's own Lato.
wh_rmlui_fonts(wh-app-rmlui-tests ${RmlUi_SOURCE_DIR}/Samples/assets/LatoLatin-Regular.ttf
               ${RmlUi_SOURCE_DIR}/Samples/assets/LICENSE.txt)
wh_rmlui_pages(wh-app-rmlui-tests ${CMAKE_CURRENT_SOURCE_DIR}/pages/title.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/controls.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/actions.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/round.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/named_focus.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/wrong_focus.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/fallback_focus.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/fallback_focus_missing.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/unfocusable_focus.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/values.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/rows.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/rows_past_end.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/rows_size.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/rows_wrong_field.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/sounds.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/slider.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/focus_shows.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/focus_lights.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/page_class.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/stepper.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/focus_scroll.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/picture.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/extra.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/extra_hidden.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/alternate_click.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/scaled.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/text_scroll.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/box.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/blur_shows.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/focus_shows_bound.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/words.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/bound_field.rml ${CMAKE_CURRENT_SOURCE_DIR}/pages/action_hint.rml
               ${CMAKE_CURRENT_SOURCE_DIR}/pages/hint_glyph.rml)
# The timeout keeps a hung swapchain wait from blocking the suite.
catch_discover_tests(wh-app-rmlui-tests TEST_PREFIX "app-rmlui: " DISCOVERY_MODE PRE_TEST
                     PROPERTIES TIMEOUT ${WH_APP_TEST_TIMEOUT})
