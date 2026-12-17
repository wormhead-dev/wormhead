# SPDX-License-Identifier: GPL-3.0-or-later
# wh-assets' tests: one file per module. Every file they read is built by the
# tests themselves (support/), so they need none of the game's files.
add_executable(wh-assets-tests
    dir_archive_tests.cc
    game_files/builtin_schemes_tests.cc
    game_files/mission_tests.cc
    game_files/scheme_tests.cc
    game_files/team_tests.cc
    game_files/wormhead_rules_tests.cc
    landgen/fixed_math_tests.cc
    landgen/generator_tests.cc
    landgen/island_tests.cc
    landgen/land_builder_tests.cc
    landgen/outline_tests.cc
    landgen/picture_ops_tests.cc
    landgen/placement_tests.cc
    landgen/random_terrain_tests.cc
    landgen/spawn_search_tests.cc
    landgen/surface_tests.cc
    maps/land_tests.cc
    maps/land_write_tests.cc
    maps/level_objects_tests.cc
    maps/ltri_picture_tests.cc
    maps/map_png_writer_tests.cc
    maps/map_tests.cc
    pictures/bmp_tests.cc
    pictures/colour_cut_tests.cc
    pictures/editor_picture_tests.cc
    pictures/frontend_frames_tests.cc
    pictures/image_tests.cc
    pictures/import_picture_tests.cc
    pictures/palette_file_tests.cc
    pictures/palette_registry_tests.cc
    pictures/rle_tests.cc
    program/profile_tests.cc
    program/program_bitmap_tests.cc
    program/program_resource_tests.cc
    program/program_version_tests.cc
    sound/sound_tables_tests.cc
    sound/speech_banks_tests.cc
    sound/wav_tests.cc
    sprites/device_sprite_tests.cc
    sprites/glyph_timings_tests.cc
    sprites/sprite_table_tests.cc
    sprites/sprite_tests.cc
    text/font_tests.cc
    text/frontend_font_tests.cc
    text/hud_fonts_tests.cc
    text/language_tests.cc
)
target_include_directories(wh-assets-tests PRIVATE $<TARGET_PROPERTY:wh-assets,SOURCE_DIR>/src)
# The map tests write PNGs with zlib's compress2 and crc32.
target_link_libraries(wh-assets-tests PRIVATE wh-assets wh-zlib wh-test-support)
wh_warnings(wh-assets-tests)
wh_source_groups(wh-assets-tests)
catch_discover_tests(wh-assets-tests TEST_PREFIX "wh-assets: " DISCOVERY_MODE PRE_TEST)
