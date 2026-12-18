// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's steps under WORMHEAD's realtime rule (network.h,
// RealtimeLink and HiddenMove; docs/plans/realtime.md RT2, BR3b and BR3d). WA.exe
// has no such frames: they take the place of ProcessTeamTurnActions's step
// while the rule has several machines' teams in play.
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/hidden_script.hh>
#include <wh/protocol/session/session.hh>
#include <wh/protocol/sha256.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/realtime.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

#include "network_commands.hh"

namespace wh::match_engine {

namespace {

using protocol::session::LeaveReason;
using protocol::session::Session;

// A check of every machine's checksum each second of frames.
constexpr std::uint32_t CHECK_EVERY = 50;
// The checksum report's subtype, as check_sync does.
constexpr std::uint8_t CHECKSUMS_DIFFER = 2;
// A part's header, in command 112's payload: the blob's byte count (its
// second word), then after its two words its kind, the turn's frame, its
// check's frame (0 for none) and checksum, and its timing (PartTiming): the
// frame it went out at and its sender's lead over each peer, a byte each.
constexpr std::int32_t BLOB_WORDS_BYTES = 8;
constexpr std::size_t BYTES_AT = 4;
constexpr std::size_t KIND_AT = 8;
constexpr std::size_t TURN_AT = 9;
constexpr std::size_t CHECK_FRAME_AT = 13;
constexpr std::size_t CHECKSUM_AT = 17;
constexpr std::size_t SENT_AT_AT = 21;
constexpr std::size_t LEADS_AT = 25;
constexpr std::size_t HEADER_BYTES = LEADS_AT + NETWORK_PEERS - KIND_AT;
// Time sync: a lead's parts of a frame as measured, and as a part's header
// carries it; the most frames a lead is taken as; the share of each new
// measure the smoothed lead takes (an eighth); and how far ahead of a peer a
// machine runs before it gives a step's slot up (a frame), then the frames
// it lets go by before it may again, for the peers to see it fall back.
constexpr std::int32_t LEAD_PARTS = 16;
constexpr std::int32_t SENT_LEAD_PARTS = 4;
constexpr std::int32_t MOST_LEAD = 31;
constexpr std::int32_t LEAD_SMOOTHING = 8;
constexpr std::int32_t HOLD_AHEAD = LEAD_PARTS;
constexpr std::int32_t HOLD_EVERY = 50;
// A hidden move's blob: after its kind and the move's frame (HIDDEN_AT),
// a commit's checksum and digest, a reveal's place and size before its
// piece, a verdict's two sets of players, the players sitting the move out.
constexpr std::size_t HIDDEN_AT = 5;
constexpr std::size_t COMMIT_BYTES = 4 + protocol::SHA256_BYTES;
constexpr std::size_t REVEAL_HEADER_BYTES = 8;
constexpr std::size_t VERDICT_BYTES = 8;
constexpr std::size_t SIT_BYTES = 4;
// The commands a guessed part keeps of the peer's last part: the keys held
// from one step to the next.
constexpr std::array HELD_KEYS{sim::MessageId::WALK_LEFT, sim::MessageId::WALK_RIGHT, sim::MessageId::AIM_UP,
                               sim::MessageId::AIM_DOWN,  sim::MessageId::STEER_LEFT, sim::MessageId::STEER_RIGHT};

std::uint32_t bit(std::size_t player) { return 1U << player; }

// Where the check of `frame` is kept.
std::size_t check_place(std::uint32_t frame) { return (frame / CHECK_EVERY) % REALTIME_CHECKS_KEPT; }

void put_word(std::span<std::uint8_t> bytes, std::size_t at, std::uint32_t value) {
    for (std::size_t index = 0; index < 4; ++index) {
        bytes[at + index] = static_cast<std::uint8_t>(value >> (8 * index));
    }
}

void append_word(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (std::size_t index = 0; index < 4; ++index) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * index)));
    }
}

std::uint32_t get_word(std::span<const std::uint8_t> bytes, std::size_t at) {
    std::uint32_t value = 0;

    for (std::size_t index = 0; index < 4; ++index) {
        value |= static_cast<std::uint32_t>(bytes[at + index]) << (8 * index);
    }

    return value;
}

// The step's commands: each playing player's part in player order, then a
// frame.
std::vector<sim::Command> step_of(const std::array<RealtimePart, NETWORK_PEERS>& parts, std::uint32_t players) {
    std::vector<sim::Command> step;

    for (std::size_t player = 0; player < NETWORK_PEERS; ++player) {
        if ((players & bit(player)) != 0) {
            std::ranges::copy(parts.at(player).commands, std::back_inserter(step));
        }
    }

    step.push_back({.id = sim::MessageId::FRAME});
    return step;
}

// Command 112 from player `player` holding `bytes`, as Engine::report's.
sim::Command blob_command(std::int32_t player, std::span<const std::uint8_t> bytes) {
    const auto count = static_cast<std::int32_t>(bytes.size());
    sim::Command blob{.id = sim::MessageId::BLOB, .payload = {player, count}, .size = count + BLOB_WORDS_BYTES};
    blob.payload.resize(static_cast<std::size_t>(blob.size + 3) / 4);
    std::memcpy(std::next(blob.payload.data(), 2), bytes.data(), bytes.size());
    return blob;
}

// A hidden move's salt from the machine's random bits; zeros without them.
HiddenSalt draw_salt(const std::function<std::uint32_t()>& random) {
    HiddenSalt salt{};

    for (std::size_t at = 0; random && at < salt.size(); at += 4) {
        put_word(salt, at, random());
    }

    return salt;
}

