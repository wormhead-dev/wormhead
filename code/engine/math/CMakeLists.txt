# SPDX-License-Identifier: GPL-3.0-or-later
# wh-math: the arithmetic every simulation module shares -- WA.exe's 16.16
# fixed point, its random generators, sine, cosine, arctangent, the vector
# length and the wind field's divisions and roundings -- and the random
# numbers of what WORMHEAD makes itself. No dependency on anything else in the
# project, no global state.
add_library(wh-math STATIC
    include/wh/math/angle.hh
    include/wh/math/game_sort.hh
    include/wh/math/rand_generator.hh
    include/wh/math/distance.hh
    include/wh/math/fixed.hh
    include/wh/math/random.hh
    include/wh/math/random_source.hh
    include/wh/math/wind_division.hh
    include/wh/math/wrapping.hh
    include/wh/math/wide_float.hh
    src/angle.cc
    src/distance.cc
    src/sine_table.cc
    src/wind_division.cc
    src/wide_float.cc
)
target_include_directories(wh-math PUBLIC include)
target_compile_features(wh-math PUBLIC cxx_std_23)
wh_warnings(wh-math)
wh_source_groups(wh-math)

