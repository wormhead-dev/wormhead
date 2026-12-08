# SPDX-License-Identifier: GPL-3.0-or-later
# Checks cmake/WriteVersion.cmake (SCRIPT) in a git repository made in WORK:
# a clean checkout gives the 12-digit commit, a changed tracked file adds
# "-modified", an untracked file doesn't, and no GIT gives no commit. Run with
# cmake -P by ctest (tests/app/core/CMakeLists.txt).
cmake_minimum_required(VERSION 3.28)

file(REMOVE_RECURSE ${WORK})
set(repo ${WORK}/repo)
set(template ${WORK}/version.in)
set(output ${WORK}/version.out)
file(MAKE_DIRECTORY ${repo})
file(WRITE ${template} "@VERSION@ @commit@")

function(git)
    execute_process(COMMAND ${GIT} -c user.name=test -c user.email=test@example.invalid -c commit.gpgsign=false
                            ${ARGN}
                    WORKING_DIRECTORY ${repo}
                    RESULT_VARIABLE failed
                    OUTPUT_QUIET ERROR_QUIET)
    if(failed)
        message(FATAL_ERROR "git ${ARGN} failed")
    endif()
endfunction()

# Runs the script with GIT set to `git_used` and returns what it wrote.
function(write_version git_used result)
    execute_process(COMMAND ${CMAKE_COMMAND} -DVERSION=1.2.3 -DGIT=${git_used} -DSOURCE_DIR=${repo}
                            -DTEMPLATE=${template} -DOUTPUT=${output} -P ${SCRIPT}
                    RESULT_VARIABLE failed)
    if(failed)
        message(FATAL_ERROR "WriteVersion.cmake failed")
    endif()
    # configure_file ends the last line with a newline.
    file(READ ${output} written)
    string(STRIP "${written}" written)
    set(${result} "${written}" PARENT_SCOPE)
endfunction()

function(expect name actual expected)
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR "${name}: wrote \"${actual}\", expected \"${expected}\"")
    endif()
endfunction()

git(init -q)
file(WRITE ${repo}/tracked.txt "one\n")
git(add tracked.txt)
git(commit -q -m first)

write_version(${GIT} clean)
if(NOT clean MATCHES "^1\\.2\\.3 [0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]$")
    message(FATAL_ERROR "a clean checkout: wrote \"${clean}\", expected the version and 12 hex digits")
endif()

file(WRITE ${repo}/tracked.txt "two\n")
write_version(${GIT} changed)
expect("a changed tracked file" "${changed}" "${clean}-modified")

file(WRITE ${repo}/tracked.txt "one\n")
file(WRITE ${repo}/untracked.txt "new\n")
write_version(${GIT} untracked)
expect("an untracked file" "${untracked}" "${clean}")

write_version("" no_git)
expect("no git" "${no_git}" "1.2.3")