// A part of the peer's taken as it came: between its header and its frame.
RealtimePart part_of(const PartHeader& header, const std::deque<sim::Command>& taken) {
    return {.turn = header.turn,
            .commands = std::vector<sim::Command>(std::next(taken.begin()), std::prev(taken.end())),
            .check = header.check};
}

}  // namespace

std::optional<PartHeader> part_header(const sim::MatchState& match, const sim::Command& command) {
    // The payload's first words, as bytes: 0 past its end.
    std::array<std::int32_t, (LEADS_AT + NETWORK_PEERS + 3) / 4> words{};
    std::ranges::copy(command.payload | std::views::take(std::ssize(words)), words.begin());
    std::array<std::uint8_t, sizeof(words)> bytes{};
    std::memcpy(bytes.data(), words.data(), bytes.size());

    if (!match.realtime.has_value() || command.id != sim::MessageId::BLOB || bytes[KIND_AT] != REALTIME_PART) {
        return std::nullopt;
    }

    const RealtimeCheck check{.frame = get_word(bytes, CHECK_FRAME_AT), .checksum = get_word(bytes, CHECKSUM_AT)};
    PartHeader header{.turn = get_word(bytes, TURN_AT),
                      .check = check.frame != 0 ? std::optional(check) : std::nullopt,
                      .timing = std::nullopt};

    if (get_word(bytes, BYTES_AT) >= HEADER_BYTES) {
        PartTiming& timing = header.timing.emplace();
        timing.sent_at = get_word(bytes, SENT_AT_AT);
        std::memcpy(timing.leads.data(), std::next(bytes.data(), static_cast<std::ptrdiff_t>(LEADS_AT)),
                    timing.leads.size());
    }

    return header;
}

std::optional<HiddenBlob> hidden_blob(const sim::MatchState& match, const sim::Command& command) {
    if (!match.realtime.has_value() || command.id != sim::MessageId::BLOB) {
        return std::nullopt;
    }

    // The blob's bytes after its two words, as many as its second says and
    // its payload holds, then zeros up to its kind and frame.
    std::vector<std::int32_t> words = command.payload;
    words.resize(std::max<std::size_t>(words.size(), 2));
    const std::size_t count =
        std::min<std::size_t>(static_cast<std::uint32_t>(words[1]), (words.size() - 2) * sizeof(std::int32_t));
    std::vector<std::uint8_t> bytes(std::max(count, HIDDEN_AT));
    std::memcpy(bytes.data(), std::next(words.data(), 2), count);
    const std::uint8_t kind = bytes[0];
    if (kind < HIDDEN_COMMIT || kind > HIDDEN_SIT) {
        return std::nullopt;
    }

    constexpr std::array<std::size_t, 4> LEAST{COMMIT_BYTES, REVEAL_HEADER_BYTES, VERDICT_BYTES, SIT_BYTES};
    if (count < HIDDEN_AT + LEAST.at(static_cast<std::size_t>(kind - HIDDEN_COMMIT))) {
        return std::nullopt;
    }

    return HiddenBlob{.kind = kind,
                      .turn = get_word(bytes, 1),
                      .bytes = std::vector<std::uint8_t>(std::next(bytes.begin(), HIDDEN_AT), bytes.end())};
}

// The players the rule has in play now, of those in the session.
std::uint32_t Engine::players_in(const Session& session) const {
    const std::size_t peers = std::min(session.peers(), NETWORK_PEERS);
    return sim::realtime_players(match_) & (bit(peers) - 1);
}

// Who plays in the rule's steps from this frame on, once every step taken
// ahead has all its parts. Each change of the players begins a turn of the
// rule's, which every part names: what was sent or came for the last is
// passed over. A player who plays sends its parts `realtime_delay` frames
// ahead, so this machine sends that many empty ones first when it is one;
// none in a hidden move, whose parts never go out.
void Engine::realtime_transitions(Session& session) {
    if (!realtime_.ahead.empty()) {
        return;
    }

    const std::uint32_t now = players_in(session);
    if (now == std::exchange(realtime_.players, now)) {
        return;
    }

    realtime_.turn = match_.data.frame.frame;
    realtime_.quit = 0;
    realtime_.check_due.reset();
    realtime_.own.clear();
    realtime_.lead = {};
    realtime_.their_lead = {};
    realtime_.hold_cooldown = 0;

    for (std::size_t peer = 0; peer < NETWORK_PEERS; ++peer) {
        realtime_.ready.at(peer).clear();
        realtime_.last.at(peer).clear();
    }

    if ((now & bit(static_cast<std::size_t>(match_.settings.local_player))) == 0 || sim::hidden_move(match_)) {
        return;
    }

    for (std::int32_t ahead = 0; ahead < options_.realtime_delay; ++ahead) {
        RealtimePart empty{.turn = realtime_.turn};
        send_part(session, empty);
        realtime_.own.push_back(std::move(empty));
    }
}

// The parts of a peer's not in play that come before the rest of its queue:
// those of a turn over, passed over, with their control commands taken as
// any. One of a turn to come waits for that turn.
void Engine::pass_stale_parts(Session& session) {
    if (!match_.realtime.has_value()) {
        return;
    }

    const std::size_t peers = std::min(session.peers(), NETWORK_PEERS);
    for (std::size_t peer = 0; peer < peers; ++peer) {
        if ((realtime_.players & bit(peer)) == 0) {
            static_cast<void>(take_parts(session, peer));
        }
    }
}

