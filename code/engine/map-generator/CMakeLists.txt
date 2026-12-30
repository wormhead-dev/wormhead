# SPDX-License-Identifier: GPL-3.0-or-later
# wh-map-generator: draws WORMHEAD's own random maps, whole pixels from a
# seed. It knows nothing of themes or map files: it gives the land, and
# wh-assets textures and writes it.
add_library(wh-map-generator STATIC
    include/wh/map_generator/land_picture.hh
    include/wh/map_generator/shopper_map.hh
    src/canvas.cc
    src/canvas.hh
    src/city_buildings.cc
    src/city_map.cc
    src/city_map.hh
    src/city_pieces.cc
    src/city_pieces.hh
    src/crate_landings.cc
    src/crate_landings.hh
    src/floor_divide.hh
    src/fly_half.cc
    src/fly_half.hh
    src/fly_map.cc
    src/fly_map.hh
    src/fly_pillar.cc
    src/fly_pillar.hh
    src/land_measures.cc
    src/land_measures.hh
    src/land_regions.cc
    src/land_regions.hh
    src/mask.hh
    src/openings.cc
    src/openings.hh
    src/platforms_map.cc
    src/platforms_map.hh
    src/rooms_map.cc
    src/rooms_map.hh
    src/shopper_draw.cc
    src/shopper_draw.hh
    src/shopper_map.cc
    src/style_bounds.cc
    src/style_bounds.hh
    src/weighted.hh
)
target_include_directories(wh-map-generator PUBLIC include PRIVATE src)
target_link_libraries(wh-map-generator PRIVATE wh-math)
target_compile_features(wh-map-generator PUBLIC cxx_std_23)
wh_warnings(wh-map-generator)
wh_source_groups(wh-map-generator)
