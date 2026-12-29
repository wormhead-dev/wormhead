// SPDX-License-Identifier: GPL-3.0-or-later
// The rounds of simultaneous turns on a match as it plays: each player
// records a turn on a private copy of the match (the recording stage), the
// recording goes to the round's exchange, everybody's recordings play out
// together on the real match, and the next round opens. Over a network the
// flow drives itself around each displayed frame: it starts the recording as
// a round takes commits, submits it once it is done, and starts the play-out
// with what the exchange closed the round with. No clock is kept here: the
// private match ends its own turn, and the host's exchange decides how long
// the others are waited for.
#pragma once

#include <match/engine_timing.hh>
#include <rounds/recording_stage.hh>
#include <rounds/round_playback.hh>
#include <rounds/team_controls.hh>
#include <world/match_world.hh>

#include <wh/controls/devices/devices.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/rounds/lost_turn.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/round_messages.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace wh::game {

struct MatchPlay;

class RoundFlow {
public:
    explicit RoundFlow(MatchPlay& play);
    RoundFlow(const RoundFlow&) = delete;
    RoundFlow& operator=(const RoundFlow&) = delete;
    RoundFlow(RoundFlow&&) = delete;
    RoundFlow& operator=(RoundFlow&&) = delete;
    ~RoundFlow();

    // Before a displayed frame of a simultaneous online match: a round that
    // newly takes commits gets its recording stage, so that the first frame's
    // input is recorded, or an empty commit at once for a player with nothing
    // to play.
    void before_frame();
    // The displayed frame, when it is the rounds': of the recording stage, of
    // the play-out, or of a simultaneous online match that waits for the
    // others. False for any other frame, which the match runs itself.
    [[nodiscard]] bool frame(std::uint64_t now_ms, controls::Devices& devices);
    // After the frame: the recording is finished and submitted once it is done
    // (recording_done), or discarded if the round went on without it.
    void after_frame();

    // The recording stage, the play-out and the round's exchange, as Match's
    // functions of the same names tell them (wh/game/match/match.hh).
    [[nodiscard]] std::expected<void, std::string> start_recording_stage();
    [[nodiscard]] bool recording_stage() const;
    [[nodiscard]] std::expected<RoundInput, std::string> finish_recording_stage();
    [[nodiscard]] std::expected<void, std::string> play_out(const RoundInputs& inputs, std::size_t round);
    [[nodiscard]] bool playing_out() const;
    [[nodiscard]] bool play_out_done() const;
    [[nodiscard]] std::int32_t online_local_team() const;
    [[nodiscard]] std::size_t recording_stage_frames() const;
    [[nodiscard]] bool recording_done() const;
    [[nodiscard]] bool recording_closed_early() const;
    [[nodiscard]] std::optional<std::uint64_t> recording_left_ms() const;
    [[nodiscard]] bool simultaneous() const;
    [[nodiscard]] std::uint32_t round_number() const;
    [[nodiscard]] std::uint16_t max_round_frames() const;
    [[nodiscard]] bool online_round_submitted() const;
    [[nodiscard]] protocol::session::RoundPhase online_round_phase() const;
    [[nodiscard]] std::expected<std::size_t, std::string> submit_online_round(const RoundInput& input);
    [[nodiscard]] std::expected<std::size_t, std::string> submit_online_round(
        const RoundInput& input, const protocol::session::RoundNonce& nonce);
    [[nodiscard]] const std::vector<protocol::session::RoundFault>& last_round_faults() const;
    [[nodiscard]] std::optional<std::uint32_t> last_round_faults_round() const;
    [[nodiscard]] bool last_round_left_out() const;
    [[nodiscard]] const std::vector<std::uint8_t>& parted_peers() const;

    // True while waiting on other peers' commits or reveals before play-out.
    [[nodiscard]] bool waiting_for_others() const { return waiting_; }

    // The peer faults reported for the most recently started play-out round,
    // at most once per round; empty before the first play-out, when a round
    // has no faults, or on repeated calls for the same round.
    [[nodiscard]] std::vector<protocol::session::RoundFault> take_new_round_faults();
    // What became of the player's turn when the others don't see all of it or
    // it ended before its time, once for each such turn.
    [[nodiscard]] std::optional<LostTurn> take_lost_turn();
    // The peers whose match has parted from this machine's (parted_peers),
    // once in a match: from then on it differs in every round.
    [[nodiscard]] std::vector<std::uint8_t> take_parted_peers();

    // The recording stage while it records, whose world and sound are the
    // ones shown and heard then; else none.
    [[nodiscard]] RecordingStage* stage() { return stage_.get(); }

    [[nodiscard]] const RecordingStage* stage() const { return stage_.get(); }

    // The times of the frame shown: the recording stage's while it records,
    // else the match's own.
    [[nodiscard]] FrameTimes times() const;

private:
    // The private recording stage's frame and the play-out's frame.
    void advance_stage(std::uint64_t now, controls::Devices& devices);
    void advance_play_out(std::uint64_t now, controls::Devices& devices);
    // A frame of a simultaneous online match that neither records nor plays
    // out: it waits for the others, or for its own end.
    void advance_waiting(std::uint64_t now_ms, controls::Devices& devices);
    // A displayed frame's stage steps, as many as the stage clock makes due,
    // until the real time they took passes what the game allows: the number
    // run.
    [[nodiscard]] std::size_t run_stage_frames();
    void stage_tick_display(std::size_t ticks);
    // A round's play-out starts on the real match: `inputs` played together
    // from the round's start, in the order of teams `round` gives, with each
    // team's kept controls. The clock and its timing start over, so the time
    // the round took to come gives no frames to catch up.
    void begin_play_out(const RoundInputs& inputs, std::size_t round);
    // An online round's play-out: begin_play_out with what its session
    // closed the round with, after the players who left are taken out.
    void start_online_play_out(const protocol::session::RoundResult& result);
    // Compares what each peer's match was as it recorded with this one.
    void check_peers_match(const protocol::session::RoundResult& result);
    void end_play_out();

    void clear();
    void reset_for_round();
    void submit_empty();
    void submit_recorded();
    void lose_turn();
    void refresh_waiting();

    MatchPlay& play_;
    // The round's play-out, when active.
    std::unique_ptr<RoundPlayback> playback_;
    // Each team's controls as the last play-out left them, which the next
    // round's recording and play-out go on from.
    TeamControls team_controls_;
    bool play_out_finished_ = false;
    std::vector<protocol::session::RoundFault> last_round_faults_;
    std::optional<std::uint32_t> last_round_faults_round_;
    bool last_round_left_out_ = false;
    // The peers whose match was not this one at the last round's start.
    std::vector<std::uint8_t> parted_peers_;

    // The round the flow drives now, and what it has done in it.
    std::optional<std::uint32_t> active_round_;
    std::optional<std::uint32_t> announced_fault_round_;
    std::optional<std::uint32_t> announced_left_out_round_;
    std::optional<LostTurn> lost_turn_;
    bool submitted_ = false;
    bool discarded_ = false;
    bool failed_submit_ = false;
    bool waiting_ = false;
    bool parted_announced_ = false;

    // The recording stage's own clock and display ticks, so the real match's
    // display timing stays as it was before the stage.
    EngineTiming stage_timing_;
    std::uint64_t stage_now_ms_ = 0;
    FrameClock stage_clock_;
    std::uint32_t stage_ticks_shown_ = 0;
    std::uint32_t stage_time_shown_ = 0;
    // Declared last, so the stage is destroyed before anything it borrows.
    std::unique_ptr<RecordingStage> stage_;
};

}  // namespace wh::game