// The rule's step. This machine's part goes out once for each step; each
// other playing player's parts that came go into the steps taken ahead that
// guessed them, or wait for their steps. When a part is not what was guessed
// the match goes back and takes those steps again. The steps taken ahead
// whose parts have all come are the match's for good, and checked. Then the
// next step is taken with every part that came, a quit for a player gone
// from the session, and a guess for the rest, unless the guesses would run
// more than `realtime_window` steps ahead: then it waits. A machine that
// runs ahead of a peer (sync_holds) sends no part and takes no step.
std::size_t Engine::realtime_actions(Session& session, LiveInput& input) {
    // WA.exe's sync points do not go out in the rule's steps; the checks do.
    sync_pending_ = false;
    const auto local = static_cast<std::size_t>(match_.settings.local_player);
    const std::uint32_t players = realtime_.players;
    const auto delay = static_cast<std::size_t>(std::max(options_.realtime_delay, 0));
    const auto window = static_cast<std::size_t>(std::max(options_.realtime_window, 0));
    const std::size_t peers = std::min(session.peers(), NETWORK_PEERS);
    const bool own_turn = (players & bit(local)) != 0;

    // None while the match taken ahead has left the turn's players.
    const bool in_turn = players_in(session) == players;
    const bool holds = in_turn && sync_holds(players, peers);
    if (own_turn && in_turn && !holds && realtime_.own.size() <= delay) {
        send_own_part(session, input);
    }

    std::deque<AheadStep>& ahead = realtime_.ahead;
    std::optional<std::size_t> wrong;

    for (std::size_t peer = 0; peer < peers; ++peer) {
        if (peer == local || (players & bit(peer)) == 0) {
            continue;
        }

        for (RealtimePart& part : take_parts(session, peer)) {
            came(peer, std::move(part), wrong);
        }

        // A player gone has sent all it will: its steps taken ahead have its
        // parts as a gone player's.
        if (!session.playing(peer)) {
            const auto guessed =
                std::ranges::count_if(ahead, [&](const AheadStep& step) { return (step.came & bit(peer)) == 0; });
            for (std::ptrdiff_t index = 0; index < guessed; ++index) {
                came(peer, gone_part(peer), wrong);
            }
        }
    }

    if (wrong) {
        take_again(session, wrong.value());
    }

    while (!ahead.empty() && (ahead.front().came & players) == players) {
        AheadStep& step = ahead.front();
        keep(step_of(step.parts, realtime_.players), step.input);
        std::ranges::move(step.recorded, std::back_inserter(recorded_));
        *realtime_.base = std::move(step.after);
        confirm(session, step.parts, *realtime_.base);

        if (options_.step_final) {
            options_.step_final(*realtime_.base, step.events);
        }

        ahead.pop_front();
    }

    // The match taken ahead has left the turn's players, or come to a hidden
    // part of the turn: no step until every part of those taken has come.
    if (!in_turn || holds) {
        return 0;
    }

    const auto has_part = [&](std::size_t peer) { return !realtime_.ready.at(peer).empty() || !session.playing(peer); };
    std::uint32_t came_bits = own_turn ? bit(local) : 0;

    for (std::size_t peer = 0; peer < peers; ++peer) {
        if (peer != local && (players & bit(peer)) != 0 && has_part(peer)) {
            came_bits |= bit(peer);
        }
    }

    const bool whole = (came_bits & players) == players;

    if (!whole && ahead.size() >= window) {
        // The peers whose parts the first step not the match's for good
        // lacks keep it waiting.
        const std::uint32_t lacking = players & ~(ahead.empty() ? came_bits : ahead.front().came);
        for (std::size_t peer = 0; peer < peers; ++peer) {
            if ((lacking & bit(peer)) != 0) {
                wait_for_step(session, peer);
            }
        }

        ++network_.held_frames;
        return 0;
    }

    std::array<RealtimePart, NETWORK_PEERS> parts{};

    for (std::size_t peer = 0; peer < peers; ++peer) {
        if ((players & bit(peer)) == 0) {
            continue;
        }

        std::deque<RealtimePart>& queue = peer == local ? realtime_.own : realtime_.ready.at(peer);
        if (!queue.empty()) {
            parts.at(peer) = std::move(queue.front());
            queue.pop_front();
        } else if (!session.playing(peer)) {
            parts.at(peer) = gone_part(peer);
        } else {
            std::ranges::copy_if(
                realtime_.last.at(peer), std::back_inserter(parts.at(peer).commands),
                [](const sim::Command& command) { return std::ranges::contains(HELD_KEYS, command.id); });
        }
    }

    send_reports(session);
    sim::LocalInput keys = input.keys(match_);
    keys.peers = peers_of(session);
    const std::vector<sim::Command> step = step_of(parts, players);

    // A step with every part has none taken ahead before it: those would
    // lack a part of a peer whose parts come in order.
    if (whole) {
        static_cast<void>(take_step(step, keys, false));
        confirm(session, parts, match_);
    } else {
        if (ahead.empty()) {
            realtime_.base = std::make_unique<sim::MatchState>(match_);
        }

        AheadStep& taken = ahead.emplace_back();
        taken.parts = std::move(parts);
        taken.came = came_bits;
        record_into_ = &taken.recorded;
        events_into_ = &taken.events;
        static_cast<void>(take_step(step, keys, false));
        record_into_ = nullptr;
        events_into_ = nullptr;
        taken.input = last_input_;
        taken.after = match_;
    }

    network_.held_frames = 0;
    return 1;
}

// This machine's part of the next step: its teams' commands (message 4),
// and on the holder's machine the manager's
std::vector<sim::Command> Engine::own_part(Session& session, LiveInput& input) {
    std::vector<sim::Command> commands = input.produce(match_);

    for (const sim::PlacementProbe& probe : input.probes()) {
        static_cast<void>(sim::probe_placement(match_, probe));
    }

    const sim::TeamRegion& teams = match_.data.teams;
    const std::uint32_t holder = match_.data.frame.turn_team;
    if (teams.teams.at(holder - 1).player == match_.settings.local_player) {
        std::ranges::move(sim::produce_input(match_, producing_peers(session)), std::back_inserter(commands));
    }

    return commands;
}

