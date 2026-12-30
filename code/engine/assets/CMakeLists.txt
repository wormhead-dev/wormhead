# SPDX-License-Identifier: GPL-3.0-or-later
# wh-assets: WA.exe 3.8.1's game files as plain data: the .dir archives, .img
# pictures, .spr sprites and their name tables, the pixel compression, the
# palette registry, land.dat, the HUD fonts, WAV files and the sound tables,
# schemes, the team file, Level.dir's theme objects, the front end's BMPs,
# palettes and fonts, the language files, the map files, the colour cut and
# the picture the Map editor imports, and the mission and training files with
# the Windows profile reader they go through. Only wh-ids (the ids it shares
# with wh-sim) and zlib below it, no Windows headers in the public API, no
# global state.

# zlib 1.3.2: PNG maps go through its inflate, whose stream ends and error
# texts decide whether a map loads. WA.exe links 1.2.11; nothing zlib changed
# since touches inflate() on a zlib stream (the README says what changed),
# and map reads were checked against WA.exe's own. The Map editor's PNG goes
# through its deflate: the deflate changes since 1.2.11 in the ChangeLog are
# to deflateBound, deflateParams, stored blocks, Z_FIXED and the LIT_MEM
# option (off), none of which the editor's level 9 with the default strategy
# meets, so the stream is 1.2.11's. Built here from its own
# sources (needs C among the project's languages), a system header to the
# project's code so its macros raise no warnings there.
CPMAddPackage(NAME zlib GITHUB_REPOSITORY madler/zlib GIT_TAG v1.3.2 DOWNLOAD_ONLY YES)
add_library(wh-zlib STATIC
    ${zlib_SOURCE_DIR}/adler32.c
    ${zlib_SOURCE_DIR}/compress.c
    ${zlib_SOURCE_DIR}/crc32.c
    ${zlib_SOURCE_DIR}/deflate.c
    ${zlib_SOURCE_DIR}/inffast.c
    ${zlib_SOURCE_DIR}/inflate.c
    ${zlib_SOURCE_DIR}/inftrees.c
    ${zlib_SOURCE_DIR}/trees.c
    ${zlib_SOURCE_DIR}/zutil.c
)
target_include_directories(wh-zlib SYSTEM PUBLIC ${zlib_SOURCE_DIR})
set_target_properties(wh-zlib PROPERTIES FOLDER external)

