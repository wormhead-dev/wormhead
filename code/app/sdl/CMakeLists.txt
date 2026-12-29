# SPDX-License-Identifier: GPL-3.0-or-later
add_library(wh-app-sdl STATIC
    include/wh/sdl/app_metadata.hh
    include/wh/sdl/audio.hh
    include/wh/sdl/audio_stream.hh
    include/wh/sdl/clock.hh
    include/wh/sdl/country.hh
    include/wh/sdl/files/folder_dialog.hh
    include/wh/sdl/files/folders.hh
    include/wh/sdl/files/picture_file.hh
    include/wh/sdl/gpu/frame.hh
    include/wh/sdl/gpu/gpu.hh
    include/wh/sdl/gpu/gpu_objects.hh
    include/wh/sdl/input/clipboard.hh
    include/wh/sdl/input/events.hh
    include/wh/sdl/input/gamepads.hh
    include/wh/sdl/input/text.hh
    include/wh/sdl/input/text_input.hh
    include/wh/sdl/log.hh
    include/wh/sdl/main.hh
    include/wh/sdl/messages.hh
    include/wh/sdl/random.hh
    include/wh/sdl/screens/saved_screen.hh
    include/wh/sdl/screens/screens.hh
    include/wh/sdl/url.hh
    include/wh/sdl/window/cursor.hh
    include/wh/sdl/window/video.hh
    include/wh/sdl/window/window.hh
    src/app_metadata.cc
    src/audio.cc
    src/audio_stream.cc
    src/clock.cc
    src/country.cc
    src/country_platform.hh
    src/files/folder_answers.hh
    src/files/folder_dialog.cc
    src/files/folders.cc
    src/files/picture_file.cc
    src/files/picture_header.cc
    src/files/picture_header.hh
    src/gpu/frame.cc
    src/gpu/gpu.cc
    src/input/clipboard.cc
    src/input/events.cc
    src/input/gamepads.cc
    src/input/registered_events.hh
    src/input/text.cc
    src/input/text_input.cc
    src/log.cc
    src/messages.cc
    src/random.cc
    src/random_platform.hh
    src/screens/screen_ids.hh
    src/screens/screen_names.hh
    src/screens/screens.cc
    src/url.cc
    src/window/cursor.cc
    src/window/video.cc
    src/window/window.cc
    src/window/window_place.cc
    src/window/window_place.hh
    src/window/window_queries.hh
)
target_include_directories(wh-app-sdl PUBLIC include PRIVATE src)
target_compile_features(wh-app-sdl PUBLIC cxx_std_23)
target_link_libraries(wh-app-sdl PUBLIC SDL3::SDL3-static PRIVATE SDL3_image::SDL3_image wh-app-utils spdlog::spdlog)
# Windows provides the user's nation setting and per-monitor ids that persist
# from one run to the next.
if(WIN32)
    target_sources(wh-app-sdl PRIVATE src/country_windows.cc src/random_windows.cc src/screens/screen_ids_windows.cc)
    target_link_libraries(wh-app-sdl PRIVATE wh-app-windows)
else()
    target_sources(wh-app-sdl PRIVATE src/country_other.cc src/random_other.cc src/screens/screen_ids_other.cc)
endif()
wh_warnings(wh-app-sdl)
wh_source_groups(wh-app-sdl)
