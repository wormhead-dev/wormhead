// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's frames over a network (network.hh): the network frame's steps
// and the round's end that waits for the peers.
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/recording.hh>
#include <wh/protocol/session/session.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/match.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/player_command.hh>
#include <wh/sim/messages/sync_command.hh>
#include <wh/sim/state/realtime.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <iterator>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "network_commands.hh"

namespace wh::match_engine {

namespace {

using protocol::session::LeaveReason;
using protocol::session::Session;
// A peer's send backlog, in percent, past which it lags, and past which it
// holds the frame.
constexpr std::int32_t LAGGING_BACKLOG = 40;
constexpr std::int32_t HOLDING_BACKLOG = 70;
// The round's end waits and the network quit: the frames a peer may lag at the
// end.
constexpr std::int32_t ROUND_END_WAITS = 1000;
// The network quit's report of the quitting player: code 1, its leaving.
constexpr std::int32_t QUIT_REPORT = std::to_underlying(sim::PeerReportCode::CODE_1);
// The quitting team in play steps until the team's worm is out of play, with
// no bound in WA.exe.
constexpr std::size_t MOST_QUIT_STEPS = 1000;
// Commands 110 and 111 leave their player for reason 9, which changes nothing.
constexpr sim::LeaveReason STATUS_ONLY = sim::LeaveReason::REASON_9;
// Command 119 keeps the word's low 24 bits.
constexpr std::uint32_t QUIT_WORD_BITS = 0xFFFFFF;
// The checksum reports' subtypes and the socket error's.
enum class ReportKind : std::uint8_t {
    SOCKET = 1,
    CHECKSUMS_DIFFER = 2,
    CHECKSUM_UNEXPECTED = 3,
};
constexpr std::int32_t SOCKET_ERROR_BASE = 10000;
// From logic version 121 the reports go out as command 112; below it a
// checksum's goes out as a chat line.
constexpr std::int32_t REPORTS_SENT_FROM = 121;

// A command's payload read as T; past the payload the game's values are
// unset, the library's 0.
template <sim::WordLayout T>
T decode(const sim::Command& command) {
    return sim::decode<T>({.id = command.id, .payload = command.payload, .size = command.size});
}

void put_word(std::span<std::uint8_t> bytes, std::size_t at, std::uint32_t value) {
    for (std::size_t index = 0; index < 4; ++index) {
        bytes[at + index] = static_cast<std::uint8_t>(value >> (8 * index));
    }
}

}  // namespace

// A command of a peer's queue, its size the block's less its id.
sim::Command command_of(std::span<const std::uint8_t> block) {
    const protocol::session::InboundCommand inbound = protocol::session::inbound_command(block);
    sim::Command command{.id = static_cast<sim::MessageId>(inbound.id),
                         .size = static_cast<std::int32_t>(inbound.payload.size())};
    command.payload.resize((inbound.payload.size() + 3) / 4);
    const std::span<std::byte> bytes = std::as_writable_bytes(std::span{command.payload});
    std::ranges::transform(inbound.payload, bytes.begin(), [](std::uint8_t byte) { return std::byte{byte}; });
    return command;
}

EngineFrame Engine::network_frame(Session& session, LiveInput& input) {
    if (round_end_.stopped()) {
        return {.steps = 0, .outcome = FrameOutcome::ENDED};
    }

    // With an event sink RecordEngineFrame runs ProcessTeamTurnActions, then
    // RunRoundEndPhase1. ProcessEngineFrame records no engine
    // frame once the round ends as a quit or a draw. Under the
    // realtime rule a match taken ahead of its peers' parts is not over yet,
    // nor a hidden move's copy.
    std::size_t steps = 0;

    if (round_end_.engine_steps()) {
        steps = team_turn_actions(session, input);

        if (realtime_.ahead.empty() && !hidden_ && !hidden_playback_ && round_end_.check_round_over_online(match_)) {
            begin_round_end_wait(session);
        }
    }

    // ProcessEngineFrame's phase switch: RunRoundEndPhase2, RunRoundEndPhase3
    // or RunRoundEndPhase4.
    if (round_end_.waiting()) {
        round_end_wait(session);
    } else if (round_end_.leaving()) {
        round_end_leave(session);
    } else {
        static_cast<void>(round_end_.fade_frame());
    }

    if (round_end_.stopped()) {
        return {.steps = steps, .outcome = FrameOutcome::ENDED};
    }

    return {.steps = steps, .outcome = steps != 0 ? FrameOutcome::STEPPED : FrameOutcome::HELD};
}

// The steps the frame takes.
std::size_t Engine::team_turn_actions(Session& session, LiveInput& input) {
    // The socket errors since the last frame, each reported as WA.exe's
    // session reports them as they happen: {1, the slot, the
    // frame, the error less 10000, the call}.
    for (const protocol::session::SocketReport& socket : session.take_reports()) {
        std::array<std::uint8_t, 12> bytes{};
        bytes[0] = std::to_underlying(ReportKind::SOCKET);
        put_word(bytes, 1, static_cast<std::uint32_t>(socket.slot));
        put_word(bytes, 5, match_.data.frame.frame);
        const auto error = static_cast<std::uint16_t>(socket.error - SOCKET_ERROR_BASE);
        bytes[9] = static_cast<std::uint8_t>(error);
        bytes[10] = static_cast<std::uint8_t>(error >> 8);
        bytes[11] = static_cast<std::uint8_t>(socket.call);
        report(bytes);
    }

    if (session.host()) {
        count_away(session);
    }

    send_start_checksum(session);
    realtime_transitions(session);
    take_control_commands(session);
    pass_stale_parts(session);

    // A peer that does not lag has its waits back.
    const std::size_t peers = std::min(session.peers(), NETWORK_PEERS);
    for (std::size_t peer = 0; peer < peers; ++peer) {
        PeerWait& wait = network_.peers.at(peer);
        if (!wait.lagging) {
            wait.backlog_countdown = sim::FRAMES_A_SECOND * match_.settings.lag_wait_seconds;
            wait.step_countdown = wait.backlog_countdown;
        }
    }

    if (backlog_holds(session)) {
        return 0;
    }

    send_chat(session);

    // The panel's queued weapon,
    // wh-input's.
    if (connecting_holds(session)) {
        return 0;
    }

    const bool start_awaited = std::ranges::any_of(
        std::span(network_.peers).first(peers), [](const PeerWait& wait) { return wait.start == StartCheck::WAITING; });
    if (start_awaited) {
        wait_for_start_checksums(session);
        return 0;
    }

    if (hidden_playback_) {
        return hidden_playback_step();
    }

    if (hidden_ || (realtime_.ahead.empty() && sim::realtime_turn(match_) && sim::hidden_move(match_))) {
        return hidden_actions(session, input);
    }

    if (!realtime_.ahead.empty() || sim::realtime_turn(match_)) {
        return realtime_actions(session, input);
    }

    const sim::ActiveTeams& active = match_.transient.active_teams;
    if (active.remote == 0) {
        // No team of another machine's player in play: this machine's step,
        // sent while one of its own is.
        std::ranges::move(commit_step(input, producing_peers(session)), std::back_inserter(step_queue_));

        if (active.local > 0) {
            send(session, std::vector<sim::Command>(step_queue_.begin(), step_queue_.end()));
        }
    } else {
        // The pending sync checksum waits for the peer's (+0x270 at -1), and
        // the timing report starts over (+0xE0).
        timing_started_ = 0;
        const auto player = static_cast<std::size_t>(active.last_player);
        if (player >= peers) {
            note("a team in play of a player outside the session");
            return 0;
        }

        static_cast<void>(take_active_commands(session, player, step_queue_));
        PeerWait& wait = network_.peers.at(player);

        if (step_queue_.empty()) {
            ++network_.held_frames;

            if (!session.playing(player)) {
                return quit_absent_team();
            }

            wait_for_step(session, player);
            return 0;
        }

        wait.lagging = false;
    }

    send_reports(session);
    const std::size_t steps = step_from_queue(session, input);
    network_.held_frames = 0;
    return steps;
}

// The host, or a client for the host, gives up a player whose step has not
// come once its countdown runs out.
void Engine::wait_for_step(Session& session, std::size_t player) {
    PeerWait& wait = network_.peers.at(player);
    wait.lagging = true;
    const bool counts = player == 0 || match_.settings.local_player == 0;
    if (counts && --wait.step_countdown <= 0) {
        wait.lagging = false;
        static_cast<void>(session.set_peer_state(player, LeaveReason::TIMED_OUT));
    }
}

// Once: the start's checksum goes out and
// is recorded, then the module report.
void Engine::send_start_checksum(Session& session) {
    if (!network_.start_unsent) {
        return;
    }

    const std::uint32_t checksum = sim::match_checksum(match_);
    const std::vector<sim::Command> start{
        {.id = sim::MessageId::START_CHECKSUM, .payload = {static_cast<std::int32_t>(checksum)}, .size = 4}};
    send(session, start);
    session.drain_now();
    network_.start_unsent = false;
    sync_checksum_ = checksum;
    record(start.front());
    record_module_report();
}

// Each peer's control commands from
// the front of its queue, up to its first other command.
void Engine::take_control_commands(Session& session) {
    const std::size_t peers = std::min(session.peers(), NETWORK_PEERS);
    for (std::size_t peer = 0; peer < peers; ++peer) {
        take_control(session, peer);
    }
}

void Engine::take_control(Session& session, std::size_t peer) {
    const auto player = static_cast<std::int32_t>(peer);
    PeerWait& wait = network_.peers.at(peer);

    for (bool taking = true; taking && !session.inbound(peer).empty();) {
        const sim::Command command = command_of(session.inbound(peer).front());
        switch (command.id) {
        case sim::MessageId::TEAM_CONTROL:
            session.pop_inbound(peer);
            record(command);
            sim::peer_reached_end(match_, player);
            break;
        case sim::MessageId::START_CHECKSUM:
            session.pop_inbound(peer);

            // The peer's start against this machine's, worked out again
            // the frames wait for every peer's, so the match
            // has not moved since.
            if (wait.start == StartCheck::WAITING) {
                const std::uint32_t checksum = decode<sim::StartChecksum>(command).checksum;
                if (checksum == sim::match_checksum(match_)) {
                    wait.start = StartCheck::AGREED;
                } else {
                    wait.start = StartCheck::REFUSED;
                    record({.id = sim::MessageId::CHECKSUM_DISAGREED,
                            .payload = {static_cast<std::int32_t>(checksum), player},
                            .size = 8});
                    static_cast<void>(session.set_peer_state(peer, LeaveReason::LEFT));
                }

                wait.lagging = false;
            }

            break;
        case sim::MessageId::LOADING_PERCENT:
            session.pop_inbound(peer);

            if (wait.start == StartCheck::WAITING) {
                wait.loading_percent = decode<sim::LoadingPercent>(command).percent;
                wait.start_countdown = sim::FRAMES_A_SECOND * match_.settings.start_wait_seconds;
                network_.loading_heard = true;
            }

            break;
        case sim::MessageId::TEAM_STATUS:
            session.pop_inbound(peer);
            record(command);
            sim::peer_reported(match_, player, decode<sim::PlayerReport>(command).code);

            // On the host, the player's quit: its teams wait for it no more.
            if (decode<sim::PlayerReport>(command).code == sim::PeerReportCode::CODE_1) {
                quits_ |= 1U << peer;
            }

            break;
        case sim::MessageId::CHAT:
            session.pop_inbound(peer);
            heard_lines_.push_back(command);
            hear_line(command);
            break;
        case sim::MessageId::PLAYER_LEFT:
            session.pop_inbound(peer);
            record(command);
            sim::peer_left(match_, player, decode<sim::PlayerLeft>(command).reason);
            break;
        case sim::MessageId::BAD_PACKET:
        case sim::MessageId::BAD_COMMANDS:
        case sim::MessageId::PACKETS_SKIPPED:
            // Status lines and reports: the front end's
            // (FormatTeamStatusMessage, HandleCommand112Action).
            session.pop_inbound(peer);
            record(command);
            break;
        case sim::MessageId::BLOB:
            // A hidden move's blob waits for its move, and one of a move over
            // is passed over.
            if (const std::optional<HiddenBlob> hidden = hidden_blob(match_, command)) {
                taking = hidden->turn < hidden_from_;

                if (taking) {
                    session.pop_inbound(peer);
                }

                break;
            }

            // A realtime part's header starts the peer's next part.
            taking = !part_header(match_, command).has_value();

            if (taking) {
                session.pop_inbound(peer);
                record(command);
            }

            break;
        default:
            taking = false;
            break;
        }
    }
}

// The queue of the player whose team
// is in play, up to its first frame, onto the step's (or under the realtime
// rule onto the player's part); its control commands are taken as they come.
bool Engine::take_active_commands(Session& session, std::size_t peer, std::deque<sim::Command>& into) {
    const auto player = static_cast<std::int32_t>(peer);
    const std::size_t count = session.inbound(peer).count();
    for (std::size_t taken = 0; taken < count; ++taken) {
        sim::Command command = command_of(session.inbound(peer).front());
        session.pop_inbound(peer);

        switch (command.id) {
        case sim::MessageId::TEAM_CONTROL:
            record(command);
            sim::peer_reached_end(match_, player);
            break;
        case sim::MessageId::START_CHECKSUM:
        case sim::MessageId::LOADING_PERCENT:
            break;
        case sim::MessageId::TEAM_STATUS:
            record(command);
            sim::peer_reported(match_, player, decode<sim::PlayerReport>(command).code);
            break;
        case sim::MessageId::CHAT:
            heard_lines_.push_back(command);
            hear_line(command);
            break;
        case sim::MessageId::PLAYER_LEFT:
            record(command);
            sim::peer_left(match_, player, decode<sim::PlayerLeft>(command).reason);
            break;
        case sim::MessageId::BAD_PACKET:
        case sim::MessageId::BAD_COMMANDS:
            record(command);
            sim::peer_left(match_, player, STATUS_ONLY);
            break;
        case sim::MessageId::PACKETS_SKIPPED:
            record(command);
            break;
        case sim::MessageId::BLOB:
            // A realtime part's header goes with the part.
            if (part_header(match_, command)) {
                into.push_back(command);
            } else {
                record(command);
            }

            break;
        default:
            // The host's timing report may be a player's quit
            if (command.id == sim::TimingReport::ID && peer == 0) {
                const auto report = decode<sim::TimingReport>(command);
                if (const auto quitting = sim::quit_in_timing_report(match_, report.timing, report.size)) {
                    const auto rest =
                        static_cast<std::int32_t>(static_cast<std::uint32_t>(report.timing) & QUIT_WORD_BITS);
                    command = {.id = sim::MessageId::PLAYER_QUITS, .payload = {*quitting, rest}, .size = 8};
                }
            }

            into.push_back(command);
            break;
        }

        if (command.id == sim::MessageId::FRAME) {
            return true;
        }
    }

    return false;
}

// The peers' backlogs: on a client the host's backlog, on the host every
// peer's. Whether it holds the frame.
bool Engine::backlog_holds(Session& session) {
    const std::size_t peers = session.host() ? std::min(session.peers(), NETWORK_PEERS) : 1;
    std::int32_t holding = 0;
    for (std::size_t peer = 0; peer < peers; ++peer) {
        const std::int32_t backlog = session.send_backlog(peer);
        PeerWait& wait = network_.peers.at(peer);
        if (backlog > LAGGING_BACKLOG) {
            wait.lagging = true;

            if (--wait.backlog_countdown > 0) {
                if (backlog > HOLDING_BACKLOG) {
                    ++holding;
                }

                continue;
            }

            static_cast<void>(session.set_peer_state(peer, LeaveReason::BACKLOG_RAN_OUT));
        }

        wait.lagging = false;
    }

    return holding != 0;
}

// A peer still connecting holds the frame until its countdown runs out.
bool Engine::connecting_holds(Session& session) {
    const std::size_t peers = session.host() ? std::min(session.peers(), NETWORK_PEERS) : 1;
    std::int32_t holding = 0;
    for (std::size_t peer = 0; peer < peers; ++peer) {
        if (!session.connecting(peer)) {
            continue;
        }

        PeerWait& wait = network_.peers.at(peer);
        if (wait.start_countdown <= 0) {
            static_cast<void>(session.set_peer_state(peer, LeaveReason::TIMED_OUT));
        } else {
            ++holding;
            --wait.start_countdown;
        }
    }

    return holding != 0;
}

// The peers whose start checksum has not come; the host, or a client for the
// host, gives one up once its countdown runs out, and one gone is refused.
void Engine::wait_for_start_checksums(Session& session) {
    const std::size_t peers = std::min(session.peers(), NETWORK_PEERS);
    for (std::size_t peer = 0; peer < peers; ++peer) {
        PeerWait& wait = network_.peers.at(peer);
        if (wait.start != StartCheck::WAITING) {
            continue;
        }

        if (!session.present(peer)) {
            wait.start = StartCheck::REFUSED;
            continue;
        }

        if (!session.host() && peer != 0) {
            continue;
        }

        if (wait.start_countdown <= 0) {
            static_cast<void>(session.set_peer_state(peer, LeaveReason::TIMED_OUT));
        } else {
            --wait.start_countdown;
        }
    }
}

// The chat line's lines, unless the round's end waits for the peers: sent, at
// once while no team of this machine's player is in play, and dispatched here.
void Engine::send_chat(Session& session) {
    if (pending_lines_.empty() || round_end_.waiting()) {
        return;
    }

    const std::vector<sim::Command> lines = std::exchange(pending_lines_, {});
    send(session, lines);

    if (match_.transient.active_teams.local == 0) {
        session.drain_now();
    }

    for (const sim::Command& line : lines) {
        heard_lines_.push_back(line);
        hear_line(line);
    }
}

// The team in play, whose player no longer plays, quits here as on every
// machine, {43, the team} then frames until its worm is out of play. Nothing
// is sent.
std::size_t Engine::quit_absent_team() {
    const std::int32_t team = match_.transient.active_teams.last_team;
    const std::vector<sim::Command> quit{{.id = sim::MessageId::SURRENDER, .payload = {team}, .size = 4},
                                         {.id = sim::MessageId::FRAME}};
    const std::vector<sim::Command> frame{{.id = sim::MessageId::FRAME}};
    const auto in_play = [&] {
        const auto& teams = match_.data.teams.teams;
        return team >= 1 && static_cast<std::size_t>(team) <= teams.size() &&
               teams.at(static_cast<std::size_t>(team - 1)).active_worm != 0;
    };
    static_cast<void>(take_step(quit, {}, false));
    std::size_t steps = 1;

    while (in_play()) {
        if (steps == MOST_QUIT_STEPS) {
            note("a quit team whose worm stays in play");
            break;
        }

        static_cast<void>(take_step(frame, {}, false));
        ++steps;
    }

    return steps;
}

// The step's queue: what the step leaves waits for the next; a peer's sync
// checksum that differs drops the rest.
std::size_t Engine::step_from_queue(Session& session, LiveInput& input) {
    sim::LocalInput keys = input.keys(match_);
    keys.peers = peers_of(session);
    check_sync(session, keys.ends_after);
    const std::vector<sim::Command> commands(step_queue_.begin(), step_queue_.end());
    const std::size_t taken = take_step(commands, keys, false);

    if (keys.ends_after) {
        step_queue_.clear();
    } else {
        step_queue_.erase(step_queue_.begin(), std::next(step_queue_.begin(), static_cast<std::ptrdiff_t>(taken)));
    }

    return 1;
}

// Command 8 with a team of another machine's player in play, for the step's
// commands up to its frame: this machine's pending checksum is recorded, and
// the peer's must be it. One that differs, or that comes with none pending, is
// reported, the player dropped, and the step ends at it. With none in play, a
// step's own command 8 was recorded as it was put together.
void Engine::check_sync(Session& session, std::optional<std::size_t>& ends_after) {
    const sim::ActiveTeams& active = match_.transient.active_teams;
    if (active.remote == 0) {
        return;
    }

    for (std::size_t index = 0; index < step_queue_.size(); ++index) {
        const sim::Command& command = step_queue_[index];
        if (command.id == sim::MessageId::FRAME) {
            return;
        }

        if (command.id != sim::MessageId::SYNC_CHECKSUM) {
            continue;
        }

        const auto [frame, checksum] = decode<sim::SyncChecksum>(command);

        if (sync_pending_) {
            record({.id = sim::MessageId::SYNC_CHECKSUM,
                    .payload = {static_cast<std::int32_t>(sync_frame_), static_cast<std::int32_t>(sync_checksum_)},
                    .size = 8});

            if (frame == sync_frame_ && checksum == sync_checksum_) {
                sync_pending_ = false;
                continue;
            }
        }

        // {subtype, the player, the peer's frame and checksum, then this
        // machine's frame and checksum, or its frame counter}.
        std::vector<std::uint8_t> bytes(sync_pending_ ? 18 : 14);
        bytes[0] = std::to_underlying(sync_pending_ ? ReportKind::CHECKSUMS_DIFFER : ReportKind::CHECKSUM_UNEXPECTED);
        bytes[1] = static_cast<std::uint8_t>(active.last_player);
        put_word(bytes, 2, frame);
        put_word(bytes, 6, checksum);

        if (sync_pending_) {
            put_word(bytes, 10, sync_frame_);
            put_word(bytes, 14, sync_checksum_);
            sync_pending_ = false;
        } else {
            put_word(bytes, 10, match_.data.frame.frame);
        }

        report(bytes);

        if (match_.settings.logic_version < REPORTS_SENT_FROM) {
            note("a sync report sent as a chat line, below logic version 121");
        }

        // A player of the session's (team_turn_actions).
        const auto player = static_cast<std::size_t>(active.last_player);
        network_.peers.at(player).lagging = false;
        static_cast<void>(session.set_peer_state(player, LeaveReason::LEFT));
        ends_after = index;
        return;
    }
}

// The reports since the last frame go out, and the session drains.
void Engine::send_reports(Session& session) {
    if (reports_.empty()) {
        return;
    }

    send(session, std::exchange(reports_, {}));
    session.drain_now();
}

// The round's end begins its wait: the peers may lag 1000 frames, and are told
// this machine has reached its round's end ({6}, recorded with its player).
void Engine::begin_round_end_wait(Session& session) {
    const std::size_t peers = std::min(session.peers(), NETWORK_PEERS);
    for (std::size_t peer = 0; peer < peers; ++peer) {
        PeerWait& wait = network_.peers.at(peer);
        wait.backlog_countdown = ROUND_END_WAITS;
        wait.step_countdown = ROUND_END_WAITS;
    }

    send(session, std::vector<sim::Command>{{.id = sim::MessageId::TEAM_CONTROL}});
    session.drain_now();
    const std::int32_t local = match_.settings.local_player;
    record({.id = sim::MessageId::TEAM_CONTROL, .payload = {local}, .size = 4});
    sim::peer_reached_end(match_, local);
}

// The round's end waits: once everything is sent, or its countdown has run
// out, the end waits only for a peer still present that has not reached its
// own, while the countdown runs; then the screen fades and the manager hears
// message ROUND_END_BEGINS.
void Engine::round_end_wait(Session& session) {
    std::int32_t& countdown = network_.round_end_countdown;
    countdown = std::max(countdown - 1, 0);

    if (!sent_all(session) && countdown != 0) {
        return;
    }

    if (countdown != 0) {
        const auto players =
            std::min({static_cast<std::size_t>(match_.settings.participant_count), session.peers(), NETWORK_PEERS});
        for (std::size_t player = 0; player < players; ++player) {
            if (session.present(player) && match_.transient.presence.leave_noted.at(player) == 0) {
                return;
            }
        }
    }

    round_end_.end_wait();
    sim::begin_round_end(match_, options_.observer);
}

// The outbound queue's fill and the peers' backlogs: nothing waits in the
// outbound queue, nor in a present peer's backlog.
bool Engine::sent_all(Session& session) const {
    std::int32_t backlog = 0;

    for (std::size_t peer = 0; peer < session.peers(); ++peer) {
        if (session.present(peer) && peer != session.local()) {
            backlog = std::max(backlog, session.send_backlog(peer));
        }
    }

    return session.outbound_fill() == 0 && backlog == 0;
}

// The network quit: the peers may lag 1000 frames, and are told at once that
// this machine's player quits ({13, the player, 1}, a report its peers take as
// the player's leaving; not recorded).
void Engine::quit_online(Session& session) {
    const std::size_t peers = std::min(session.peers(), NETWORK_PEERS);
    for (std::size_t peer = 0; peer < peers; ++peer) {
        PeerWait& wait = network_.peers.at(peer);
        wait.backlog_countdown = ROUND_END_WAITS;
        wait.step_countdown = ROUND_END_WAITS;
    }

    const std::int32_t local = match_.settings.local_player;
    send(session,
         std::vector<sim::Command>{{.id = sim::MessageId::TEAM_STATUS, .payload = {local, QUIT_REPORT}, .size = 8}});
    session.drain_now();
}

// The network quit waits: once what this machine sends has gone, or the
// countdown has run out, the screen fades and the manager hears message ROUND_END_BEGINS.
void Engine::round_end_leave(Session& session) {
    std::int32_t& countdown = network_.round_end_countdown;
    countdown = std::max(countdown - 1, 0);

    if (!sent_all(session) && countdown != 0) {
        return;
    }

    round_end_.end_wait();
    sim::begin_round_end(match_, options_.observer);
}

void Engine::send(Session& session, std::span<const sim::Command> commands) {
    std::deque<protocol::commands::Command> queue;

    for (const sim::Command& command : commands) {
        queue.push_back(wire_command(command));
    }

    if (!session.flush(queue)) {
        note("a network frame the outbound queue has no room for");
    }
}

// The recording's queue, with no instant replay over a network.
void Engine::record(sim::Command command) {
    if (options_.records) {
        recorded_.push_back(std::move(command));
    }
}

// The session's view of the players as the manager's commands are made
// from it: in the battle royale's turns every player of the match plays,
// as its teams wait for a player gone (network.hh) and only a hidden move's
// verdict has them surrender.
sim::SessionPeers Engine::producing_peers(const Session& session) const {
    sim::SessionPeers peers = peers_of(session);

    if (match_.realtime.has_value() && match_.realtime->rule.mode != sim::RealtimeMode::ROLLBACK_RACE) {
        const std::size_t count = std::min(session.peers(), sim::SessionPeers::SLOTS);
        for (std::size_t peer = 0; peer < count; ++peer) {
            peers.present.at(peer) = true;
            peers.playing.at(peer) = true;
        }
    }

    return peers;
}

sim::SessionPeers Engine::peers_of(const Session& session) const {
    sim::SessionPeers peers;
    const std::size_t count = std::min(session.peers(), sim::SessionPeers::SLOTS);
    for (std::size_t peer = 0; peer < count; ++peer) {
        peers.present.at(peer) = session.present(peer);
        peers.playing.at(peer) = session.playing(peer);
    }

    return peers;
}

}  // namespace wh::match_engine
