# SPDX-License-Identifier: GPL-3.0-or-later
# wh-audio: the match's sound (docs/design/audio.md): sound banks (WA.exe's
# own files through wh-assets), the voices a director starts on a sink, and
# the integer mixer that turns them into stereo PCM. No SDL, no DirectSound,
# no platform headers, no global state; the app feeds its audio device.
add_library(wh-audio STATIC
    include/wh/audio/bank/classic_bank.hh
    include/wh/audio/bank/pcm.hh
    include/wh/audio/bank/sound_bank.hh
    include/wh/audio/classic/ambience.hh
    include/wh/audio/classic/classic_director.hh
    include/wh/audio/classic/followed_sounds.hh
    include/wh/audio/classic/stereo.hh
    include/wh/audio/classic/voice_pool.hh
    include/wh/audio/director/director.hh
    include/wh/audio/director/listener.hh
    include/wh/audio/director/match_view.hh
    include/wh/audio/director/renumbering.hh
    include/wh/audio/director/rollback_sounds.hh
    include/wh/audio/frontend/button_sounds.hh
    include/wh/audio/frontend/menu_loop.hh
    include/wh/audio/frontend/previews.hh
    include/wh/audio/mixer/levels.hh
    include/wh/audio/mixer/mixer.hh
    include/wh/audio/mixer/voice_sink.hh
    include/wh/audio/music/music_player.hh
    include/wh/audio/music/music_sink.hh
    src/bank/classic_bank.cc
    src/bank/pcm.cc
    src/classic/ambience.cc
    src/classic/classic_director.cc
    src/classic/followed_sounds.cc
    src/classic/stereo.cc
    src/classic/voice_pool.cc
    src/director/match_view.cc
    src/director/renumbering.cc
    src/director/rollback_sounds.cc
    src/frontend/button_sounds.cc
    src/frontend/menu_loop.cc
    src/frontend/previews.cc
    src/mixer/levels.cc
    src/mixer/mixer.cc
    src/music/music_player.cc
)
target_include_directories(wh-audio PUBLIC include PRIVATE src)
target_compile_features(wh-audio PUBLIC cxx_std_23)
target_link_libraries(wh-audio PUBLIC wh-assets wh-ids wh-sim PRIVATE wh-math)
wh_warnings(wh-audio)
wh_source_groups(wh-audio)
