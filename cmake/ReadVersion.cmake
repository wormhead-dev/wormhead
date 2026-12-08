# SPDX-License-Identifier: GPL-3.0-or-later
# wh_read_version(source_dir git result) sets `result` to WORMHEAD's version,
# MAJOR.MINOR.PATCH, read from the release tags (v1.2.3). Only a tag of three
# numbers without leading zeros counts: v1.2.0-rc1 and v01.2.3 don't.
#
# cmake/archive-version.txt tells a checkout from a source archive:
#
# - In a checkout it still holds its `$Format:...$` placeholder. The version
#   is the greatest release tag merged into the commit checked out in
#   source_dir, read with `git` (empty when git isn't found).
# - `git archive`, and so the archive GitHub offers for each commit, fills
#   it in with `git describe` of the archived commit: "v1.2.3", or
#   "v1.2.3-5-g1a2b3c4d" five commits after it, or nothing before the first
#   tag. The version is that tag's. git is never asked, so an archive
#   unpacked inside another repository never takes that repository's tags.
#
# With no release tag, as in a shallow clone, the version is 0.0.0. Usable
# from cmake -P too, which the tests do
# (tests/app/core/cmake/read_version_test.cmake).
include_guard(GLOBAL)

function(wh_read_version source_dir git result)
    set(number "(0|[1-9][0-9]*)")
    set(release "v(${number}\\.${number}\\.${number})")
    set(version 0.0.0)

    file(READ ${source_dir}/cmake/archive-version.txt archived)
    string(STRIP "${archived}" archived)
    if(NOT archived MATCHES "^\\$Format:")
        if(archived MATCHES "^${release}(-[0-9]+-g[0-9a-f]+)?$")
            set(version ${CMAKE_MATCH_1})
        endif()
    elseif(git)
        execute_process(COMMAND ${git} tag --merged HEAD --list "v*"
                        WORKING_DIRECTORY ${source_dir}
                        RESULT_VARIABLE failed
                        OUTPUT_VARIABLE tags
                        ERROR_QUIET)
        if(NOT failed)
            string(REPLACE "\n" ";" tags "${tags}")
            foreach(tag IN LISTS tags)
                if(tag MATCHES "^${release}$")
                    if(CMAKE_MATCH_1 VERSION_GREATER version)
                        set(version ${CMAKE_MATCH_1})
                    endif()
                endif()
            endforeach()
        endif()
    endif()
    set(${result} ${version} PARENT_SCOPE)
endfunction()