add_library(wh-assets STATIC
    include/wh/assets/dir_archive.hh
    include/wh/assets/game_files/mission.hh
    include/wh/assets/game_files/builtin_schemes.hh
    include/wh/assets/game_files/scheme.hh
    include/wh/assets/game_files/team.hh
    include/wh/assets/game_files/wormhead_rules.hh
    include/wh/assets/landgen/island.hh
    include/wh/assets/landgen/land_builder.hh
    include/wh/assets/landgen/random_terrain.hh
    include/wh/assets/load_step.hh
    include/wh/assets/maps/land.hh
    include/wh/assets/maps/level_objects.hh
    include/wh/assets/maps/ltri_picture.hh
    include/wh/assets/maps/map.hh
    include/wh/assets/pictures/bmp.hh
    include/wh/assets/pictures/colour_cut.hh
    include/wh/assets/pictures/editor_picture.hh
    include/wh/assets/pictures/frontend_frames.hh
    include/wh/assets/pictures/image.hh
    include/wh/assets/pictures/import_picture.hh
    include/wh/assets/pictures/palette_file.hh
    include/wh/assets/pictures/palette_registry.hh
    include/wh/assets/pictures/paletted_picture.hh
    include/wh/assets/pictures/rgb.hh
    include/wh/assets/pictures/rgb_picture.hh
    include/wh/assets/pictures/rle.hh
    include/wh/assets/program/profile.hh
    include/wh/assets/program/program_bitmap.hh
    include/wh/assets/program/program_resource.hh
    include/wh/assets/program/program_version.hh
    include/wh/assets/sound/sound_ids.hh
    include/wh/assets/sound/sound_tables.hh
    include/wh/assets/sound/speech_banks.hh
    include/wh/assets/sound/wav.hh
    include/wh/assets/sprites/device_sprite.hh
    include/wh/assets/sprites/glyph_timings.hh
    include/wh/assets/sprites/sprite.hh
    include/wh/assets/sprites/sprite_table.hh
    include/wh/assets/text/font.hh
    include/wh/assets/text/frontend_font.hh
    include/wh/assets/text/hud_fonts.hh
    include/wh/assets/text/language.hh
    include/wh/assets/text/language_ids.hh
    src/byte_stream.hh
    src/dir_archive.cc
    src/game_files/mission.cc
    src/game_files/mission_data.cc
    src/game_files/mission_data.hh
    src/game_files/builtin_schemes.cc
    src/game_files/scheme.cc
    src/game_files/scheme_data.cc
    src/game_files/scheme_data.hh
    src/game_files/team.cc
    src/game_files/wormhead_rules.cc
    src/landgen/fixed_math.cc
    src/landgen/fixed_math.hh
    src/landgen/generator.cc
    src/landgen/generator.hh
    src/landgen/island.cc
    src/landgen/land_builder.cc
    src/landgen/outline.cc
    src/landgen/outline.hh
    src/landgen/picture_ops.cc
    src/landgen/picture_ops.hh
    src/landgen/placement.cc
    src/landgen/placement.hh
    src/landgen/random_terrain.cc
    src/landgen/spawn_search.cc
    src/landgen/spawn_search.hh
    src/landgen/surface.cc
    src/landgen/surface.hh
    src/landgen/theme_art.cc
    src/landgen/theme_art.hh
    src/maps/land.cc
    src/maps/level_objects.cc
    src/maps/ltri_model.hh
    src/maps/ltri_picture.cc
    src/maps/ltri_writer.cc
    src/maps/map.cc
    src/maps/map_data.cc
    src/maps/map_png.cc
    src/maps/map_png_writer.cc
    src/pictures/bmp.cc
    src/pictures/colour_cut.cc
    src/pictures/editor_picture.cc
    src/pictures/frontend_frames.cc
    src/pictures/image.cc
    src/pictures/import_picture.cc
    src/pictures/palette_file.cc
    src/pictures/palette_registry.cc
    src/pictures/rle.cc
    src/program/profile.cc
    src/program/program_bitmap.cc
    src/program/program_resource.cc
    src/program/program_version.cc
    src/sound/sound_table_data.cc
    src/sound/sound_tables.cc
    src/sound/speech_banks.cc
    src/sound/wav.cc
    src/sprites/device_sprite.cc
    src/sprites/glyph_timings.cc
    src/sprites/sprite.cc
    src/sprites/sprite_table.cc
    src/sprites/sprite_table_data.cc
    src/text/font.cc
    src/text/frontend_font.cc
    src/text/hud_fonts.cc
    src/text/language.cc
    src/text/language_data.cc
    src/text/language_data.hh
)
target_include_directories(wh-assets PUBLIC include PRIVATE src)
# The PNG reader unwinds its errors as libpng longjmps, with an exception.
if(WH_FUZZ_EXCEPTION_OPTIONS)
    set_source_files_properties(src/maps/map_png.cc PROPERTIES COMPILE_OPTIONS "${WH_FUZZ_EXCEPTION_OPTIONS}")
endif()
target_compile_features(wh-assets PUBLIC cxx_std_23)
target_link_libraries(wh-assets PUBLIC wh-ids PRIVATE wh-zlib)
wh_warnings(wh-assets)
wh_source_groups(wh-assets)

if(WH_FUZZ)
    return()
endif()

# Checks every game file wh-assets reads in a WA directory (run it on the
# game's folder; the game's files are not in this repository).
add_executable(wh-assets-dataset tools/assets_dataset.cc)
target_link_libraries(wh-assets-dataset PRIVATE wh-assets wh-ids)
wh_warnings(wh-assets-dataset)
wh_source_groups(wh-assets-dataset)

# Builds land.dat from map blocks and writes land.dat files back with the
# game folder's theme archives, for tools/check_land_builder.py.
add_executable(wh-assets-land-builder tools/land_builder_files.cc)
target_link_libraries(wh-assets-land-builder PRIVATE wh-assets)
wh_warnings(wh-assets-land-builder)
wh_source_groups(wh-assets-land-builder)
