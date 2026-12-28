# SPDX-License-Identifier: GPL-3.0-or-later
# Every library's libFuzzer targets, a folder each (fuzz/<library>), with the
# seeds each starts from (fuzz/<library>/dataset/<target>).
add_subdirectory(sim)
add_subdirectory(assets)
add_subdirectory(renderer/base)
add_subdirectory(renderer/backend-gpu)
add_subdirectory(audio)
add_subdirectory(protocol)
add_subdirectory(match-setup)
add_subdirectory(controls)
add_subdirectory(match-engine)
add_subdirectory(app/update)
