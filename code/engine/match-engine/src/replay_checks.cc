// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/replay_checks.hh>

#include <wh/match_engine/engine_options.hh>
#include <wh/match_engine/step_feed.hh>
#include <wh/protocol/commands.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/match.hh>
#include <wh/sim/state/match_state.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <utility>

namespace wh::match_engine {

namespace {

namespace commands = protocol::commands;

// The playback formats from which the start is checked, and from which, with
// peers, frame 0 is not told apart.
constexpr std::uint32_t CHECKED_START_FORMAT = 9;
constexpr std::uint32_t PEERS_FORMAT = 13;
// Command 13's reports a frame-0 command may be before the start (word 1).
constexpr std::array<std::int32_t, 4> EARLY_REPORTS = {1, -1, 2, 5};
// Command 112's byte that lets it come before the start with checked sizes.
constexpr std::size_t BLOB_EARLY_BYTE = 8;

std::uint32_t word(const commands::Command& command, std::size_t index) {
    return static_cast<std::uint32_t>(command.payload.word(index));
}

// Ids in WA.exe's checksum set that commands::Id doesn't name.
constexpr std::array<std::int32_t, 6> UNNAMED_CHECKSUM_SET = {43, 96, 97, 99, 102, 119};

// The commands WA.exe takes while a check is due (its checksum set).
bool in_checksum_set(commands::Id id) {
    switch (id) {
    case commands::Id::TEAM_CONTROL:
    case commands::Id::SYNC_CHECKSUM:
    case commands::Id::START_CHECKSUM:
    case commands::Id::LOADING_PERCENT:
    case commands::Id::TIMING_REPORT:
    case commands::Id::TEAM_STATUS:
    case commands::Id::CHAT:
    case commands::Id::PATCHED_EXE_REPORT:
    case commands::Id::CHECKSUM_DISAGREED:
    case commands::Id::PLAYER_LEFT:
    case commands::Id::BAD_PACKET:
    case commands::Id::BAD_COMMANDS:
    case commands::Id::BLOB:
    case commands::Id::PACKETS_SKIPPED:
        return true;
    default:
        return std::ranges::contains(UNNAMED_CHECKSUM_SET, static_cast<std::int32_t>(id));
    }
}

std::uint32_t format_of(const sim::MatchState& match) { return match.settings.container_format; }

// Whether a command may come in frame 0 before command 9 (WA.exe's "Checksum
// Missing in Frame 0").
bool may_precede_start(const sim::MatchState& match, const commands::Command& command) {
    const std::uint8_t teams = match.settings.participant_count;
    switch (command.id) {
    case commands::Id::START_CHECKSUM:
    case commands::Id::LOADING_PERCENT:
        return true;
    default:
        break;
    }

    if (match.setup.checks_command_sizes != 0) {
        if (command.id == commands::Id::CHAT) {
            return teams <= 1;
        }

        return command.id == commands::Id::BLOB && teams > 1 && command.payload.bytes()[BLOB_EARLY_BYTE] == 1;
    }

    if (command.id == commands::Id::CHAT || command.id == commands::Id::TEAM_CONTROL) {
        return true;
    }

    return command.id == commands::Id::TEAM_STATUS && std::ranges::contains(EARLY_REPORTS, command.payload.word(1));
}

}  // namespace

ReplayChecks::ReplayChecks(std::uint32_t start_checksum, std::function<std::uint32_t()> art_checksum)
    : art_checksum_(std::move(art_checksum))
    , start_checksum_(start_checksum + art()) {}

bool ReplayChecks::heard(const sim::MatchState& match, std::span<const FedCommand> fed) {
    if (divergence_) {
        return false;
    }

    // WA.exe makes the start's check due as each step of frame 0 begins,
    // unless an instant replay is showing: a played peer's report that ends a
    // step inside frame 0 makes it due again.
    if (armed_step_ != steps_ && match.data.frame.frame == 0 && match.transient.sync.replaying == 0 &&
        start_due(match)) {
        armed_step_ = steps_;
        due_ = true;
    }

    // A command handed again was taken by no step yet: a check made due
    // since (a step of frame 0 after a played peer's report) is skipped by it
    // as WA.exe dispatches it now. What it checks itself was checked the
    // first time.
    for (const FedCommand& command : fed) {
        before(match, command.command);
        if (!command.again && !take(match, command)) {
            return false;
        }
    }

    // A start checksum no machine shared.
    return !divergence_;
}

bool ReplayChecks::start_due(const sim::MatchState& match) const {
    const std::uint32_t format = format_of(match);
    return format >= CHECKED_START_FORMAT && !(match.settings.peers && format >= PEERS_FORMAT);
}

void ReplayChecks::before(const sim::MatchState& match, const commands::Command& command) {
    if (!due_) {
        return;
    }

    if (match.data.frame.frame == 0 && start_due(match)) {
        if (!may_precede_start(match, command)) {
            due_ = false;
            miss_start();
        }

        return;
    }

    if (in_checksum_set(command.id)) {
        return;
    }

    // The check goes, said from playback format 9 on, and not while the peers
    // have no team in play. Below format 9 WA.exe walks the team markers and
    // may say it too; that path isn't ported, and the replay datasets hold no
    // such recording (formats 12, 19 and 20), so it goes unsaid there.
    due_ = false;
    if (format_of(match) < CHECKED_START_FORMAT ||
        (match.settings.peers && match.transient.active_teams.with_player == 0)) {
        return;
    }

    // With no sync point taken yet the check is still the start's.
    if (sync_frame_) {
        ++missing_checks_;
        missed_syncs_.emplace(*sync_frame_, last_sync_);
    } else {
        miss_start();
    }
}

void ReplayChecks::miss_start() {
    // WA.exe says it each time a step of frame 0 is played again. Here a start
    // that was compared is not missing, and one that is missing is counted
    // once.
    if (!std::exchange(start_settled_, true)) {
        start_missed_ = true;
        ++missing_checks_;
    }
}

bool ReplayChecks::take(const sim::MatchState& match, const FedCommand& fed) {
    const commands::Command& command = fed.command;
    if (command.id == commands::Id::START_CHECKSUM) {
        take_start(match, fed);
    } else if (command.id == commands::Id::CHECKSUM_DISAGREED && divergence_ && word(command, 0) == start_checksum_) {
        // The recording machine's own start differed from another machine's,
        // and wh-sim's is that other one: the match's machines disagreed,
        // not wh-sim.
        divergence_.reset();
        start_disputed_ = true;
    } else if (command.id == commands::Id::SYNC_CHECKSUM) {
        return take_sync(match, fed);
    }

    return true;
}

void ReplayChecks::take_start(const sim::MatchState& match, const FedCommand& fed) {
    const std::uint32_t recorded = word(fed.command, 0);
    const bool late = std::exchange(start_missed_, false);
    const bool on_time = due_ && match.data.frame.frame == 0;
    // With no check due ("Checksum Spurious in Frame N / 0"), or after frame 0
    // ("Checksum Mismatch in Frame N / 0"), WA.exe notes it and compares
    // nothing. The late one of a start that was missing is compared here.
    if (!on_time && !late) {
        ++(due_ ? other_frame_checks_ : spurious_checks_);
        due_ = false;
        return;
    }

    // A late one leaves a sync point's check due, so that is still made.
    due_ = due_ && !on_time;
    start_settled_ = true;
    if (recorded != start_checksum_) {
        fail(Divergence::Kind::START_CHECKSUM, fed.offset, recorded, start_checksum_);
        return;
    }

    start_checked_ = true;
    if (late) {
        ++late_checks_;
    }
}

bool ReplayChecks::take_sync(const sim::MatchState& match, const FedCommand& fed) {
    const commands::Command& command = fed.command;
    const std::uint32_t frame = match.data.frame.frame;
    // The late check of a sync point that was missing, which WA.exe notes as
    // it does any other with none due or for another frame: compared with the
    // checksum of the point its frame names, never with a later point's. A
    // later point's check stays due, so that is still made.
    if (const auto missed = missed_syncs_.find(word(command, 0)); missed != missed_syncs_.end()) {
        const std::uint32_t ours = missed->second;
        missed_syncs_.erase(missed);
        if (word(command, 1) != ours) {
            fail(Divergence::Kind::SYNC_CHECKSUM, fed.offset, word(command, 1), ours);
            return false;
        }

        ++late_checks_;
        last_equal_ = std::max(last_equal_, std::optional(word(command, 0)));
        return true;
    }

    // While a sync point's checksum is missing and no later point's was equal,
    // one for a frame that was no sync point here may be that one, from a
    // machine whose match had gone another way. WA.exe only notes it, but the
    // missing checksum is then not shown to be harmless. Otherwise it is noted
    // here too: a recording can hold checksums that name other frames, and
    // WA.exe notes them without comparing.
    if (!missed_syncs_.empty() && last_equal_ < missed_syncs_.rbegin()->first &&
        !sync_frames_.contains(word(command, 0))) {
        fail(Divergence::Kind::NO_SYNC_POINT, fed.offset, word(command, 1), 0);
        return false;
    }

    // Whatever it says, a checksum takes the check that is due, as in WA.exe:
    // the second of two late ones for the same point uses up a later point's.
    const bool due = std::exchange(due_, false);
    // With peers and no team of theirs in play it is compared with nothing.
    if (match.settings.peers && match.transient.active_teams.with_player == 0) {
        return true;
    }

    // WA.exe notes a check for another frame ("Checksum Mismatch in Frame
    // N / M"), and one with no check due ("Checksum Spurious in Frame N"),
    // and compares nothing.
    if (word(command, 0) != frame) {
        ++(due ? other_frame_checks_ : spurious_checks_);
        return true;
    }

    // A second check of this frame's sync point, or one after a check for
    // another frame took it.
    if (!due && sync_frame_ == frame) {
        ++spurious_checks_;
        return true;
    }

    // A check of this frame where wh-sim took no sync point: the recording's
    // machine took one. (A check due in frame 0 before a sync point is the
    // start's, which a command 8 skips before it gets here.)
    if (!due) {
        fail(Divergence::Kind::NO_SYNC_POINT, fed.offset, word(command, 1), 0);
        return false;
    }

    if (word(command, 1) != last_sync_) {
        fail(Divergence::Kind::SYNC_CHECKSUM, fed.offset, word(command, 1), last_sync_);
        return false;
    }

    ++sync_checks_;
    last_equal_ = frame;
    return true;
}

void ReplayChecks::fail(Divergence::Kind kind, std::size_t offset, std::uint32_t recorded_word, std::uint32_t ours) {
    divergence_ =
        Divergence{.kind = kind, .step = steps_, .recorded = recorded_word, .ours = ours, .command_offset = offset};
}

void ReplayChecks::stepped(const sim::MatchState& match, const TakenStep& taken) {
    ++steps_;
    const std::uint32_t frame = match.data.frame.frame;
    // The step's sync point makes its check due, once: a step that ends with
    // no frame leaves the match in the frame of the point before it.
    if (taken.taken == taken.commands.size() && sim::took_sync_point(match) && sync_frames_.insert(frame).second) {
        last_sync_ = sim::match_checksum(match) + art();
        sync_frame_ = frame;
        due_ = true;
    }
}

}  // namespace wh::match_engine
