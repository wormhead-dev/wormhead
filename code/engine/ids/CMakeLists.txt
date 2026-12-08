# SPDX-License-Identifier: GPL-3.0-or-later
# wh-ids: WA.exe 3.8.1's ids that more than one library needs, as enums
# named after what WA.exe calls them: the weapons, the sound effects, the
# speech categories and the sprites (wh-assets loads their files, wh-sim plays
# them and the renderer draws them), a sound made of them (wh-audio resolves
# it) and the weapons' icon resources in WA.exe -- and how WA.exe and Windows
# compare names, folding only ASCII letters -- and what each logic version
# changes in a match's rules (wh-assets, wh-sim and wh-protocol read it).
# Header-only; no dependency on anything else in the project, no global state.
add_library(wh-ids INTERFACE
    include/wh/ids/ascii.hh
    include/wh/ids/sound.hh
    include/wh/ids/sound_ids.hh
    include/wh/ids/sprite_ids.hh
    include/wh/ids/version_mode.hh
    include/wh/ids/weapon.hh
    include/wh/ids/weapon_icons.hh
)
target_include_directories(wh-ids INTERFACE include)
target_compile_features(wh-ids INTERFACE cxx_std_23)
wh_source_groups(wh-ids)

