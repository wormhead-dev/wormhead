# SPDX-License-Identifier: GPL-3.0-or-later
# wh-shopper-map-generator: draws WORMHEAD's own Shopper maps, whole pixels
# from a seed. It knows nothing of themes or map files: it gives the land, and
# wh-assets textures and writes it.
add_library(wh-shopper-map-generator STATIC
    include/wh/shopper_map_generator/land_picture.hh
    include/wh/shopper_map_generator/shopper_map.hh
    src/drawing/canvas.cc
    src/drawing/canvas.hh
    src/drawing/floor_divide.hh
    src/drawing/mask.hh
    src/drawing/openings.cc
    src/drawing/openings.hh
    src/drawing/weighted.hh
    src/measures/crate_landings.cc
    src/measures/crate_landings.hh
    src/measures/land_measures.cc
    src/measures/land_measures.hh
    src/measures/land_regions.cc
    src/measures/land_regions.hh
    src/measures/style_bounds.cc
    src/measures/style_bounds.hh
    src/shopper_draw.cc
    src/shopper_draw.hh
    src/shopper_map.cc
    src/styles/city_buildings.cc
    src/styles/city_map.cc
    src/styles/city_map.hh
    src/styles/city_pieces.cc
    src/styles/city_pieces.hh
    src/styles/fly_half.cc
    src/styles/fly_half.hh
    src/styles/fly_map.cc
    src/styles/fly_map.hh
    src/styles/fly_pillar.cc
    src/styles/fly_pillar.hh
    src/styles/platforms_big_pieces.cc
    src/styles/platforms_big_pieces.hh
    src/styles/platforms_crook.cc
    src/styles/platforms_crook.hh
    src/styles/platforms_fittings.cc
    src/styles/platforms_fittings.hh
    src/styles/platforms_land.cc
    src/styles/platforms_land.hh
    src/styles/platforms_map.cc
    src/styles/platforms_map.hh
    src/styles/platforms_shelves.cc
    src/styles/platforms_shelves.hh
    src/styles/platforms_taste.cc
    src/styles/platforms_taste.hh
    src/styles/rooms_fittings.cc
    src/styles/rooms_fittings.hh
    src/styles/rooms_grid.cc
    src/styles/rooms_grid.hh
    src/styles/rooms_island.cc
    src/styles/rooms_island.hh
    src/styles/rooms_map.cc
    src/styles/rooms_map.hh
    src/styles/rooms_taste.cc
    src/styles/rooms_taste.hh
    src/styles/rooms_walls.cc
    src/styles/rooms_walls.hh
)
target_include_directories(wh-shopper-map-generator PUBLIC include PRIVATE src)
target_link_libraries(wh-shopper-map-generator PRIVATE wh-math)
target_compile_features(wh-shopper-map-generator PUBLIC cxx_std_23)
wh_warnings(wh-shopper-map-generator)
wh_source_groups(wh-shopper-map-generator)
