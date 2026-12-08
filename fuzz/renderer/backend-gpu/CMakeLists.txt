# SPDX-License-Identifier: GPL-3.0-or-later
# wh-renderer-gpu's libFuzzer target. The recorder's answers, and what the op
# raster (<support/op_raster.hh>) draws from its ops, are checked against the
# CPU backend's raster (wh-renderer-cpu). It includes the tests' helpers but
# not Catch2.
add_executable(wh-renderer-gpu-recorder-fuzz recorder_fuzz.cc)
target_include_directories(wh-renderer-gpu-recorder-fuzz PRIVATE ${PROJECT_SOURCE_DIR}/tests/support/include)
wh_warnings(wh-renderer-gpu-recorder-fuzz)
wh_source_groups(wh-renderer-gpu-recorder-fuzz)
target_link_libraries(wh-renderer-gpu-recorder-fuzz PRIVATE wh-renderer-gpu wh-renderer-cpu)
target_link_options(wh-renderer-gpu-recorder-fuzz PRIVATE ${WH_FUZZER_LINK_OPTIONS})
