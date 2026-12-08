# SPDX-License-Identifier: GPL-3.0-or-later
# Checks wh_read_version (SCRIPT, cmake/ReadVersion.cmake) in a git repository
# made in WORK, with the repository's own cmake/archive-version.txt (ARCHIVED):
# no tag gives 0.0.0; the greatest release tag merged into the commit gives
# its number, and a tag that isn't three plain numbers is skipped; a
# `git archive` of the repository knows its version without git, and an
# archive unpacked inside another repository keeps its own, tagged or not.
# Run with cmake -P by ctest (tests/app/core/CMakeLists.txt).
cmake_minimum_required(VERSION 3.28)

include(${SCRIPT})

file(REMOVE_RECURSE ${WORK})
set(repo ${WORK}/repo)
file(MAKE_DIRECTORY ${repo}/cmake)
file(COPY ${ARCHIVED} DESTINATION ${repo}/cmake)
file(WRITE ${repo}/.gitattributes "cmake/archive-version.txt export-subst\n")

function(git)
    execute_process(COMMAND ${GIT} -c user.name=test -c user.email=test@example.invalid -c commit.gpgsign=false
                            -c tag.gpgsign=false ${ARGN}
                    WORKING_DIRECTORY ${repo}
                    RESULT_VARIABLE failed
                    OUTPUT_QUIET ERROR_QUIET)
    if(failed)
        message(FATAL_ERROR "git ${ARGN} failed")
    endif()
endfunction()

function(commit name)
    file(WRITE ${repo}/${name}.txt "${name}\n")
    git(add ${name}.txt)
    git(commit -q -m ${name})
endfunction()

function(expect name source_dir git_used expected)
    wh_read_version(${source_dir} "${git_used}" read)
    if(NOT read STREQUAL expected)
        message(FATAL_ERROR "${name}: read \"${read}\", expected \"${expected}\"")
    endif()
endfunction()

# Unpacks `git archive` of `revision` into `folder`.
function(unpack revision folder)
    git(archive -o ${WORK}/archive.tar ${revision})
    file(MAKE_DIRECTORY ${folder})
    execute_process(COMMAND ${CMAKE_COMMAND} -E tar xf ${WORK}/archive.tar
                    WORKING_DIRECTORY ${folder}
                    RESULT_VARIABLE failed)
    if(failed)
        message(FATAL_ERROR "unpacking the archive of ${revision} failed")
    endif()
endfunction()

git(init -q -b main)
git(add .gitattributes cmake/archive-version.txt)
commit(first)
expect("no tag" ${repo} ${GIT} 0.0.0)
expect("no git" ${repo} "" 0.0.0)
unpack(HEAD ${repo}/untagged)

git(tag v1.2.3)
expect("a tag on the commit" ${repo} ${GIT} 1.2.3)
commit(second)
expect("a commit after the tag" ${repo} ${GIT} 1.2.3)
git(tag -a v1.3.0-rc1 -m "a release candidate")
git(tag nightly)
expect("tags that aren't a release" ${repo} ${GIT} 1.2.3)
commit(third)
git(tag -a v1.3.0 -m "the next release")
commit(fourth)
expect("an annotated tag, a commit before" ${repo} ${GIT} 1.3.0)
expect("the checkout without git" ${repo} "" 0.0.0)

unpack(HEAD ${WORK}/archive-head)
expect("an archive of a commit after the tag" ${WORK}/archive-head "" 1.3.0)
unpack(v1.3.0 ${WORK}/archive-tag)
expect("an archive of the tag" ${WORK}/archive-tag "" 1.3.0)
unpack(v1.2.3 ${repo}/vendored)
expect("an archive inside another repository" ${repo}/vendored ${GIT} 1.2.3)
expect("an untagged archive inside another repository" ${repo}/untagged ${GIT} 0.0.0)

# Tags that look like versions but aren't three plain numbers, newer than
# the release.
commit(fifth)
git(tag v1.3.1.1)
git(tag v1.4.0x)
git(tag v01.5.0)
expect("newer tags that aren't three plain numbers" ${repo} ${GIT} 1.3.0)

# A fix released from an older version and merged back is nearer to the
# commit than the newer release, which still wins.
git(checkout -q -b fix v1.2.3)
commit(fix)
git(tag v1.2.4)
git(checkout -q main)
git(merge -q --no-ff -m "the fix" fix)
expect("an older release merged in" ${repo} ${GIT} 1.3.0)
