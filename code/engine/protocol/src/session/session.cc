// SPDX-License-Identifier: GPL-3.0-or-later
// WA.exe 3.8.1's in-game session, as docs/formats/protocol/session.md reads
// it.
#include <wh/protocol/session/session.hh>

#include <wh/protocol/bytes.hh>
#include <wh/protocol/lzss.hh>
#include <wh/protocol/session/packet.hh>
#include <wh/protocol/session/stream_link.hh>

#include <algorithm>
#include <utility>

namespace wh::protocol::session {

namespace {

// The largest block a clean leave keeps.
constexpr std::size_t MAX_KEPT_BLOCK = 0x40C;
// The flow control's thresholds, in percent.
constexpr std::int32_t DRAIN_BACKLOG_LIMIT = 75;
constexpr std::int32_t DRAIN_FILL_LIMIT = 75;
constexpr std::int32_t POLL_FILL_LIMIT = 50;
// When round_channel_ is enabled, the most non-round packets (control or
// legacy DATA) a single poll() call skips past so a burst cannot starve round
// input or spin without bound.
constexpr int MAX_ROUND_NON_ROUND_PACKETS_PER_POLL = 64;
constexpr std::int32_t DRAIN_INTERVAL = 50;
// The countdown after a drain the engine asks for, as at construction.
constexpr std::int32_t DRAIN_RESTART = 100;
// The leaving countdowns, in service ticks, and the first logic version that
// leaves at once after a clean leave.
constexpr std::int32_t CLEAN_LEAVE_COUNTDOWN = 50;
constexpr std::int32_t HOST_LOST_COUNTDOWN = 25;
constexpr std::int32_t CLIENT_LOST_COUNTDOWN = 5;
constexpr std::int32_t PROMPT_LEAVE_VERSION = 121;
constexpr std::int32_t BACKLOG_UNIT = 4096;

constexpr std::uint32_t round_up(std::size_t size) { return static_cast<std::uint32_t>((size + 3) & ~std::size_t{3}); }

}  // namespace

bool control_command(std::uint32_t id) {
    switch (id) {
    case std::to_underlying(commands::Id::TEAM_CONTROL):
    case std::to_underlying(commands::Id::TEAM_STATUS):
    case std::to_underlying(commands::Id::CHAT):
    case std::to_underlying(commands::Id::PLAYER_LEFT):
    case std::to_underlying(commands::Id::BAD_PACKET):
    case std::to_underlying(commands::Id::BAD_COMMANDS):
    case std::to_underlying(commands::Id::BLOB):
    case std::to_underlying(commands::Id::PACKETS_SKIPPED):
        return true;
    default:
        return false;
    }
}

InboundCommand inbound_command(std::span<const std::uint8_t> block) {
    return {.id = ByteReader(block).u32(), .payload = block.subspan(4)};
}

std::expected<Setup, SetupError> Setup::make(SessionOptions options, std::vector<Link*> links) {
    if (options.peers == 0 || options.peers > MAX_PEERS) {
        return std::unexpected(SetupError::NO_PEERS);
    }

    if (options.local >= options.peers) {
        return std::unexpected(SetupError::LOCAL_OUT_OF_RANGE);
    }

    if (options.peer_versions.size() != options.peers) {
        return std::unexpected(SetupError::VERSIONS_MISMATCH);
    }

    const std::size_t needed = options.local == 0 ? options.peers - 1 : 1;
    if (links.size() != needed) {
        return std::unexpected(SetupError::LINKS_MISMATCH);
    }

    if (std::ranges::find(links, nullptr) != links.end()) {
        return std::unexpected(SetupError::NULL_LINK);
    }

    return Setup(std::move(options), std::move(links));
}

// The session's construction and the event sink's
Session::Session(Setup setup)
    : peer_count_(setup.options_.peers)
    , local_(setup.options_.local)
    , logic_version_(setup.options_.logic_version)
    , frame_capacity_(setup.options_.frame_capacity)
    , links_(std::move(setup.links_))
    , peers_(peer_count_) {
    statuses_.fill(PeerStatus::LEAVING);

    for (std::size_t peer = 0; peer < peer_count_; ++peer) {
        statuses_[peer] = PeerStatus::PLAYING;
        acknowledgements_[peer] = true;
        peers_[peer].version = setup.options_.peer_versions[peer];
    }

    for (Link* link : links_) {
        link->set_channel(framing::Channel::GAME);
        link->set_round_transport(false);
    }
}

Session::~Session() {
    for (Link* link : links_) {
        link->set_channel(framing::Channel::LOBBY);
    }
}

Link& Session::link_for(std::size_t peer) const { return host() ? *links_[peer - 1] : *links_[0]; }

bool Session::flush(std::deque<commands::Command>& queue) {
    barrier_phase_ = BarrierPhase::ARMED;
    return outbound_.push(serialize_frame(queue, frame_capacity_, logic_version_));
}

void Session::service() {
    if (host()) {
        check_host_links();
    } else if (playing(0) && !links_[0]->connected()) {
        set_peer_state(0, LeaveReason::CONNECTION_LOST);
    }

    for (std::size_t peer = 0; peer < peer_count_; ++peer) {
        Peer& state = peers_[peer];
        if (state.countdown != 0) {
            --state.countdown;

            if (state.countdown == 0) {
                drop(peer, state.reason);
            }
        }
    }

    if (!outbound_.empty()) {
        --drain_countdown_;

        if (drain_countdown_ < 0 || outbound_.fill() >= DRAIN_FILL_LIMIT) {
            drain();
            drain_countdown_ = DRAIN_INTERVAL;
        }
    }

    if (round_channel_) {
        drain_round(true);
    }

    poll();
}

void Session::check_host_links() {
    std::uint32_t mask = mask_;

    for (std::size_t slot = 1; slot < peer_count_; ++slot) {
        if (playing(slot) && !links_[slot - 1]->connected()) {
            set_peer_state(slot, LeaveReason::CONNECTION_LOST);
        }

        const std::uint32_t bit = 1U << slot;
        if ((mask_ & bit) != 0 && status(slot) == PeerStatus::GONE && peers_[slot].inbound.empty()) {
            mask &= ~bit;
        }
    }

    if (mask != mask_) {
        send_control(PacketType::MASK, mask);
        mask_ = mask;
    }
}

bool Session::set_peer_state(std::size_t peer, LeaveReason reason) {
    if (peer == local_) {
        return false;
    }

    const std::int32_t countdown = sink_leave(peer, reason);

    if (status(peer) < PeerStatus::LEFT) {
        return false;
    }

    statuses_[peer] = reason == LeaveReason::LEFT ? PeerStatus::LEFT : PeerStatus::LEAVING;

    if (!host() && peer != 0) {
        // A client hears of another client leaving; only the host closes.
        if (reason != LeaveReason::LEFT) {
            statuses_[peer] = PeerStatus::GONE;
        }

        return true;
    }

    if (countdown != 0) {
        peers_[peer].reason = reason;
        peers_[peer].countdown = countdown;
        return true;
    }

    drop(peer, reason);
    return true;
}

// The event sink's leave handler: the countdown the peer leaves after, 0 for
// at once.
std::int32_t Session::sink_leave(std::size_t peer, LeaveReason reason) {
    Peer& state = peers_[peer];
    std::int32_t countdown = 0;

    if (reason == LeaveReason::LEFT) {
        // Only the control commands stay queued, up to the first block too
        // large to keep; the rest are lost with the old queue.
        BlockQueue kept(INBOUND_CAPACITY);

        while (!state.inbound.empty() && state.inbound.front().size() <= MAX_KEPT_BLOCK) {
            const auto front = state.inbound.front();
            const bool control = control_command(inbound_command(front).id);
            const std::vector<std::uint8_t> block(front.begin(), front.end());
            state.inbound.pop();

            if (control) {
                kept.push(block);
            }
        }

        state.inbound = std::move(kept);

        if (state.version < PROMPT_LEAVE_VERSION) {
            countdown = CLEAN_LEAVE_COUNTDOWN;
        }
    } else if (reason == LeaveReason::CONNECTION_LOST && state.version >= PROMPT_LEAVE_VERSION) {
        countdown = host() ? HOST_LOST_COUNTDOWN : CLIENT_LOST_COUNTDOWN;
    }

    const std::array<std::int32_t, 2> words{static_cast<std::int32_t>(peer), std::to_underlying(reason)};
    push_words(peer, commands::Id::PLAYER_LEFT, words);
    return countdown;
}

// A peer dropped. A client drops only the host: the peer's state change stops
// before this for any other peer, so its return for those is never reached.
void Session::drop(std::size_t peer, LeaveReason reason) {
    const std::array<std::int32_t, 2> words{static_cast<std::int32_t>(peer),
                                            std::to_underlying(LeaveReason::MISSING_FROM_MASK)};
    push_words(peer, commands::Id::PLAYER_LEFT, words);
    statuses_[peer] = PeerStatus::GONE;

    if (!host()) {
        // Without the host the session is over: every other peer goes too,
        // this machine's own slot included.
        std::fill(statuses_.begin() + 1, statuses_.begin() + static_cast<std::ptrdiff_t>(peer_count_),
                  PeerStatus::GONE);
    }

    const std::int32_t error = link_for(peer).close(reason);
    if (error != 0 && engine_attached_) {
        reports_.push_back({.slot = peer, .error = error, .call = SocketCall::CLOSE});
    }
}

std::int32_t Session::send_backlog(std::size_t peer) const {
    if (peer == local_ || !present(peer)) {
        return 0;
    }

    const std::int32_t backlog = link_for(peer).send_backlog();
    // WA.exe multiplies in 32 bits.
    const auto percent = static_cast<std::int32_t>(static_cast<std::uint32_t>(backlog) * 100U) / BACKLOG_UNIT;
    if (percent == 0) {
        return backlog != 0 ? 1 : 0;
    }

    return percent;
}

std::int32_t Session::outbound_fill() const {
    const std::int32_t fill = outbound_.fill();
    if (fill == 0) {
        return outbound_.empty() ? 0 : 1;
    }

    return fill;
}

void Session::enable_round_channel() {
    round_channel_ = true;
    for (Link* link : links_) {
        link->set_round_transport(true);
    }
}

std::int32_t Session::round_outbound_fill() const {
    std::int32_t highest = 0;
    for (std::size_t peer = 0; peer < peer_count_; ++peer) {
        if (peer == local_ || !present(peer)) {
            continue;
        }

        const BlockQueue& queue = peers_[peer].round_outbound;
        const std::int32_t fill = queue.fill();
        highest = std::max(highest, fill == 0 && !queue.empty() ? 1 : fill);
    }

    return highest;
}

bool Session::has_pending_round_delivery() const {
    for (std::size_t peer = 0; peer < peer_count_; ++peer) {
        if (peer != local_ && present(peer) && (!peers_[peer].round_outbound.empty() || send_backlog(peer) != 0)) {
            return true;
        }
    }

    return false;
}

bool Session::poll_round_now() {
    if (!round_channel_) {
        return false;
    }

    round_control_taken_ = false;
    poll();
    if (round_control_taken_) {
        return true;
    }

    for (std::size_t peer = 0; peer < peer_count_; ++peer) {
        if (!peers_[peer].round_inbound.empty()) {
            return true;
        }
    }

    return false;
}

bool Session::push_round_to(std::size_t target, std::uint8_t sender, std::span<const std::uint8_t> body) {
    std::array<std::uint8_t, FRAME_CAPACITY + 1> block{};
    block[0] = sender;
    std::ranges::copy(body, block.begin() + 1);
    return peers_[target].round_outbound.push(std::span<const std::uint8_t>{block.data(), 1 + body.size()});
}

bool Session::queue_round_to(std::size_t target, std::size_t sender, std::span<const std::uint8_t> body) {
    if (!round_channel_ || target >= peer_count_ || target == local_ || (!host() && target != 0) || !present(target) ||
        sender >= peer_count_ || body.empty() || body.size() > std::min(frame_capacity_, FRAME_CAPACITY)) {
        return false;
    }

    return push_round_to(target, static_cast<std::uint8_t>(sender), body);
}

bool Session::queue_round_except(std::size_t sender, std::size_t exclude, std::span<const std::uint8_t> body) {
    if (!round_channel_ || body.empty() || body.size() > std::min(frame_capacity_, FRAME_CAPACITY)) {
        return false;
    }

    const std::size_t needed = 1 + body.size();
    for (std::size_t slot = 1; slot < peer_count_; ++slot) {
        if (slot != exclude && present(slot) && !peers_[slot].round_outbound.fits(needed)) {
            return false;
        }
    }

    for (std::size_t slot = 1; slot < peer_count_; ++slot) {
        if (slot != exclude && present(slot)) {
            static_cast<void>(push_round_to(slot, static_cast<std::uint8_t>(sender), body));
        }
    }

    return true;
}

bool Session::queue_round(std::span<const std::uint8_t> body) {
    if (!host()) {
        return queue_round_to(0, local_, body);
    }

    return queue_round_except(local_, local_, body);
}

bool Session::queue_round_from(std::size_t sender, std::span<const std::uint8_t> body) {
    if (!host() || sender >= peer_count_) {
        return false;
    }

    return queue_round_except(sender, sender, body);
}

bool Session::connecting(std::size_t peer) const { return peer != local_ && link_for(peer).connecting(); }

std::int32_t Session::max_backlog() const {
    std::int32_t highest = 0;

    for (std::size_t peer = 0; peer < peer_count_; ++peer) {
        if (present(peer) && peer != local_) {
            highest = std::max(highest, send_backlog(peer));
        }
    }

    return highest;
}

std::int32_t Session::max_inbound_fill() const {
    std::int32_t highest = 0;

    for (std::size_t peer = 0; peer < peer_count_; ++peer) {
        if (present(peer) && peer != local_) {
            highest = std::max(highest, peers_[peer].inbound.fill());
        }
    }

    return highest;
}

std::int32_t Session::max_round_inbound_fill() const {
    std::int32_t highest = 0;

    // Count non-present peers too: client_receive() still accepts relayed
    // ROUND messages after MASK clears a peer's bit.
    for (std::size_t peer = 0; peer < peer_count_; ++peer) {
        if (peer != local_) {
            highest = std::max(highest, peers_[peer].round_inbound.fill());
        }
    }

    return highest;
}

bool Session::barrier() {
    if (outbound_fill() != 0 || max_backlog() != 0) {
        barrier_phase_ = BarrierPhase::ARMED;
        return true;
    }

    if (barrier_phase_ == BarrierPhase::IDLE) {
        return false;
    }

    if (barrier_phase_ == BarrierPhase::ARMED) {
        std::fill(acknowledgements_.begin(), acknowledgements_.begin() + static_cast<std::ptrdiff_t>(peer_count_),
                  false);
        acknowledgements_[local_] = true;
        ++barrier_sequence_;
        send_control(PacketType::BARRIER_REQUEST, barrier_sequence_);
        barrier_phase_ = BarrierPhase::WAITING;
        return true;
    }

    for (std::size_t peer = 0; peer < peer_count_; ++peer) {
        if (!acknowledgements_[peer] && present(peer)) {
            return true;
        }
    }

    barrier_phase_ = BarrierPhase::IDLE;
    return false;
}

// The drain, then the session's drain countdown at 100
void Session::drain_now() {
    drain();
    drain_countdown_ = DRAIN_RESTART;
}

void Session::drain() {
    while (!outbound_.empty()) {
        if (max_backlog() >= DRAIN_BACKLOG_LIMIT) {
            return;
        }

        std::vector<std::uint8_t> joined;
        while (!outbound_.empty() && joined.size() + outbound_.front().size() <= frame_capacity_) {
            joined.insert(joined.end(), outbound_.front().begin(), outbound_.front().end());
            outbound_.pop();
        }

        send_data(lzss::compress(joined));
    }
}

void Session::drain_round(bool count_stall) {
    for (std::size_t peer = 0; peer < peer_count_; ++peer) {
        if (peer == local_) {
            continue;
        }

        Peer& state = peers_[peer];
        if (!present(peer)) {
            state.round_outbound = BlockQueue(OUTBOUND_CAPACITY);
            state.round_stall_ticks = 0;
            continue;
        }

        if (state.round_outbound.empty()) {
            state.round_stall_ticks = 0;
            continue;
        }

        bool stalled = false;
        while (!state.round_outbound.empty()) {
            if (send_backlog(peer) >= DRAIN_BACKLOG_LIMIT) {
                stalled = true;
                break;
            }

            const auto front = state.round_outbound.front();
            const PacketHeader header{.slot = front[0], .type = PacketType::ROUND, .value = 0};
            const std::vector<std::uint8_t> bytes = packet(header, front.subspan(1));
            const auto sent = link_for(peer).send(bytes);
            report(host() ? SocketCall::HOST_SEND : SocketCall::CLIENT_SEND, peer, sent.has_value(),
                   sent ? 0 : sent.error());
            if (!sent) {
                stalled = true;
                break;
            }

            state.round_outbound.pop();
            state.round_stall_ticks = 0;
        }

        if (host() && stalled && count_stall && round_backlog_timeout_ticks_ > 0) {
            ++state.round_stall_ticks;
            if (state.round_stall_ticks >= round_backlog_timeout_ticks_) {
                state.round_stall_ticks = 0;
                state.round_outbound = BlockQueue(OUTBOUND_CAPACITY);
                static_cast<void>(set_peer_state(peer, LeaveReason::BACKLOG_RAN_OUT));
            }
        }
    }
}

void Session::send_data(std::span<const std::uint8_t> body) {
    const PacketHeader header{
        .slot = static_cast<std::uint8_t>(local_), .type = PacketType::DATA, .value = next_sequence_};
    ++next_sequence_;
    send(packet(header, body));
}

// The control senders
void Session::send_control(PacketType type, std::uint32_t value) {
    const PacketHeader header{.slot = static_cast<std::uint8_t>(local_), .type = type, .value = value};
    send(packet(header, {}));
}

void Session::send(std::span<const std::uint8_t> packet) {
    if (!host()) {
        if (present(0)) {
            const auto sent = links_[0]->send(packet);
            report(SocketCall::CLIENT_SEND, 0, sent.has_value(), sent ? 0 : sent.error());
        }

        return;
    }

    for (std::size_t index = 0; index < links_.size(); ++index) {
        const std::size_t slot = index + 1;
        if (present(slot)) {
            const auto sent = links_[index]->send(packet);
            report(SocketCall::HOST_SEND, slot, sent.has_value(), sent ? 0 : sent.error());
        }
    }
}

std::optional<Received> Session::receive() { return host() ? host_receive() : client_receive(); }

// A client's poll: one message from the host; a control packet ends the poll
// as nothing received does.
std::optional<Received> Session::client_receive() {
    if (!present(0)) {
        return std::nullopt;
    }

    auto message = links_[0]->receive(RECEIVE_CAPACITY);
    report(SocketCall::CLIENT_RECEIVE, 0, message.has_value(), message ? 0 : message.error());

    if (!message) {
        return std::nullopt;
    }

    const auto header = read_header(*message);
    if (!header) {
        if (round_channel_) {
            round_control_taken_ = true;
            round_non_round_taken_ = true;
        }

        return std::nullopt;
    }

    if (header->type == PacketType::ROUND) {
        if (round_channel_) {
            if (header->value == 0 && header->slot < peer_count_ && header->slot != local_) {
                const auto body = std::span(*message).subspan(HEADER_SIZE);
                if (!body.empty() && body.size() <= frame_capacity_) {
                    peers_[header->slot].round_inbound.push(body);
                    round_message_taken_ = true;
                    return std::nullopt;
                }
            }

            round_control_taken_ = true;
            round_non_round_taken_ = true;
        }

        return std::nullopt;
    }

    // The host's packets carry slot 0; a header naming this machine is taken
    // as the host's too.
    const std::size_t sender = header->slot == local_ ? std::size_t{0} : std::size_t{header->slot};
    if (sender >= peer_count_) {
        if (round_channel_) {
            round_control_taken_ = true;
            round_non_round_taken_ = true;
        }

        return std::nullopt;
    }

    if (!header->data()) {
        control(header->type, header->value, sender);
        if (round_channel_) {
            round_control_taken_ = true;
            round_non_round_taken_ = true;
        }

        return std::nullopt;
    }

    Peer& from = peers_[sender];
    const auto gap = static_cast<std::int32_t>(header->value - from.expected);
    from.expected = header->value + 1;
    return Received{.sender = sender, .gap = gap, .body = {message->begin() + HEADER_SIZE, message->end()}};
}

// The host's poll: a message from each connection in turn until a data packet
// comes, which goes on to every other present client unchanged.
std::optional<Received> Session::host_receive() {
    for (std::size_t index = 0; index < links_.size(); ++index) {
        const std::size_t slot = index + 1;
        if (!present(slot)) {
            continue;
        }

        // Apply backpressure per link so one flooding peer cannot stall the others.
        if (round_channel_ && peers_[slot].round_inbound.fill() >= POLL_FILL_LIMIT) {
            continue;
        }

        auto message = links_[index]->receive(RECEIVE_CAPACITY);
        report(SocketCall::HOST_RECEIVE, slot, message.has_value(), message ? 0 : message.error());

        if (!message) {
            continue;
        }

        const auto header = read_header(*message);
        if (!header) {
            if (round_channel_) {
                round_control_taken_ = true;
                round_non_round_taken_ = true;
            }

            continue;
        }

        // The sender is the connection's slot, whatever the header says.
        if (header->type == PacketType::ROUND) {
            if (round_channel_) {
                if (header->value == 0) {
                    const auto body = std::span(*message).subspan(HEADER_SIZE);
                    if (!body.empty() && body.size() <= frame_capacity_) {
                        peers_[slot].round_inbound.push(body);
                        round_message_taken_ = true;
                        continue;
                    }
                }

                round_control_taken_ = true;
                round_non_round_taken_ = true;
            }

            continue;
        }

        if (!header->data()) {
            control(header->type, header->value, slot);
            if (round_channel_) {
                round_control_taken_ = true;
                round_non_round_taken_ = true;
            }

            continue;
        }

        Peer& from = peers_[slot];
        const auto gap = static_cast<std::int32_t>(header->value - from.expected);
        from.expected = header->value + 1;

        if (round_channel_) {
            // Do not relay legacy DATA on the round channel or return early
            // before polling later links.
            round_control_taken_ = true;
            round_non_round_taken_ = true;
            if (message->size() > HEADER_SIZE) {
                process_data({.sender = slot, .gap = gap, .body = {message->begin() + HEADER_SIZE, message->end()}});
            }

            continue;
        }

        for (std::size_t other = 0; other < links_.size(); ++other) {
            if (other != index && present(other + 1)) {
                const auto sent = links_[other]->send(*message);
                report(SocketCall::HOST_RELAY, other + 1, sent.has_value(), sent ? 0 : sent.error());
            }
        }

        return Received{.sender = slot, .gap = gap, .body = {message->begin() + HEADER_SIZE, message->end()}};
    }

    return std::nullopt;
}

// A control packet's type is never 0 here; one with no case is ignored.
void Session::control(PacketType type, std::uint32_t value, std::size_t sender) {
    if (type == PacketType::MASK) {
        if (sender == 0) {
            leave_missing(value);
        }
    } else if (type == PacketType::BARRIER_ACK) {
        if ((value & 0x0F) == local_ && (value >> 4) == barrier_sequence_) {
            acknowledgements_[sender] = true;
        }
    } else if (type == PacketType::BARRIER_REQUEST) {
        // The acknowledgement names the asking peer and its sequence.
        send_control(PacketType::BARRIER_ACK, static_cast<std::uint32_t>(sender) + (value << 4));
    }
}

void Session::leave_missing(std::uint32_t mask) {
    for (std::size_t peer = 0; peer < peer_count_; ++peer) {
        if (((mask >> peer) & 1U) == 0 && present(peer)) {
            set_peer_state(peer, LeaveReason::MISSING_FROM_MASK);
        }
    }
}

void Session::poll() {
    int non_round_left = MAX_ROUND_NON_ROUND_PACKETS_PER_POLL;
    while ((round_channel_ || max_inbound_fill() < POLL_FILL_LIMIT) &&
           (host() || !round_channel_ || max_round_inbound_fill() < POLL_FILL_LIMIT)) {
        round_message_taken_ = false;
        round_non_round_taken_ = false;
        const auto received = receive();
        if (!received) {
            if (round_message_taken_) {
                continue;
            }

            if (round_non_round_taken_ && non_round_left > 0) {
                --non_round_left;
                continue;
            }

            return;
        }

        if (received->body.empty()) {
            if (round_channel_) {
                round_control_taken_ = true;
                if (non_round_left > 0) {
                    --non_round_left;
                    continue;
                }
            }

            return;
        }

        process_data(*received);
        if (round_channel_) {
            round_control_taken_ = true;
            if (non_round_left == 0) {
                return;
            }

            --non_round_left;
        }
    }
}

void Session::process_data(const Received& received) {
    if (received.gap != 0) {
        const std::array<std::int32_t, 2> words{static_cast<std::int32_t>(received.sender), received.gap};
        push_words(received.sender, commands::Id::PACKETS_SKIPPED, words);
    }

    std::array<std::uint8_t, lzss::MAX_DECODED_SIZE> decoded{};
    const auto length = lzss::decompress(received.body, decoded);
    if (length) {
        decode(received.sender, std::span(decoded).first(*length));
        return;
    }

    // {sender, length, the compressed bytes}
    std::vector<std::uint8_t> payload(8 + received.body.size());
    ByteWriter out(payload);
    out.u32(static_cast<std::uint32_t>(received.sender));
    out.u32(static_cast<std::uint32_t>(received.body.size()));
    out.bytes(received.body);
    push_inbound(received.sender, commands::Id::BAD_PACKET, payload);
}

void Session::decode(std::size_t sender, std::span<const std::uint8_t> body) {
    const commands::Stream stream{.mode = static_cast<std::int32_t>(sender),
                                  .protocol_version = logic_version_,
                                  .format_version = static_cast<std::int32_t>(local_)};
    const bool sender_playing = playing(sender);
    // {sender, the bytes left}, for what the decoder could not read.
    const auto rest_payload = [&](std::span<const std::uint8_t> rest) {
        std::array<std::uint8_t, 8> header{};
        ByteWriter out(header);
        out.u32(static_cast<std::uint32_t>(sender));
        out.u32(static_cast<std::uint32_t>(rest.size()));
        std::vector<std::uint8_t> payload(header.begin(), header.end());
        payload.insert(payload.end(), rest.begin(), rest.end());
        return payload;
    };

    std::size_t offset = 0;
    while (offset < body.size()) {
        const auto rest = body.subspan(offset);
        const auto decoded = commands::decode(rest, stream);
        if (decoded) {
            const commands::Id id = decoded->command.id;
            if (sender_playing || control_command(std::to_underlying(id))) {
                push_inbound(sender, id, decoded->command.payload.bytes().first(decoded->command.payload_size));
            }

            offset += decoded->size;
            continue;
        }

        if (decoded.error() == commands::DecodeError::NOT_A_COMMAND) {
            push_inbound(sender, commands::Id::BAD_COMMANDS, rest_payload(rest));
        } else if (decoded.error() == commands::DecodeError::CHAT_TOO_LONG) {
            // Logic version -2's patched-exe scanner would read the bytes
            // here; the library does not run it.
            if (sender_playing) {
                push_inbound(sender, commands::Id::PATCHED_EXE_REPORT, rest_payload(rest));
            }
        }

        // A command cut short (NEED_MORE_BYTES): WA.exe pushes the decoder's
        // partial command and reads on from one byte back, which can repeat
        // without end; the library stops.
        return;
    }
}

// An inbound block: the id's dword, then the payload rounded up to dwords with
// zeros (the game leaves them unset).
void Session::push_inbound(std::size_t peer, commands::Id id, std::span<const std::uint8_t> payload) {
    std::vector<std::uint8_t> block(std::size_t{4} + round_up(payload.size()));
    ByteWriter out(block);
    out.u32(std::to_underlying(id));
    out.bytes(payload);
    peers_[peer].inbound.push(block);
}

void Session::push_words(std::size_t peer, commands::Id id, std::span<const std::int32_t> words) {
    std::vector<std::uint8_t> payload(words.size() * 4);
    ByteWriter out(payload);

    for (const std::int32_t word : words) {
        out.u32(static_cast<std::uint32_t>(word));
    }

    push_inbound(peer, id, payload);
}

void Session::report(SocketCall call, std::size_t slot, bool succeeded, std::int32_t error) {
    if (!engine_attached_ || succeeded || error == 0 || error == SOCKET_WOULD_BLOCK) {
        return;
    }

    std::int32_t& kept = peers_[slot].errors[std::to_underlying(call)];
    if (kept == error) {
        return;
    }

    kept = error;
    reports_.push_back({.slot = slot, .error = error, .call = call});
}

}  // namespace wh::protocol::session
