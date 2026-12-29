# SPDX-License-Identifier: GPL-3.0-or-later
# The release check: whether GitHub has a release newer than this build, and
# where WORMHEAD's releases are. The one library that speaks HTTPS and reads
# JSON, so curl, CPR and simdjson are linked here and nowhere else. It may
# link wh-app-network and wh-app-utils.
add_library(wh-app-update STATIC
    include/wh/update/release_addresses.hh
    include/wh/update/update_check.hh
    src/release_check.cc
    src/release_check.hh
    src/release_json.cc
    src/release_json.hh
    src/release_version.cc
    src/release_version.hh
    src/update_check.cc
    src/update_url.cc
    src/update_url.hh
)
target_include_directories(wh-app-update PUBLIC include PRIVATE src)
target_compile_features(wh-app-update PUBLIC cxx_std_23)
target_link_libraries(wh-app-update
    PUBLIC wh-app-utils
    PRIVATE wh-app-network CURL::libcurl cpr::cpr simdjson::simdjson)
wh_warnings(wh-app-update)
wh_source_groups(wh-app-update)
