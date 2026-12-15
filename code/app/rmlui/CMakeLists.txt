# SPDX-License-Identifier: GPL-3.0-or-later
add_library(wh-app-rmlui STATIC
    include/wh/rmlui/hint_glyph.hh
    include/wh/rmlui/page_box.hh
    include/wh/rmlui/page_layer.hh
    include/wh/rmlui/page_values.hh
    include/wh/rmlui/picture.hh
    include/wh/rmlui/shown_text.hh
    include/wh/rmlui/ui.hh
    src/files.cc
    src/files.hh
    src/hint_glyph_instancer.cc
    src/hint_glyph_instancer.hh
    src/hint_keys.cc
    src/hint_keys.hh
    src/page_events.cc
    src/page_events.hh
    src/page_scale.cc
    src/page_scale.hh
    src/renderer.cc
    src/renderer.hh
    src/rml_input.cc
    src/rml_input.hh
    src/rml_names.cc
    src/rml_names.hh
    src/system.cc
    src/system.hh
    src/ui.cc
)
target_include_directories(wh-app-rmlui PUBLIC include PRIVATE src)
target_compile_features(wh-app-rmlui PUBLIC cxx_std_23)
target_link_libraries(wh-app-rmlui PUBLIC wh-app-sdl wh-app-ui PRIVATE rmlui_sdl_gpu spdlog::spdlog)
wh_warnings(wh-app-rmlui)
wh_source_groups(wh-app-rmlui)

# Copies `files` into `folder` next to `target` before `target` builds, and
# again whenever one of them changes, so that the app never opens an old copy.
# A stamp for each configuration records the last copy.
function(wh_rmlui_copy target folder)
    set(stamp ${CMAKE_CURRENT_BINARY_DIR}/${target}-${folder}-$<CONFIG>.stamp)
    add_custom_command(OUTPUT ${stamp}
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${target}>/${folder}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ARGN} $<TARGET_FILE_DIR:${target}>/${folder}
        COMMAND ${CMAKE_COMMAND} -E touch ${stamp}
        DEPENDS ${ARGN}
        COMMENT "Copying ${target}'s ${folder}"
        VERBATIM)
    add_custom_target(${target}-${folder} DEPENDS ${stamp})
    add_dependencies(${target} ${target}-${folder})
endfunction()

# Copies the given fonts, and the licences they come under, into fonts/ next
# to `target`, where the app looks for them.
function(wh_rmlui_fonts target)
    wh_rmlui_copy(${target} fonts ${ARGN})
endfunction()

# Copies the interface's base style sheet and the given pages into pages/ next
# to `target`, where the app looks for them. Every page links base.rcss.
function(wh_rmlui_pages target)
    wh_rmlui_copy(${target} pages ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/pages/base.rcss ${ARGN})
endfunction()