// This machine's part of the step `realtime_delay` steps on, with its check
// due.
void Engine::send_own_part(Session& session, LiveInput& input) {
    RealtimePart part{.turn = realtime_.turn, .check = std::exchange(realtime_.check_due, std::nullopt)};
    part.commands = own_part(session, input);
    send_part(session, part);
    realtime_.own.push_back(std::move(part));
}

// A part goes out as its header, its commands and a frame, at once, not at
// the session's next drain a second on.
void Engine::send_part(Session& session, const RealtimePart& part) {
    std::array<std::uint8_t, HEADER_BYTES> bytes{};
    bytes[0] = REALTIME_PART;
    put_word(bytes, TURN_AT - KIND_AT, part.turn);
    const RealtimeCheck check = part.check.value_or(RealtimeCheck{});
    put_word(bytes, CHECK_FRAME_AT - KIND_AT, check.frame);
    put_word(bytes, CHECKSUM_AT - KIND_AT, check.checksum);
    put_word(bytes, SENT_AT_AT - KIND_AT, match_.data.frame.frame);

    for (std::size_t peer = 0; peer < NETWORK_PEERS; ++peer) {
        const std::optional<std::int32_t>& lead = realtime_.lead.at(peer);
        const std::int8_t sent = lead ? static_cast<std::int8_t>(*lead / (LEAD_PARTS / SENT_LEAD_PARTS)) : NO_LEAD;
        bytes.at(LEADS_AT - KIND_AT + peer) = static_cast<std::uint8_t>(sent);
    }

    std::vector<sim::Command> commands{blob_command(match_.settings.local_player, bytes)};
    std::ranges::copy(part.commands, std::back_inserter(commands));
    commands.push_back({.id = sim::MessageId::FRAME});
    send(session, commands);
    session.drain_now();
}

// A peer's whole parts as they come, with its control commands between
// them: those of the rule's turn under way; those of a turn over are passed
// over. A part of a turn to come, and what is not a part, stay.
std::vector<RealtimePart> Engine::take_parts(Session& session, std::size_t peer) {
    std::deque<sim::Command>& partial = realtime_.partial.at(peer);
    std::vector<RealtimePart> parts;

    while (!partial.empty() || next_is_part(session, peer)) {
        if (!take_active_commands(session, peer, partial)) {
            break;
        }

        const PartHeader header = part_header(match_, partial.front()).value();
        if (header.turn == realtime_.turn) {
            if (header.timing) {
                const auto local = static_cast<std::size_t>(match_.settings.local_player);
                measure(peer, header.timing->sent_at, header.timing->leads.at(local));
            }

            parts.push_back(part_of(header, partial));
        }

        partial.clear();
    }

    return parts;
}

// A peer's part of the turn under way came: how far this machine's match was
// past the frame the part went out at, into the peer's smoothed lead, and the
// peer's own measure of its lead over this machine.
void Engine::measure(std::size_t peer, std::uint32_t sent_at, std::int8_t their_lead) {
    const std::int32_t sample =
        std::clamp(static_cast<std::int32_t>(match_.data.frame.frame - sent_at), -MOST_LEAD, MOST_LEAD) * LEAD_PARTS;
    std::optional<std::int32_t>& lead = realtime_.lead.at(peer);
    lead = lead ? *lead + ((sample - *lead) / LEAD_SMOOTHING) : sample;
    realtime_.their_lead.at(peer) =
        their_lead != NO_LEAD ? std::optional(their_lead * (LEAD_PARTS / SENT_LEAD_PARTS)) : std::nullopt;
}

// Time sync: whether this machine gives this step's slot up. Its lead over a
// playing peer less the peer's over it is twice how far it runs ahead of the
// peer (the time a part takes either way cancels out); a frame or more
// ahead of any, it gives the slot up, then lets HOLD_EVERY frames go by.
bool Engine::sync_holds(std::uint32_t players, std::size_t peers) {
    if (realtime_.hold_cooldown > 0) {
        --realtime_.hold_cooldown;
        return false;
    }

    for (std::size_t peer = 0; peer < peers; ++peer) {
        const std::optional<std::int32_t>& lead = realtime_.lead.at(peer);
        const std::optional<std::int32_t>& theirs = realtime_.their_lead.at(peer);

        if ((players & bit(peer)) != 0 && lead && theirs && (*lead - *theirs) / 2 >= HOLD_AHEAD) {
            realtime_.hold_cooldown = HOLD_EVERY;
            ++realtime_.sync_holds;
            return true;
        }
    }

    return false;
}

// The peer's queue, past its control commands, starts with a part of the
// rule's turn under way or of one over.
bool Engine::next_is_part(Session& session, std::size_t peer) {
    take_control(session, peer);
    if (session.inbound(peer).empty()) {
        return false;
    }

    const auto header = part_header(match_, command_of(session.inbound(peer).front()));
    return header.has_value() && header->turn <= realtime_.turn;
}

// A peer's part that came: into the first step taken ahead that guessed it,
// the first step guessed wrong noted, or to wait for its step.
void Engine::came(std::size_t peer, RealtimePart part, std::optional<std::size_t>& wrong) {
    network_.peers.at(peer).lagging = false;
    realtime_.last.at(peer) = part.commands;

    std::deque<AheadStep>& ahead = realtime_.ahead;
    const auto guessed =
        std::ranges::find_if(ahead, [&](const AheadStep& step) { return (step.came & bit(peer)) == 0; });
    if (guessed == ahead.end()) {
        realtime_.ready.at(peer).push_back(std::move(part));
        return;
    }

    if (guessed->parts.at(peer).commands != part.commands) {
        const auto index = static_cast<std::size_t>(std::distance(ahead.begin(), guessed));
        wrong = std::min(wrong.value_or(index), index);
    }

    guessed->parts.at(peer) = std::move(part);
    guessed->came |= bit(peer);
}

