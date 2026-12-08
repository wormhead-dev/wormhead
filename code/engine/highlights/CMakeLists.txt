# SPDX-License-Identifier: GPL-3.0-or-later
# wh-highlights: the moments of a played match worth watching again, found
# by watching it play (Recorder) and scoring what happened (find_moments).
add_library(wh-highlights STATIC
    include/wh/highlights/analyze.hh
    include/wh/highlights/facts.hh
    include/wh/highlights/find_moments.hh
    include/wh/highlights/moment.hh
    include/wh/highlights/recorder.hh
    src/analyze.cc
    src/find_moments.cc
    src/recorder.cc
)
target_include_directories(wh-highlights PUBLIC include)
target_compile_features(wh-highlights PUBLIC cxx_std_23)
target_link_libraries(wh-highlights PUBLIC wh-match-engine wh-sim wh-protocol wh-ids PRIVATE wh-math)
wh_warnings(wh-highlights)
wh_source_groups(wh-highlights)
