// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::ReplayChecks -- the checks WA.exe's engine makes of a
// .WAgame's stream as it plays it, for whoever steps the engine: play_back, or
// a front end that shows the match. A check is due at the start and after each
// sync point. Command 9 makes the start's: its word is the start checksum.
// Command 8 makes a sync point's: its first word is the frame counter when the
// point was taken, its second the checksum it took. A command outside WA.exe's
// checksum set that comes while a check is due means the recording skipped it:
// WA.exe says so ("Checksum Missing in Frame N") and plays on, the check no
// longer due. A recording whose host left just as a sync point fell due is
// one: its checksum comes a frame late. A command 8 or 9 for another frame, or
// with no check due, is compared with nothing, as WA.exe only notes it; either
// way the check is no longer due. The one exception is ours: the late checksum
// of a check that was missing is compared with what wh-sim had at that check,
// so a match that differs there is still caught. While one is missing, and
// no later sync point's checksum was equal, a checksum for a frame that was no
// sync point fails too. Which checks WA.exe
// makes follows the recording's container format (the settings'
// container_format).
#pragma once

#include <wh/match_engine/engine_options.hh>
#include <wh/match_engine/step_feed.hh>
#include <wh/protocol/commands.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>

namespace wh::match_engine {

// The first check that failed.
struct Divergence {
    enum class Kind : std::uint8_t {
        START_CHECKSUM,  // command 9's word 0
        SYNC_CHECKSUM,   // command 8's word 1 against its sync point's checksum
        NO_SYNC_POINT,   // a command 8 for a frame with no sync point of wh-sim's to check: the match's
                         // frame, or any while a sync point's checksum is missing and no later one was equal
    };
    Kind kind = Kind::START_CHECKSUM;
    std::size_t step = 0;            // the step the command was taken in, from 0
    std::uint32_t recorded = 0;      // the command's word
    std::uint32_t ours = 0;          // wh-sim's value
    std::size_t command_offset = 0;  // in the body

    friend bool operator==(const Divergence&, const Divergence&) = default;
};

class ReplayChecks {
public:
    // `start_checksum` is wh-sim's of the match as set up. Below logic version
    // 33 the checksums add the landscape's art, which wh-sim does not keep:
    // `art_checksum` gives its part as the match has left it, asked here and
    // at each sync point.
    explicit ReplayChecks(std::uint32_t start_checksum, std::function<std::uint32_t()> art_checksum = {});

    // A step's commands as the engine is about to take them
    // (EngineOptions::before_step, StepAhead::fed), each compared the first
    // time a step is handed it; one handed again can still skip a check due
    // since. False from the first check that failed on: nothing is checked
    // after it.
    bool heard(const sim::MatchState& match, std::span<const FedCommand> fed);

    // A step the engine took (EngineOptions::after_step): its sync point's
    // checksum is the next command 8's to match.
    void stepped(const sim::MatchState& match, const TakenStep& taken);

    [[nodiscard]] const std::optional<Divergence>& divergence() const { return divergence_; }

    // The steps taken so far.
    [[nodiscard]] std::size_t steps() const { return steps_; }

    // Command 8s that came when due and matched. Late ones are in
    // late_checks().
    [[nodiscard]] std::size_t sync_checks() const { return sync_checks_; }

    // Command 8s and 9s for another frame while a check was due, which
    // WA.exe notes without comparing.
    [[nodiscard]] std::size_t other_frame_checks() const { return other_frame_checks_; }

    // Command 8s and 9s with no check due (a second for the same point, say),
    // which WA.exe notes without comparing. A late check is not among them.
    [[nodiscard]] std::size_t spurious_checks() const { return spurious_checks_; }

    // Checks the recording skipped while they were due, as WA.exe says of
    // them ("Checksum Missing in Frame N"). The start's counts once, and not
    // when frame 0 is played again after its checksum was compared.
    [[nodiscard]] std::size_t missing_checks() const { return missing_checks_; }

    // Missing checks whose checksum came later and matched. The others never
    // came.
    [[nodiscard]] std::size_t late_checks() const { return late_checks_; }

    // A command 9 was taken and matched, late or not.
    [[nodiscard]] bool start_checked() const { return start_checked_; }

    // A command 9 that differed, with a command 107 in its step carrying
    // wh-sim's start checksum: the recorded match's own machines disagreed.
    [[nodiscard]] bool start_disputed() const { return start_disputed_; }

private:
    // A command as WA.exe takes it. False at a check no later command of the
    // step can settle.
    bool take(const sim::MatchState& match, const FedCommand& fed);
    // A command 9.
    void take_start(const sim::MatchState& match, const FedCommand& fed);
    // A command 8.
    bool take_sync(const sim::MatchState& match, const FedCommand& fed);
    // A played recording's start is due in frame 0 from the format that
    // checks it, unless its peers' frames aren't told apart there.
    [[nodiscard]] bool start_due(const sim::MatchState& match) const;
    // What WA.exe checks before any command while a check is due: whether the
    // command skips it.
    void before(const sim::MatchState& match, const protocol::commands::Command& command);
    // The recording was made with peers and no team of a player's is in play,
    // as the match stands or since a surrender earlier in the step heard.
    [[nodiscard]] bool peers_out_of_play(const sim::MatchState& match) const;
    // The start's check is missing, said once.
    void miss_start();
    void fail(Divergence::Kind kind, std::size_t offset, std::uint32_t recorded_word, std::uint32_t ours);

    [[nodiscard]] std::uint32_t art() const { return art_checksum_ ? art_checksum_() : 0; }

    std::function<std::uint32_t()> art_checksum_;
    std::uint32_t start_checksum_;
    // The checksum of wh-sim's last sync point.
    std::uint32_t last_sync_ = 0;
    std::optional<Divergence> divergence_;
    // The last team of a player's in play surrendered in the step heard.
    bool surrendered_ = false;
    // A check is due.
    bool due_ = false;
    // The step the start's check was last made due in.
    std::optional<std::size_t> armed_step_;
    // The frame of wh-sim's last sync point.
    std::optional<std::uint32_t> sync_frame_;
    // The frames of all its sync points.
    std::set<std::uint32_t> sync_frames_;
    // The start's check was missing, and its command 9 has not come since.
    bool start_missed_ = false;
    // The start's checksum was compared, or its check was missing.
    bool start_settled_ = false;
    // The sync points whose check was missing and has not come since: each
    // one's frame and wh-sim's checksum there.
    std::map<std::uint32_t, std::uint32_t> missed_syncs_;
    // The frame of the last sync point whose checksum was equal, late or not.
    std::optional<std::uint32_t> last_equal_;
    std::size_t steps_ = 0;
    std::size_t sync_checks_ = 0;
    std::size_t other_frame_checks_ = 0;
    std::size_t spurious_checks_ = 0;
    std::size_t missing_checks_ = 0;
    std::size_t late_checks_ = 0;
    bool start_checked_ = false;
    bool start_disputed_ = false;
};

}  // namespace wh::match_engine
