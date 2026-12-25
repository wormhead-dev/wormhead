# SPDX-License-Identifier: GPL-3.0-or-later
# Windows' own APIs, built on Windows only; the other libraries keep
# <windows.h> out of their sources.
add_library(wh-app-windows STATIC
    include/wh/windows/country.hh
    include/wh/windows/monitors.hh
    include/wh/windows/random.hh
    include/wh/windows/registry.hh
    include/wh/windows/sockets.hh
    src/country.cc
    src/monitors.cc
    src/random.cc
    src/registry.cc
    src/sockets.cc
)
target_include_directories(wh-app-windows PUBLIC include)
target_compile_features(wh-app-windows PUBLIC cxx_std_23)
target_link_libraries(wh-app-windows PRIVATE bcrypt user32 ws2_32)
wh_warnings(wh-app-windows)
wh_source_groups(wh-app-windows)
