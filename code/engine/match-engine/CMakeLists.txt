# SPDX-License-Identifier: GPL-3.0-or-later
# wh-match-engine: the engine of a match this machine plays, around wh-sim's step
# (wh::match_engine::Engine): the commands it puts together for each step, the
# sync points' checksums, the network frame, the instant replay, a
# recording's playback (its commands cut into steps by wh::match_engine::StepFeed),
# the round's end, how far a match's loading has gone (LoadProgress), and
# each percent of it sent to an online round's other machines (tell_loading).
add_library(wh-match-engine STATIC
    include/wh/match_engine/engine.hh
    include/wh/match_engine/engine_options.hh
    include/wh/match_engine/hidden_script.hh
    include/wh/match_engine/instant_replay.hh
    include/wh/match_engine/load_progress.hh
    include/wh/match_engine/network.hh
    include/wh/match_engine/playback.hh
    include/wh/match_engine/recorded_steps.hh
    include/wh/match_engine/recording.hh
    include/wh/match_engine/rejoin_point.hh
    include/wh/match_engine/replay_checks.hh
    include/wh/match_engine/replay_steps.hh
    include/wh/match_engine/round_end.hh
    include/wh/match_engine/step_feed.hh
    include/wh/match_engine/tell_loading.hh
    src/engine.cc
    src/instant_replay.cc
    src/load_progress.cc
    src/network_frame.cc
    src/playback.cc
    src/hidden_script.cc
    src/network_commands.hh
    src/recorded_steps.cc
    src/recording.cc
    src/realtime_frame.cc
    src/rejoin_point.cc
    src/replay_checks.cc
    src/replay_steps.cc
    src/round_end.cc
    src/step_feed.cc
    src/tell_loading.cc
)
target_include_directories(wh-match-engine PUBLIC include PRIVATE src)
target_compile_features(wh-match-engine PUBLIC cxx_std_23)
target_link_libraries(wh-match-engine PUBLIC wh-sim wh-protocol PRIVATE wh-math)
wh_warnings(wh-match-engine)
wh_source_groups(wh-match-engine)
