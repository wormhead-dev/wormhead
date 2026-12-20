# SPDX-License-Identifier: GPL-3.0-or-later
# wh-app-core's libFuzzer targets. The release answer's parsers are built on
# their own, as the fuzz preset builds no app library.
add_executable(wh-app-core-release_json-fuzz release_json_fuzz.cc
               ${PROJECT_SOURCE_DIR}/code/app/core/src/update/release_json.cc)
target_include_directories(wh-app-core-release_json-fuzz PRIVATE
                           ${PROJECT_SOURCE_DIR}/code/app/core/src)
target_compile_features(wh-app-core-release_json-fuzz PRIVATE cxx_std_23)
target_link_libraries(wh-app-core-release_json-fuzz PRIVATE simdjson::simdjson)
wh_warnings(wh-app-core-release_json-fuzz)
target_link_options(wh-app-core-release_json-fuzz PRIVATE ${WH_FUZZER_LINK_OPTIONS})

add_executable(wh-app-core-update_url-fuzz update_url_fuzz.cc
               ${PROJECT_SOURCE_DIR}/code/app/core/src/update/update_url.cc)
target_include_directories(wh-app-core-update_url-fuzz PRIVATE
                           ${PROJECT_SOURCE_DIR}/code/app/core/src)
target_compile_features(wh-app-core-update_url-fuzz PRIVATE cxx_std_23)
target_link_libraries(wh-app-core-update_url-fuzz PRIVATE CURL::libcurl)
wh_warnings(wh-app-core-update_url-fuzz)
target_link_options(wh-app-core-update_url-fuzz PRIVATE ${WH_FUZZER_LINK_OPTIONS})
