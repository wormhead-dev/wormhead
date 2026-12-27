# SPDX-License-Identifier: GPL-3.0-or-later
# wh-filesystem: the game's folder on disk (GameFolder), read, written and
# listed by WA.exe's relative paths in any case. The one library that touches
# the disk; every other library takes the bytes it is given.
add_library(wh-filesystem STATIC
    include/wh/filesystem/game_folder.hh
    src/game_folder.cc
    src/read_stream.hh
)
target_include_directories(wh-filesystem PUBLIC include PRIVATE src)
target_compile_features(wh-filesystem PUBLIC cxx_std_23)
target_link_libraries(wh-filesystem PRIVATE wh-ids)
wh_warnings(wh-filesystem)
wh_source_groups(wh-filesystem)
