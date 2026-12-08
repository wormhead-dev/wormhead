# SPDX-License-Identifier: GPL-3.0-or-later
# RmlUi's tests (cmake/RmlUi.cmake): RmlUi and FreeType built with the
# project's settings lay out, set text in and draw a document, and take its
# input. The font is one of RmlUi's own, from its sources.
add_executable(wh-rmlui-tests
    rmlui_tests.cc
)
target_compile_definitions(wh-rmlui-tests PRIVATE
    WH_RMLUI_FONT="${RmlUi_SOURCE_DIR}/Samples/assets/LatoLatin-Regular.ttf")
target_link_libraries(wh-rmlui-tests PRIVATE RmlUi::RmlUi wh-test-support)
wh_warnings(wh-rmlui-tests)
wh_source_groups(wh-rmlui-tests)
catch_discover_tests(wh-rmlui-tests TEST_PREFIX "rmlui: " DISCOVERY_MODE PRE_TEST)