// A gone player's part: its teams surrender once in the turn, at the same
// step on every machine; then its parts are empty.
RealtimePart Engine::quit_part(std::size_t peer) {
    RealtimePart part{.turn = realtime_.turn};
    if ((realtime_.quit & bit(peer)) != 0) {
        return part;
    }

    realtime_.quit |= bit(peer);
    const sim::TeamRegion& teams = match_.data.teams;
    const std::size_t count = std::min<std::size_t>(teams.team_count, teams.teams.size());

    for (std::size_t team = 1; team <= count; ++team) {
        if (teams.teams[team - 1].player == static_cast<std::int32_t>(peer)) {
            part.commands.push_back(
                {.id = sim::MessageId::SURRENDER, .payload = {static_cast<std::int32_t>(team)}, .size = 4});
        }
    }

    return part;
}

// A gone player's part of the realtime link's race: its quit.
RealtimePart Engine::gone_part(std::size_t peer) { return quit_part(peer); }

// The steps taken ahead from `from` on, taken again from the match before
// them with the parts that came since. Should the turn's players change
// sooner than guessed, the steps past that are given back: this machine's
// parts and those that came wait for their steps again.
void Engine::take_again(Session& session, std::size_t from) {
    std::deque<AheadStep>& ahead = realtime_.ahead;
    match_ = from == 0 ? *realtime_.base : ahead.at(from - 1).after;
    ++realtime_.rollbacks;

    for (std::size_t index = from; index < ahead.size(); ++index) {
        if (players_in(session) != realtime_.players) {
            while (ahead.size() > index) {
                AheadStep& last = ahead.back();
                for (std::size_t peer = 0; peer < NETWORK_PEERS; ++peer) {
                    std::deque<RealtimePart>& queue = peer == static_cast<std::size_t>(match_.settings.local_player)
                                                          ? realtime_.own
                                                          : realtime_.ready.at(peer);
                    if ((last.came & bit(peer)) != 0) {
                        queue.push_front(std::move(last.parts.at(peer)));
                    }
                }

                ahead.pop_back();
            }

            break;
        }

        AheadStep& step = ahead.at(index);
        step.recorded.clear();
        step.events.clear();
        retake_step(step_of(step.parts, realtime_.players), step.input, &step.recorded, &step.events);
        step.after = match_;
    }

    if (options_.after_rollback) {
        options_.after_rollback(match_, ahead);
    }
}

// A step whose parts all came, the match's for good: each peer's check in
// its part against this machine's checksum at that frame, one that differs,
// or of a frame this machine no longer keeps, reported as check_sync reports
// one ({2, the player, the peer's frame and checksum, this machine's kept
// frame and checksum}) and the player dropped. At each check frame this
// machine's checksum is kept and goes out with its next part.
void Engine::confirm(Session& session, const std::array<RealtimePart, NETWORK_PEERS>& parts,
                     const sim::MatchState& after) {
    const auto local = static_cast<std::size_t>(match_.settings.local_player);
    const std::size_t peers = std::min(session.peers(), NETWORK_PEERS);

    for (std::size_t peer = 0; peer < peers; ++peer) {
        const std::optional<RealtimeCheck>& theirs = parts.at(peer).check;
        if (peer == local || !theirs) {
            continue;
        }

        const RealtimeCheck& own = realtime_.checks.at(check_place(theirs->frame));
        if (own == theirs.value()) {
            continue;
        }

        std::array<std::uint8_t, 18> bytes{};
        bytes[0] = CHECKSUMS_DIFFER;
        bytes[1] = static_cast<std::uint8_t>(peer);
        put_word(bytes, 2, theirs->frame);
        put_word(bytes, 6, theirs->checksum);
        put_word(bytes, 10, own.frame);
        put_word(bytes, 14, own.checksum);
        report(bytes);
        network_.peers.at(peer).lagging = false;
        static_cast<void>(session.set_peer_state(peer, LeaveReason::LEFT));
    }

    const std::uint32_t frame = after.data.frame.frame;
    if (frame % CHECK_EVERY == 0) {
        const RealtimeCheck check{.frame = frame, .checksum = sim::match_checksum(after)};
        realtime_.checks.at(check_place(frame)) = check;
        realtime_.check_due = check;
    }
}

