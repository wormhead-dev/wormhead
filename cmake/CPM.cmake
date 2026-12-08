# SPDX-License-Identifier: GPL-3.0-or-later
# Fetches CPM.cmake, the dependency manager, once per build tree, checked
# against its release's SHA-256. The main project includes this file too, so
# both builds use one version.
set(CPM_DOWNLOAD_VERSION 0.43.2)
set(CPM_DOWNLOAD_SHA256 49a3bef91ceb65bb66d57255e12d1ffd22abc2f6408fa9fe4534c544a2f232aa)
set(CPM_DOWNLOAD_LOCATION "${CMAKE_BINARY_DIR}/cmake/CPM_${CPM_DOWNLOAD_VERSION}.cmake")
if(NOT EXISTS ${CPM_DOWNLOAD_LOCATION})
    message(STATUS "Downloading CPM.cmake ${CPM_DOWNLOAD_VERSION} to ${CPM_DOWNLOAD_LOCATION}")
    file(DOWNLOAD
        https://github.com/cpm-cmake/CPM.cmake/releases/download/v${CPM_DOWNLOAD_VERSION}/CPM.cmake
        ${CPM_DOWNLOAD_LOCATION}
        EXPECTED_HASH SHA256=${CPM_DOWNLOAD_SHA256})
endif()
include(${CPM_DOWNLOAD_LOCATION})
