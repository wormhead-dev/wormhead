# SPDX-License-Identifier: GPL-3.0-or-later
# wh-renderer: WA.exe's match picture as plain data, apart from any backend:
# the art it draws (art/), the render queue's records and their budget
# (list/), the drain that sorts them in the game's order and projects them
# through the camera into display driver calls (resolve/), WA.exe's display
# driver that turns those calls into pixel writes (driver/), the 8-bit
# pictures and the rules for writing them (raster/), the palettes (palette/)
# and a frame as it is shown (frame/). A backend gives the driver its Raster.
# Only wh-math, wh-ids and wh-assets below it; no SDL, no wh-sim, no platform
# headers, no global state.
add_library(wh-renderer STATIC
    include/wh/renderer/art/hud_art.hh
    include/wh/renderer/art/land_art.hh
    include/wh/renderer/art/loading_art.hh
    include/wh/renderer/art/match_art.hh
    include/wh/renderer/art/match_fonts.hh
    include/wh/renderer/art/match_sprites.hh
    include/wh/renderer/art/palette_slots.hh
    include/wh/renderer/art/sky_gradient.hh
    include/wh/renderer/art/ui_palette.hh
    include/wh/renderer/driver/display_driver.hh
    include/wh/renderer/driver/sources.hh
    include/wh/renderer/driver/sprite_set.hh
    include/wh/renderer/frame/indexed_frame.hh
    include/wh/renderer/list/draw_list.hh
    include/wh/renderer/list/image_id.hh
    include/wh/renderer/list/queue_record.hh
    include/wh/renderer/list/record.hh
    include/wh/renderer/list/record_text.hh
    include/wh/renderer/list/sort_key.hh
    include/wh/renderer/palette/hls.hh
    include/wh/renderer/palette/palette.hh
    include/wh/renderer/raster/blit.hh
    include/wh/renderer/raster/clipped.hh
    include/wh/renderer/raster/image_view.hh
    include/wh/renderer/raster/indexed_image.hh
    include/wh/renderer/raster/indexed_surface.hh
    include/wh/renderer/raster/lines.hh
    include/wh/renderer/raster/raster.hh
    include/wh/renderer/raster/rows.hh
    include/wh/renderer/resolve/camera.hh
    include/wh/renderer/resolve/drain.hh
    include/wh/renderer/resolve/driver_call.hh
    include/wh/renderer/resolve/sort_records.hh
    src/art/archive_picture.cc
    src/art/archive_picture.hh
    src/art/hud_art.cc
    src/art/land_art.cc
    src/art/loading_art.cc
    src/art/match_art.cc
    src/art/match_fonts.cc
    src/art/match_sprites.cc
    src/art/palette_slots.cc
    src/art/sky_gradient.cc
    src/art/ui_palette.cc
    src/driver/display_driver.cc
    src/driver/display_driver_scenery.cc
    src/driver/display_driver_sprites.cc
    src/driver/sources.cc
    src/driver/sprite_set.cc
    src/frame/indexed_frame.cc
    src/list/draw_list.cc
    src/list/queue_record.cc
    src/list/record.cc
    src/list/record_constants.hh
    src/list/record_text.cc
    src/palette/hls.cc
    src/palette/linear_light.hh
    src/palette/palette.cc
    src/raster/blit.cc
    src/raster/clipped.cc
    src/raster/indexed_surface.cc
    src/raster/lines.cc
    src/raster/rows.cc
    src/raster/stamps.hh
    src/resolve/drain.cc
    src/resolve/projection.cc
    src/resolve/projection.hh
    src/resolve/sort_records.cc
)
target_include_directories(wh-renderer PUBLIC include PRIVATE src)
target_compile_features(wh-renderer PUBLIC cxx_std_23)
target_link_libraries(wh-renderer PUBLIC wh-math wh-assets wh-ids)
wh_warnings(wh-renderer)
wh_source_groups(wh-renderer)
