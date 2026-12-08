# SPDX-License-Identifier: GPL-3.0-or-later
add_library(wh-app-utils STATIC
    include/wh/utils/background.hh
    include/wh/utils/utf8.hh
    include/wh/utils/windows_1252.hh
    src/utf8.cc
    src/windows_1252.cc
)
target_include_directories(wh-app-utils PUBLIC include)
target_compile_features(wh-app-utils PUBLIC cxx_std_23)
wh_warnings(wh-app-utils)
wh_source_groups(wh-app-utils)