// The hidden move's frame (HiddenMove). While this machine's copy plays the
// move, one step of it with this machine's part alone, kept in its script;
// once it is over, this machine's commit. Then the frames wait: for the
// commits, reveals and verdict, this machine's reveal going out a piece a
// frame, the host's verdict; with the verdict, every script it takes and
// this machine's whole reveal out, the merged steps.
std::size_t Engine::hidden_actions(Session& session, LiveInput& input) {
    // WA.exe's sync points do not go out in the move's steps.
    sync_pending_ = false;
    const auto local = static_cast<std::size_t>(match_.settings.local_player);

    if (!hidden_) {
        HiddenMove& begun = hidden_.emplace();
        begun.turn = match_.data.frame.frame;
        begun.players = players_in(session);
        begun.base = std::make_unique<sim::MatchState>(match_);
        (*begun.base).transient.realtime_private = false;
    }

    HiddenMove& move = hidden_.value();
    const bool plays = (move.players & bit(local)) != 0;

    if (!move.over) {
        match_.transient.realtime_private = true;
        std::vector<sim::Command> part = plays ? own_part(session, input) : std::vector<sim::Command>{};
        std::vector<sim::Command> step = part;
        step.push_back({.id = sim::MessageId::FRAME});
        sim::LocalInput keys = input.keys(match_);
        keys.peers = peers_of(session);
        std::vector<sim::Command> recorded;
        std::vector<sim::MatchEvent> events;
        record_into_ = &recorded;
        events_into_ = &events;
        static_cast<void>(take_step(step, keys, false));
        record_into_ = nullptr;
        events_into_ = nullptr;
        move.own.push_back(std::move(part));
        move.inputs.push_back(last_input_);
        network_.held_frames = 0;

        const bool done =
            !sim::hidden_move(match_) || (plays && sim::hidden_player_done(match_, static_cast<std::uint32_t>(local)));
        if (done) {
            move.over = true;

            if (plays) {
                commit(session, move);
            }
        }

        return 1;
    }

    take_hidden(session, move);
    send_reveal(session, move);

    if (session.host() && !move.verdict) {
        judge(session, move);
    }

    const bool whole = move.verdict.has_value() && move.revealed == move.reveal.size() &&
                       std::ranges::all_of(std::views::iota(std::size_t{0}, NETWORK_PEERS), [&](std::size_t player) {
                           return (move.verdict->taken & bit(player)) == 0 || move.scripts.at(player).has_value();
                       });
    if (!whole) {
        ++network_.held_frames;
        return 0;
    }

    network_.held_frames = 0;
    return begin_hidden_playback();
}

// This machine's copy has played the move through: its script's bytes, its
// script as every machine takes them back, and its commit, sent at once.
void Engine::commit(Session& session, HiddenMove& move) {
    const auto local = static_cast<std::size_t>(match_.settings.local_player);
    const HiddenSalt salt = draw_salt(options_.random);
    const std::vector<std::uint8_t> script = script_bytes(move.own);
    move.scripts.at(local) = script_of(script);
    const HiddenCommit own{.check = sim::match_checksum(*move.base),
                           .digest = script_digest(move.turn, static_cast<std::uint8_t>(local), salt, script)};
    move.commits.at(local) = own;
    move.reveal.assign(salt.begin(), salt.end());
    move.reveal.insert(move.reveal.end(), script.begin(), script.end());

    std::vector<std::uint8_t> bytes{HIDDEN_COMMIT};
    append_word(bytes, move.turn);
    append_word(bytes, own.check);
    bytes.insert(bytes.end(), own.digest.begin(), own.digest.end());
    send_blob(session, bytes);
}

// Every peer's blobs of the move at its queue's front, past its control
// commands, heard; those of a move before it passed over. A blob of a move
// to come, and what is no hidden move's blob, stay.
void Engine::take_hidden(Session& session, HiddenMove& move) {
    const std::size_t peers = std::min(session.peers(), NETWORK_PEERS);

    for (std::size_t peer = 0; peer < peers; ++peer) {
        for (;;) {
            take_control(session, peer);
            if (session.inbound(peer).empty()) {
                break;
            }

            const std::optional<HiddenBlob> blob = hidden_blob(match_, command_of(session.inbound(peer).front()));
            if (!blob || blob->turn > move.turn) {
                break;
            }

            session.pop_inbound(peer);

            if (blob->turn == move.turn) {
                hear_hidden(session, peer, blob->kind, blob->bytes, move);
            }
        }
    }
}

// A blob of the move from `peer`: the commit of a player in the move, kept
// once (one whose checksum is not this machine's at the move's start is
// reported as check_sync reports one, and its player dropped); a piece of
// its reveal; the host's verdict.
void Engine::hear_hidden(Session& session, std::size_t peer, std::uint8_t kind, std::span<const std::uint8_t> bytes,
                         HiddenMove& move) {
    if (kind == HIDDEN_REVEAL) {
        hear_reveal(peer, bytes, move);
        return;
    }

    if (kind == HIDDEN_VERDICT) {
        if (peer == 0) {
            move.verdict = HiddenVerdict{.taken = get_word(bytes, 0), .gone = get_word(bytes, 4)};
        }

        return;
    }

    if (kind == HIDDEN_SIT) {
        if (peer == 0) {
            move.sitting |= get_word(bytes, 0);
        }

        return;
    }

    if ((move.players & bit(peer)) == 0 || move.commits.at(peer).has_value()) {
        return;
    }

    HiddenCommit theirs{.check = get_word(bytes, 0)};
    std::ranges::copy(bytes.subspan(4, protocol::SHA256_BYTES), theirs.digest.begin());
    const std::uint32_t own = sim::match_checksum(*move.base);
    if (theirs.check != own) {
        std::array<std::uint8_t, 18> report_bytes{};
        report_bytes[0] = CHECKSUMS_DIFFER;
        report_bytes[1] = static_cast<std::uint8_t>(peer);
        put_word(report_bytes, 2, move.turn);
        put_word(report_bytes, 6, theirs.check);
        put_word(report_bytes, 10, move.turn);
        put_word(report_bytes, 14, own);
        report(report_bytes);
        network_.peers.at(peer).lagging = false;
        static_cast<void>(session.set_peer_state(peer, LeaveReason::LEFT));
        return;
    }

    move.commits.at(peer) = theirs;
}

