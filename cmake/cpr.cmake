# SPDX-License-Identifier: GPL-3.0-or-later
# C++ Requests, a high-level HTTP client over the libcurl already fetched
# for the release check.
#
# CPR_CURL_NOSIGNAL makes every request set curl's no-signal option. Without
# it curl times a name lookup with SIGALRM and jumps out of the signal's
# handler. The release check runs on a thread of its own and the signal goes
# to the main thread, so that jump would continue the worker's code on the
# main thread's stack and end the app.
include_guard(GLOBAL)

CPMAddPackage(
    NAME cpr
    GITHUB_REPOSITORY libcpr/cpr
    VERSION 1.15.1
    GIT_TAG 1.15.1
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
    OPTIONS "CPR_USE_EXISTING_CURL_TARGET ON"
            "CPR_CURL_NOSIGNAL ON"
            "CPR_ENABLE_SSL ON"
            "CPR_BUILD_TESTS OFF"
            "CPR_BUILD_TESTS_SSL OFF"
            "CPR_ENABLE_INSTALL OFF"
            "CPR_WARNINGS_AS_ERRORS OFF"
            "CPR_THREAD_POOL BUILTIN"
            "BUILD_SHARED_LIBS OFF")
set_target_properties(cpr PROPERTIES FOLDER external)
