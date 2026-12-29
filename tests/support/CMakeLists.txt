# SPDX-License-Identifier: GPL-3.0-or-later
# wh-test-support: what every library's tests share, included as <support/x.hh>.
# The datasets' folders (support/datasets.hh), the matches and checks the sim's
# tests build on, the files and pictures the assets' and the renderer's tests
# build, the audio tests' fake match and sinks, the protocol tests' byte text,
# lobbies, linked sessions and header mutations (which the protocol's fuzz
# targets share), the setup tests' synthetic game folder, the controls tests'
# match, the match view's stand-ins and the menus' font, the app's tests'
# captured log (header only, for the tests that link spdlog), their audio
# on SDL's dummy and disk drivers and the menu's sounds in a game folder
# (header only, for the tests that link SDL, and wh-audio and
# wh-filesystem), the SDL backend's op raster (its ops drawn on the CPU by
# the GPU's rules), the game's 8-bit pictures, a recording of a match a test
# plays itself, the key scripts of the matches WA.exe played (fixtures/), the
# network tests' wait for what a socket has not done yet, the release check's
# stand-in for GitHub (header only, for the tests that link wh-app-network),
# and no_dialogs.cc and silent_audio.cc, compiled into every test executable
# (an object library, so the linker keeps them).
add_library(wh-test-support OBJECT
    include/support/archive_builder.hh
    include/support/builtin_schemes_folder.hh
    include/support/builtin_schemes_program.hh
    include/support/bytes_builder.hh
    include/support/bytes_text.hh
    include/support/captured_logs.hh
    include/support/dataset_files.hh
    include/support/datasets.hh
    include/support/delivery_trace.hh
    include/support/disk_audio.hh
    include/support/dummy_audio.hh
    include/support/event_log.hh
    include/support/fake_view.hh
    include/support/font_record.hh
    include/support/game_program.hh
    include/support/header_mutations.hh
    include/support/image_record.hh
    include/support/input_match.hh
    include/support/installed_schemes.hh
    include/support/ltri_encoder.hh
    include/support/level_archive_builder.hh
    include/support/lobby.hh
    include/support/match_checks.hh
    include/support/match_parting.hh
    include/support/match_sound_files.hh
    include/support/match_view_fakes.hh
    include/support/menu_font.hh
    include/support/menu_scene_files.hh
    include/support/menu_sound_files.hh
    include/support/menu_stage_files.hh
    include/support/op_raster.hh
    include/support/own_recording.hh
    include/support/paletted_bmp.hh
    include/support/program_file.hh
    include/support/picture.hh
    include/support/png_builder.hh
    include/support/profile_cases.hh
    include/support/raw_payload.hh
    include/support/recording_sink.hh
    include/support/release_server.hh
    include/support/rounds_rig.hh
    include/support/rubberworm_cases.hh
    include/support/session_links.hh
    include/support/setup_checkpoint.hh
    include/support/sprite_record.hh
    include/support/synthetic_game.hh
    include/support/synthetic_match.hh
    include/support/temp_folder.hh
    include/support/test_archive.hh
    include/support/test_match.hh
    include/support/test_world.hh
    include/support/unique_name.hh
    include/support/virtual_gamepad.hh
    include/support/waiting.hh
    include/support/wave_files.hh
    include/support/weapon_icons_program.hh
    no_dialogs.cc
    silent_audio.cc
)
target_include_directories(wh-test-support PUBLIC include)
target_link_libraries(wh-test-support PUBLIC Catch2::Catch2WithMain)
if(WH_DATASETS_REQUIRED)
    set(wh_datasets_required 1)
else()
    set(wh_datasets_required 0)
endif()
target_compile_definitions(wh-test-support PUBLIC
    WA_GAME_DIR="${WA_GAME_DIR}" WH_RECORDINGS_DIR="${WH_RECORDINGS_DIR}" WH_REPLAYS_DIR="${WH_REPLAYS_DIR}"
    WH_DATASETS_REQUIRED=${wh_datasets_required})
wh_warnings(wh-test-support)
wh_source_groups(wh-test-support)
# Windows gives the main thread 1 MB of stack and Linux 8 MB; an unoptimised
# Debug test keeps each temporary in a slot of its own and can need more.
if(MSVC)
    target_link_options(wh-test-support INTERFACE /STACK:8388608)
endif()