// A piece of `peer`'s reveal, once its player has committed and until its
// reveal is taken or refused. A piece out of its place refuses it. Whole,
// the reveal is taken when it is the salt and a script's bytes whose digest
// is the commit's, else refused.
void Engine::hear_reveal(std::size_t peer, std::span<const std::uint8_t> bytes, HiddenMove& move) {
    const std::optional<HiddenCommit>& commit = move.commits.at(peer);
    std::vector<std::uint8_t>& reveal = move.reveals.at(peer);
    if (!commit || move.scripts.at(peer) || (move.refused & bit(peer)) != 0) {
        return;
    }

    if (get_word(bytes, 0) != reveal.size()) {
        move.refused |= bit(peer);
        return;
    }

    std::ranges::copy(bytes.subspan(REVEAL_HEADER_BYTES), std::back_inserter(reveal));
    if (reveal.size() < get_word(bytes, 4)) {
        return;
    }

    const std::size_t salt_bytes = std::min(reveal.size(), HIDDEN_SALT_BYTES);
    HiddenSalt salt{};
    std::ranges::copy(std::span(reveal).first(salt_bytes), salt.begin());
    const std::span<const std::uint8_t> script = std::span(reveal).subspan(salt_bytes);
    const bool committed = salt_bytes == HIDDEN_SALT_BYTES &&
                           script_digest(move.turn, static_cast<std::uint8_t>(peer), salt, script) == commit->digest;
    std::optional<HiddenScript> taken = committed ? script_of(script) : std::nullopt;
    if (!taken) {
        move.refused |= bit(peer);
        return;
    }

    move.scripts.at(peer) = std::move(taken);
}

// The next piece of this machine's reveal, once every player in the move
// still in the session has committed, or the verdict is given.
void Engine::send_reveal(Session& session, HiddenMove& move) {
    if (move.revealed == move.reveal.size()) {
        return;
    }

    const bool committed =
        std::ranges::all_of(std::views::iota(std::size_t{0}, NETWORK_PEERS), [&](std::size_t player) {
            return (move.players & bit(player)) == 0 || move.commits.at(player).has_value() ||
                   !session.playing(player) || (move.sitting & bit(player)) != 0;
        });
    if (!committed && !move.verdict) {
        return;
    }

    const std::size_t piece = std::min(HIDDEN_REVEAL_PIECE, move.reveal.size() - move.revealed);
    std::vector<std::uint8_t> bytes{HIDDEN_REVEAL};
    append_word(bytes, move.turn);
    append_word(bytes, static_cast<std::uint32_t>(move.revealed));
    append_word(bytes, static_cast<std::uint32_t>(move.reveal.size()));
    const auto from = std::next(move.reveal.begin(), static_cast<std::ptrdiff_t>(move.revealed));
    bytes.insert(bytes.end(), from, std::next(from, static_cast<std::ptrdiff_t>(piece)));
    send_blob(session, bytes);
    move.revealed += piece;
}

// The host's verdict, once every player in the move still in the session
// and not sitting it out has its reveal taken or refused, or HIDDEN_DEADLINE
// frames after both its copy's move ended and the shared turn's scheduled
// clock end: the players whose scripts it took, and those gone, who quit or
// have been away REJOIN_GRACE frames (a player away less keeps its teams,
// its worms standing); sent at once.
void Engine::judge(Session& session, HiddenMove& move) {
    HiddenVerdict verdict;
    bool settled = true;

    for (std::size_t player = 0; player < NETWORK_PEERS; ++player) {
        if ((move.players & bit(player)) == 0 || (move.sitting & bit(player)) != 0) {
            continue;
        }

        if (!session.playing(player)) {
            if ((quits_ & bit(player)) != 0 || away_.at(player) >= REJOIN_GRACE) {
                verdict.gone |= bit(player);
            }
        } else if (move.scripts.at(player)) {
            verdict.taken |= bit(player);
        } else if ((move.refused & bit(player)) == 0) {
            settled = false;
        }
    }

    if (!settled) {
        // This machine's copy stopped at its over frame, so its turn clock is
        // the shared turn's time left from here, automatic extensions
        // included. Extensions from another player's script (crate bonuses)
        // are unknown until that script's reveal arrives; a script that
        // extends the clock past this copy's end can still time out.
        const sim::ManagerTurnBlock& turn = match_.objects.get<sim::Manager>(match_.objects.root()).turn;
        const std::int64_t clock_ms = std::max(turn.turn_time_left_ms, 0);
        const std::int64_t remaining = (clock_ms + sim::FRAME_MS - 1) / sim::FRAME_MS;
        const std::int64_t wait = static_cast<std::int64_t>(HIDDEN_DEADLINE) + remaining;
        if (static_cast<std::int64_t>(network_.held_frames) < wait) {
            return;
        }
    }

    move.verdict = verdict;
    std::vector<std::uint8_t> bytes{HIDDEN_VERDICT};
    append_word(bytes, move.turn);
    append_word(bytes, verdict.taken);
    append_word(bytes, verdict.gone);
    send_blob(session, bytes);
}

// A blob from this machine's player, at once, not at the session's next
// drain a second on.
void Engine::send_blob(Session& session, std::span<const std::uint8_t> bytes) {
    send(session, std::array{blob_command(match_.settings.local_player, bytes)});
    session.drain_now();
}

// The verdict is in and the scripts are whole: restore the shared match to
// the move's start, reset the front end's rollback art and sounds to that
// base, and play the merged steps one an engine frame through the normal
// live path.
std::size_t Engine::begin_hidden_playback() {
    HiddenMove move = std::move(hidden_.value());
    hidden_.reset();
    hidden_from_ = move.turn + 1;
    match_ = std::move(*move.base);
    match_.transient.realtime_private = false;
    const HiddenVerdict verdict = move.verdict.value();

    HiddenPlayback playback;
    playback.players = move.players;
    playback.inputs = std::move(move.inputs);

    // The verdict's: a gone player's teams surrender, and a player it does
    // not take moves no more.
    for (std::size_t player = 0; player < NETWORK_PEERS; ++player) {
        if ((verdict.gone & bit(player)) != 0) {
            playback.scripts.at(player) = HiddenScript{quit_part(player).commands};
        } else if ((verdict.taken & bit(player)) != 0) {
            playback.scripts.at(player) = std::move(move.scripts.at(player));
        }
    }

    hidden_playback_ = std::move(playback);

    if (options_.hidden_replay_started) {
        options_.hidden_replay_started(match_);
    }

    if (options_.after_rollback) {
        options_.after_rollback(match_, realtime_.ahead);
    }

    return hidden_playback_step();
}

