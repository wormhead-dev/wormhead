# SPDX-License-Identifier: GPL-3.0-or-later
# How the targets show in an IDE, Visual Studio's solution above all: each
# target in a folder named for the directory that adds it (CMAKE_FOLDER, set
# in CMakeLists.txt), and each target's files, headers included (each target
# lists its own), in the folders they are in on disk.
include_guard(GLOBAL)

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# Groups the target's files by their folders under the target's directory.
# Called in the directory that adds the target, where its source groups
# apply.
function(wh_source_groups target)
    get_target_property(directory ${target} SOURCE_DIR)
    get_target_property(sources ${target} SOURCES)
    set(files)
    foreach(source IN LISTS sources)
        cmake_path(ABSOLUTE_PATH source BASE_DIRECTORY ${directory} NORMALIZE OUTPUT_VARIABLE file)
        list(APPEND files ${file})
    endforeach()
    source_group(TREE ${directory} FILES ${files})
endfunction()