// One merged step of the move this frame, as the live step it is: its events
// reach the observer, its landing art is kept final, its commands are kept
// and recorded, and its captured input keeps its display ticks. Past the end
// of every script it plays empty parts until the shared move ends.
std::size_t Engine::hidden_playback_step() {
    HiddenPlayback& playback = hidden_playback_.value();
    const std::size_t index = playback.index++;
    std::array<RealtimePart, NETWORK_PEERS> parts{};

    for (std::size_t player = 0; player < NETWORK_PEERS; ++player) {
        const std::optional<HiddenScript>& script = playback.scripts.at(player);
        if (script.has_value() && index < script->size()) {
            parts.at(player).commands = script->at(index);
        }
    }

    const std::vector<sim::Command> merged = step_of(parts, playback.players);
    sim::LocalInput keys;

    if (index < playback.inputs.size()) {
        keys = playback.inputs.at(index);
    } else {
        keys.display_ticks = static_cast<std::int32_t>(options_.tick_messages);
    }

    keys.peers = peers_of(*session());
    static_cast<void>(take_step(merged, keys, false, false));
    ticks_ = 0;

    if (!sim::hidden_move(match_)) {
        finish_hidden_playback();
    }

    return 1;
}

void Engine::finish_hidden_playback() { hidden_playback_.reset(); }

// On the host, each frame: the frames each player has been gone from the
// session, counted up to REJOIN_GRACE.
void Engine::count_away(const Session& session) {
    const std::size_t peers = std::min(session.peers(), NETWORK_PEERS);

    for (std::size_t peer = 0; peer < peers; ++peer) {
        std::int32_t& away = away_.at(peer);
        away = session.playing(peer) ? 0 : std::min(away + 1, REJOIN_GRACE);
    }
}

std::optional<RejoinPoint> Engine::take_back(std::size_t player, protocol::session::Link& link) {
    Session* const network = session();
    // A hidden move begins with no step taken ahead and takes none.
    const bool move_start = hidden_.has_value() && !hidden_->verdict;
    if (network == nullptr || !network->host() || !options_.keeps_steps || !move_start ||
        player >= std::min(network->peers(), NETWORK_PEERS) ||
        network->status(player) != protocol::session::PeerStatus::GONE) {
        return std::nullopt;
    }

    HiddenMove& move = hidden_.value();
    RejoinPoint point;
    point.steps = kept_;
    point.presence = (*move.base).transient.presence;
    point.players = realtime_.players;
    point.turn = realtime_.turn;
    point.quit = realtime_.quit;
    point.checks = realtime_.checks;
    point.session = network->rejoining(player);
    static_cast<void>(network->take_back(player, link));
    away_.at(player) = 0;
    quits_ &= ~bit(player);
    move.sitting |= bit(player);

    // The move as this machine has heard it, its own reveal as far as it
    // went out.
    point.move.turn = move.turn;
    point.move.players = move.players;
    point.move.scripts = move.scripts;
    point.move.commits = move.commits;
    point.move.reveals = move.reveals;
    point.move.reveals.at(static_cast<std::size_t>(match_.settings.local_player))
        .assign(move.reveal.begin(), std::next(move.reveal.begin(), static_cast<std::ptrdiff_t>(move.revealed)));
    point.move.refused = move.refused;
    point.move.sitting = move.sitting;

    // Every machine hears that the player sits the move out.
    std::vector<std::uint8_t> bytes{HIDDEN_SIT};
    append_word(bytes, move.turn);
    append_word(bytes, bit(player));
    send_blob(*network, bytes);
    return point;
}

std::unique_ptr<Engine> Engine::rejoin(sim::MatchState start, const RejoinPoint& point, EngineOptions options,
                                       Session& session, LiveInput& input) {
    const std::uint32_t checksum = sim::match_checksum(start);
    auto engine = std::make_unique<Engine>(std::move(start), checksum, std::move(options),
                                           NetworkSource{.session = &session, .input = &input});
    Engine& self = *engine;

    // The start's checksums were agreed long since.
    self.network_.start_unsent = false;

    for (PeerWait& wait : self.network_.peers) {
        wait.start = StartCheck::AGREED;
    }

    for (const KeptStep& step : point.steps) {
        self.take_kept(step);
    }

    // An instant replay the steps asked for was played long since.
    self.replay_requested_ = false;
    self.reload_due_ = false;
    self.replay_fade_.hold = ReplayHold::NONE;
    self.match_.transient.presence = point.presence;
    self.realtime_.players = point.players;
    self.realtime_.turn = point.turn;
    self.realtime_.quit = point.quit;
    self.realtime_.checks = point.checks;
    self.hidden_from_ = point.move.turn;

    // The move, which this machine watches: no copy of its own, nothing to
    // commit to or show, the merged steps taken with this machine's peers.
    HiddenMove move = point.move;
    move.base = std::make_unique<sim::MatchState>(self.match_);
    move.own.clear();
    move.inputs.assign(1, sim::LocalInput{});
    move.inputs.front().peers = self.peers_of(session);
    move.over = true;
    move.reveal.clear();
    move.revealed = 0;
    move.verdict.reset();
    self.hidden_ = std::move(move);
    return engine;
}

}  // namespace wh::match_engine
