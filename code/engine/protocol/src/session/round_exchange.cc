// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/protocol/session/round_exchange.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace wh::protocol::session {

namespace {

std::uint32_t message_round(const RoundMessage& message) {
    return std::visit([](const auto& value) { return value.round; }, message);
}

std::uint32_t saturating_add(std::uint32_t value, std::uint32_t delta) {
    return std::numeric_limits<std::uint32_t>::max() - value < delta ? std::numeric_limits<std::uint32_t>::max()
                                                                     : value + delta;
}

// The faults of a peer that has nothing to reveal.
bool left_without_reveal(RoundPeerFault fault) {
    return fault == RoundPeerFault::DISCONNECTED || fault == RoundPeerFault::OTHER_VERSION;
}

}  // namespace

RoundExchange::RoundExchange(Session& session, RoundExchangeOptions options)
    : session_(session)
    , options_(options)
    , peers_(session.peers())
    , announced_left_(session.peers(), false) {
    options_.max_frames = std::min<std::uint16_t>(options_.max_frames, static_cast<std::uint16_t>(ROUND_MAX_FRAMES));
    options_.max_payload_bytes = std::min(options_.max_payload_bytes, ROUND_MAX_PAYLOAD_SIZE);
    session_.enable_round_channel();
}

std::size_t RoundExchange::pending_outbound() const {
    const std::size_t begin = session_.host() ? 1 : 0;
    const std::size_t end = session_.host() ? peers_.size() : 1;
    std::size_t total = 0;
    for (std::size_t peer = begin; peer < end; ++peer) {
        total += peers_[peer].pending_count;
    }

    return total;
}

bool RoundExchange::delivery_pending() const {
    return pending_outbound() != 0 || session_.has_pending_round_delivery();
}

void RoundExchange::drop_undelivered_peers() {
    if (!session_.host()) {
        return;
    }

    const std::size_t end_seq = base_seq_ + broadcast_.size();
    for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
        if (peer == session_.local() || !session_.present(peer)) {
            continue;
        }

        PeerSlot& slot = peers_[peer];
        if (slot.pending_count != 0 || !session_.round_outbound_empty(peer) || session_.send_backlog(peer) != 0) {
            slot.next_seq = end_seq;
            slot.pending_count = 0;
            slot.pending_bytes = 0;
            static_cast<void>(session_.set_peer_state(peer, LeaveReason::BACKLOG_RAN_OUT));
        }
    }

    prune_broadcast();
}

RoundValidation RoundExchange::rules_for(std::size_t peer) const {
    RoundValidation rules;
    rules.expected_round = round_;
    rules.sender_slot = static_cast<std::uint8_t>(peer);
    rules.max_frames = options_.max_frames;
    rules.max_payload_bytes = options_.max_payload_bytes;
    rules.action_count = options_.action_count;
    rules.team_owners = options_.team_owners;
    rules.require_known_team_owner = options_.require_known_team_owner;
    return rules;
}

void RoundExchange::start_round(std::uint32_t round) {
    if (phase_ == RoundPhase::HOST_LOST || (!session_.host() && !session_.playing(0))) {
        enter_host_lost();
        return;
    }

    round_ = round;
    phase_ = RoundPhase::COMMITTING;
    phase_ticks_ = 0;
    closing_.reset();
    closing_ticks_ = 0;
    local_submitted_ = false;
    local_nonce_ = {};
    local_payload_ = {};
    local_encoded_.clear();
    local_hash_ = {};
    accepted_.clear();

    for (PeerSlot& slot : peers_) {
        slot.state = PeerState::NONE;
        slot.hash = {};
        slot.start_checksum = 0;
        slot.quiet_ticks = 0;
        slot.reassembler.reset(round_, options_.max_payload_bytes);
        slot.buffered_chunks.clear();
        slot.payload.reset();
        slot.fault = RoundPeerFault::INVALID_REVEAL;
    }
}

void RoundExchange::note_progress() {
    progressed_ = true;
    PeerSlot& own = peers_[session_.local()];
    own.heard = true;
    own.left_out = false;
    own.quiet_ticks = 0;
    // The host hears of it and takes its announcement back.
    if (!session_.host() && closing_ == RoundClosing::STOOD_STILL) {
        closing_.reset();
    }
}

bool RoundExchange::closing() const {
    if (session_.host() || closing_ != RoundClosing::STOOD_STILL) {
        return closing_.has_value();
    }

    // A client that was stopped reads the announcement as it goes on, perhaps
    // before its match has moved.
    return peers_[session_.local()].quiet_ticks > options_.progress_interval_ticks;
}

std::expected<RoundPayload, RoundError> RoundExchange::longest_payload(const RoundPayload& payload) const {
    return longest_round_payload(payload, rules_for(session_.local()));
}

std::expected<void, RoundError> RoundExchange::submit_local(const RoundNonce& nonce, const RoundPayload& payload,
                                                            std::uint32_t start_checksum) {
    if (phase_ != RoundPhase::COMMITTING || local_submitted_) {
        return std::unexpected(RoundError::WRONG_ROUND);
    }

    auto encoded = encode_round_payload(payload, rules_for(session_.local()));
    if (!encoded) {
        return std::unexpected(encoded.error());
    }

    const auto local = session_.local();
    local_nonce_ = nonce;
    local_payload_ = payload;
    local_encoded_ = std::move(*encoded);
    local_hash_ = round_commit_hash(round_, static_cast<std::uint8_t>(local), local_nonce_, local_encoded_);
    local_submitted_ = true;

    peers_[local].state = PeerState::COMMITTED;
    peers_[local].hash = local_hash_;
    peers_[local].start_checksum = start_checksum;

    if (!session_.host()) {
        enqueue_own(encode_commit({.round = round_, .start_checksum = start_checksum, .hash = local_hash_}));
    }

    return {};
}

bool RoundExchange::close_round() {
    if (!session_.host() || phase_ != RoundPhase::COMMITTING) {
        return false;
    }

    consume_inbound();
    for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
        if (peer != session_.local() && !session_.playing(peer) && !announced_left_[peer]) {
            mark_peer_left(peer, RoundPeerFault::DISCONNECTED);
        }
    }

    CloseListMessage close_list{.round = round_, .entries = {}};
    for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
        if (peers_[peer].state == PeerState::COMMITTED) {
            close_list.entries.push_back({.peer = static_cast<std::uint8_t>(peer),
                                          .start_checksum = peers_[peer].start_checksum,
                                          .hash = peers_[peer].hash});
        }
    }

    const auto bytes = encode_close_list(close_list, session_.peers()).value();
    enqueue_own(bytes);
    enter_revealing(close_list);
    return true;
}

void RoundExchange::tick(std::uint32_t elapsed_ticks) {
    if (phase_ == RoundPhase::HOST_LOST) {
        return;
    }

    drain_pending();
    consume_inbound();
    if (phase_ == RoundPhase::HOST_LOST) {
        return;
    }

    check_progress(elapsed_ticks);
    tell_progress(elapsed_ticks);
    drain_pending();
}

void RoundExchange::flush_outbound() {
    if (phase_ != RoundPhase::HOST_LOST) {
        drain_pending();
    }
}

void RoundExchange::enqueue_broadcast(std::uint8_t sender, std::span<const std::uint8_t> body) {
    const std::size_t begin = session_.host() ? 1 : 0;
    const std::size_t end = session_.host() ? peers_.size() : 1;
    const std::size_t max_msgs = session_.host()
                                     ? std::max(ROUND_MAX_PENDING_OUTBOUND_MESSAGES, peers_.size() * ROUND_MAX_CHUNKS)
                                     : ROUND_MAX_PENDING_OUTBOUND_MESSAGES;
    const std::size_t max_bytes =
        session_.host() ? std::max(ROUND_MAX_PENDING_OUTBOUND_BYTES, peers_.size() * ROUND_MAX_REVEAL_WIRE_BYTES)
                        : ROUND_MAX_PENDING_OUTBOUND_BYTES;
    const std::size_t end_seq = base_seq_ + broadcast_.size();
    bool any_recipient = false;
    std::vector<std::size_t> overflowed;

    for (std::size_t target = begin; target < end; ++target) {
        if (target == sender) {
            continue;
        }

        PeerSlot& slot = peers_[target];
        if (!session_.present(target)) {
            slot.next_seq = end_seq;
            slot.pending_count = 0;
            slot.pending_bytes = 0;
            continue;
        }

        if (slot.pending_count >= max_msgs || slot.pending_bytes + body.size() > max_bytes) {
            if (!session_.host()) {
                enter_host_lost();
                return;
            }

            slot.next_seq = end_seq;
            slot.pending_count = 0;
            slot.pending_bytes = 0;
            static_cast<void>(session_.set_peer_state(target, LeaveReason::BACKLOG_RAN_OUT));
            overflowed.push_back(target);
            continue;
        }

        any_recipient = true;
    }

    if (any_recipient) {
        broadcast_.push_back({.sender = sender, .body = {body.begin(), body.end()}});
        for (std::size_t target = begin; target < end; ++target) {
            if (target != sender && session_.present(target)) {
                ++peers_[target].pending_count;
                peers_[target].pending_bytes += body.size();
            }
        }
    }

    prune_broadcast();
    notify_overflowed(overflowed);
}

void RoundExchange::notify_overflowed(std::span<const std::size_t> overflowed) {
    // Once COMPLETE, do not mutate the finalized round, and never revoke an
    // already-VERIFIED peer's payload; the next close_round() announces
    // disconnected peers that were dropped during delivery.
    if (phase_ == RoundPhase::COMPLETE) {
        return;
    }

    for (const std::size_t peer : overflowed) {
        if (peers_[peer].state != PeerState::VERIFIED && !announced_left_[peer]) {
            mark_peer_left(peer, RoundPeerFault::DISCONNECTED);
        }
    }
}

void RoundExchange::prune_broadcast() {
    if (broadcast_.empty()) {
        return;
    }

    const std::size_t begin = session_.host() ? 1 : 0;
    const std::size_t end = session_.host() ? peers_.size() : 1;
    const std::size_t end_seq = base_seq_ + broadcast_.size();
    std::size_t min_seq = end_seq;
    for (std::size_t target = begin; target < end; ++target) {
        if (session_.present(target)) {
            min_seq = std::min(min_seq, peers_[target].next_seq);
        }
    }

    while (base_seq_ < min_seq) {
        broadcast_.pop_front();
        ++base_seq_;
    }
}

void RoundExchange::enqueue_own(const std::vector<std::uint8_t>& body) {
    enqueue_broadcast(static_cast<std::uint8_t>(session_.local()), body);
}

void RoundExchange::enqueue_relay(std::size_t sender, std::span<const std::uint8_t> body) {
    enqueue_broadcast(static_cast<std::uint8_t>(sender), body);
}

void RoundExchange::drain_pending() {
    const std::size_t begin = session_.host() ? 1 : 0;
    const std::size_t end = session_.host() ? peers_.size() : 1;
    const std::size_t end_seq = base_seq_ + broadcast_.size();
    for (std::size_t target = begin; target < end; ++target) {
        PeerSlot& slot = peers_[target];
        if (!session_.present(target)) {
            slot.next_seq = end_seq;
            slot.pending_count = 0;
            slot.pending_bytes = 0;
            continue;
        }

        while (slot.next_seq < end_seq) {
            const PendingMessage& next = broadcast_[slot.next_seq - base_seq_];
            if (next.sender == target) {
                ++slot.next_seq;
                continue;
            }

            if (!session_.queue_round_to(target, next.sender, next.body)) {
                break;
            }

            --slot.pending_count;
            slot.pending_bytes -= next.body.size();
            ++slot.next_seq;
        }
    }

    prune_broadcast();
    session_.drain_round_now();
}

bool RoundExchange::process_decoded(std::size_t peer, const RoundMessage& decoded, std::span<const std::uint8_t> raw,
                                    std::optional<RoundFinalMessage>& deferred_final) {
    if (!session_.host() && peer != 0 && !std::holds_alternative<RevealChunkMessage>(decoded)) {
        enter_host_lost();
        return false;
    }

    // A sign of life counts at once, whichever round the sender is in.
    PeerSlot& from = peers_[peer];
    from.left_out = false;
    if (std::holds_alternative<ProgressMessage>(decoded)) {
        from.heard = true;
        from.quiet_ticks = 0;
        return true;
    }

    const std::uint32_t msg_round = message_round(decoded);
    if (msg_round > round_) {
        if (!session_.host() && peer == 0) {
            highest_host_round_ = std::max(highest_host_round_, msg_round);
        }

        if (msg_round - round_ > ROUND_FUTURE_WINDOW) {
            if (!session_.host()) {
                enter_host_lost();
                return false;
            }

            return true;
        }

        // That it stood still is not kept: it is about the host's wait as it
        // was, not about a turn this machine has yet to begin.
        const auto* const closing = std::get_if<ClosingMessage>(&decoded);
        if (closing != nullptr && closing->reason == RoundClosing::STOOD_STILL) {
            return true;
        }

        PeerSlot& slot = peers_[peer];
        if (slot.future_inbound.size() >= ROUND_MAX_FUTURE_MESSAGES_PER_PEER ||
            slot.future_bytes + raw.size() > ROUND_MAX_FUTURE_BYTES_PER_PEER) {
            if (!session_.host()) {
                enter_host_lost();
                return false;
            }

            slot.future_inbound.clear();
            slot.future_bytes = 0;
            if (session_.playing(peer)) {
                static_cast<void>(session_.set_peer_state(peer, LeaveReason::LEFT));
            }

            return true;
        }

        slot.future_inbound.push_back({.round = msg_round, .decoded = decoded, .raw = {raw.begin(), raw.end()}});
        slot.future_bytes += raw.size();
        return true;
    }

    if (msg_round < round_) {
        return true;
    }

    if (const auto* final_msg = std::get_if<RoundFinalMessage>(&decoded)) {
        if (session_.host()) {
            return true;
        }

        if (phase_ != RoundPhase::REVEALING || deferred_final.has_value()) {
            enter_host_lost();
            return false;
        }

        deferred_final = *final_msg;
        return true;
    }

    handle_message(peer, decoded, raw);
    return phase_ != RoundPhase::HOST_LOST;
}

void RoundExchange::consume_inbound() {
    if (phase_ == RoundPhase::IDLE) {
        return;
    }

    std::optional<RoundFinalMessage> deferred_final;
    for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
        if (peer == session_.local()) {
            continue;
        }

        PeerSlot& slot = peers_[peer];
        std::deque<FutureMessage> retained = std::exchange(slot.future_inbound, {});
        slot.future_bytes = 0;
        for (const FutureMessage& entry : retained) {
            if (!process_decoded(peer, entry.decoded, entry.raw, deferred_final)) {
                return;
            }
        }

        while (!session_.round_inbound(peer).empty()) {
            const auto front = session_.round_inbound(peer).front();
            const std::vector<std::uint8_t> raw(front.begin(), front.end());
            session_.pop_round_inbound(peer);

            const auto decoded = decode_round_message(raw, session_.peers(), options_.max_payload_bytes);
            if (!decoded) {
                if (!session_.host()) {
                    enter_host_lost();
                    return;
                }

                if (decoded.error() == RoundError::BAD_VERSION) {
                    refuse_version(peer);
                } else if (phase_ == RoundPhase::REVEALING && slot.state == PeerState::WAITING_REVEAL) {
                    mark_peer_left(peer, RoundPeerFault::INVALID_REVEAL);
                }

                continue;
            }

            if (!process_decoded(peer, *decoded, raw, deferred_final)) {
                return;
            }
        }
    }

    if (deferred_final) {
        apply_round_final(*deferred_final);
    }
}

void RoundExchange::handle_message(std::size_t sender, const RoundMessage& message, std::span<const std::uint8_t> raw) {
    if (const auto* commit = std::get_if<CommitMessage>(&message)) {
        if (!session_.host()) {
            enter_host_lost();
            return;
        }

        if (phase_ == RoundPhase::COMMITTING && peers_[sender].state == PeerState::NONE && session_.playing(sender)) {
            peers_[sender].state = PeerState::COMMITTED;
            peers_[sender].hash = commit->hash;
            peers_[sender].start_checksum = commit->start_checksum;
        }

        return;
    }

    if (const auto* close_list = std::get_if<CloseListMessage>(&message)) {
        if (!session_.host()) {
            if (phase_ != RoundPhase::COMMITTING) {
                enter_host_lost();
                return;
            }

            enter_revealing(*close_list);
        }

        return;
    }

    if (const auto* closing = std::get_if<ClosingMessage>(&message)) {
        if (!session_.host()) {
            if (phase_ != RoundPhase::COMMITTING) {
                enter_host_lost();
                return;
            }

            closing_ = closing->reason;
        }

        return;
    }

    if (const auto* chunk = std::get_if<RevealChunkMessage>(&message)) {
        handle_reveal_chunk(sender, *chunk, raw);
        return;
    }

    const auto& left = std::get<PeerLeftMessage>(message);
    if (!session_.host()) {
        if (left.peer == 0 || left.peer == session_.local()) {
            enter_host_lost();
            return;
        }

        PeerSlot& slot = peers_[left.peer];
        if (phase_ == RoundPhase::COMMITTING) {
            if (!left_without_reveal(left.fault) || announced_left_[left.peer]) {
                enter_host_lost();
                return;
            }

            mark_peer_left(left.peer, left.fault);
        } else if (phase_ == RoundPhase::REVEALING && !announced_left_[left.peer] &&
                   (slot.state == PeerState::WAITING_REVEAL ||
                    (slot.state == PeerState::NONE && left_without_reveal(left.fault)))) {
            mark_peer_left(left.peer, left.fault);
        } else {
            enter_host_lost();
        }
    }
}

void RoundExchange::handle_reveal_chunk(std::size_t sender, const RevealChunkMessage& chunk,
                                        std::span<const std::uint8_t> raw) {
    if (phase_ != RoundPhase::REVEALING || peers_[sender].state != PeerState::WAITING_REVEAL) {
        if (!session_.host()) {
            enter_host_lost();
        }

        return;
    }

    PeerSlot& slot = peers_[sender];
    const auto assembled = slot.reassembler.push(chunk);
    if (!assembled) {
        if (!session_.host()) {
            enter_host_lost();
            return;
        }

        mark_peer_left(sender, RoundPeerFault::INVALID_REVEAL);
        return;
    }

    slot.quiet_ticks = 0;
    slot.reveal_quiet_ticks = 0;
    if (session_.host()) {
        slot.buffered_chunks.emplace_back(raw.begin(), raw.end());
    }

    if (!*assembled) {
        return;
    }

    const RevealEnvelope& envelope = **assembled;
    const sha256::Digest computed =
        round_commit_hash(round_, static_cast<std::uint8_t>(sender), envelope.nonce, envelope.payload);
    if (!sha256::constant_time_equal(computed, slot.hash)) {
        if (!session_.host()) {
            enter_host_lost();
            return;
        }

        mark_peer_left(sender, RoundPeerFault::HASH_MISMATCH);
        return;
    }

    auto payload = decode_round_payload(envelope.payload, rules_for(sender));
    if (!payload) {
        if (!session_.host()) {
            enter_host_lost();
            return;
        }

        mark_peer_left(sender, RoundPeerFault::INVALID_REVEAL);
        return;
    }

    slot.state = PeerState::VERIFIED;
    slot.payload = std::move(*payload);
    if (session_.host()) {
        for (const std::vector<std::uint8_t>& buffered : slot.buffered_chunks) {
            enqueue_relay(sender, buffered);
        }

        slot.buffered_chunks.clear();
    }
}

void RoundExchange::apply_round_final(const RoundFinalMessage& final_msg) {
    std::uint32_t accepted_mask = 0;
    for (const CloseEntry& entry : accepted_) {
        accepted_mask |= std::uint32_t{1} << entry.peer;
    }

    std::uint32_t final_mask = 0;
    std::uint32_t left_mask = 0;
    for (const std::uint8_t peer : final_msg.verified) {
        const std::uint32_t bit = std::uint32_t{1} << peer;
        if ((accepted_mask & bit) == 0 || peers_[peer].state != PeerState::VERIFIED) {
            enter_host_lost();
            return;
        }

        final_mask |= bit;
    }

    for (const RoundFinalFault& entry : final_msg.left) {
        const std::uint32_t bit = std::uint32_t{1} << entry.peer;
        const bool accepted = (accepted_mask & bit) != 0;
        const PeerSlot& slot = peers_[entry.peer];
        if (entry.peer == 0 || entry.peer == session_.local() || (!accepted && !left_without_reveal(entry.fault)) ||
            slot.state == PeerState::VERIFIED || (slot.state == PeerState::LEFT && slot.fault != entry.fault) ||
            (slot.state != PeerState::LEFT && announced_left_[entry.peer])) {
            enter_host_lost();
            return;
        }

        final_mask |= bit;
        left_mask |= bit;
    }

    if ((final_mask & accepted_mask) != accepted_mask) {
        enter_host_lost();
        return;
    }

    for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
        if (peers_[peer].state == PeerState::LEFT && (left_mask & (std::uint32_t{1} << peer)) == 0) {
            enter_host_lost();
            return;
        }
    }

    for (const RoundFinalFault& entry : final_msg.left) {
        if (peers_[entry.peer].state != PeerState::LEFT) {
            mark_peer_left(entry.peer, entry.fault);
        }
    }

    phase_ = RoundPhase::COMPLETE;
}

void RoundExchange::enter_revealing(const CloseListMessage& close_list) {
    if (!session_.host()) {
        for (const CloseEntry& entry : close_list.entries) {
            if (announced_left_[entry.peer]) {
                enter_host_lost();
                return;
            }
        }
    }

    phase_ = RoundPhase::REVEALING;
    phase_ticks_ = 0;
    closing_.reset();
    accepted_ = close_list.entries;

    for (PeerSlot& slot : peers_) {
        if (slot.state == PeerState::LEFT) {
            continue;
        }

        slot.state = PeerState::NONE;
        slot.hash = {};
        slot.quiet_ticks = 0;
        slot.reveal_quiet_ticks = 0;
        slot.reassembler.reset(round_, options_.max_payload_bytes);
        slot.buffered_chunks.clear();
        slot.payload.reset();
        slot.fault = RoundPeerFault::INVALID_REVEAL;
    }

    for (const CloseEntry& entry : accepted_) {
        if (peers_[entry.peer].state != PeerState::LEFT) {
            peers_[entry.peer].state = PeerState::WAITING_REVEAL;
            peers_[entry.peer].hash = entry.hash;
        }
    }

    const std::size_t local = session_.local();
    if (peers_[local].state == PeerState::WAITING_REVEAL) {
        if (!session_.host() && (!local_submitted_ || !sha256::constant_time_equal(peers_[local].hash, local_hash_))) {
            enter_host_lost();
            return;
        }

        peers_[local].state = PeerState::VERIFIED;
        peers_[local].payload = local_payload_;
        auto chunks = chunk_round_reveal(round_, local_nonce_, local_encoded_, options_.max_payload_bytes).value();
        for (const std::vector<std::uint8_t>& chunk : chunks) {
            enqueue_own(chunk);
        }
    }

    finish_if_ready();
}

void RoundExchange::enter_host_lost() {
    phase_ = RoundPhase::HOST_LOST;
    accepted_.clear();
    broadcast_.clear();
    base_seq_ = 0;
    for (PeerSlot& slot : peers_) {
        slot.state = PeerState::NONE;
        slot.reassembler.reset(round_, options_.max_payload_bytes);
        slot.buffered_chunks.clear();
        slot.payload.reset();
        slot.next_seq = 0;
        slot.pending_count = 0;
        slot.pending_bytes = 0;
        slot.future_inbound.clear();
        slot.future_bytes = 0;
    }

    if (session_.playing(0)) {
        static_cast<void>(session_.set_peer_state(0, LeaveReason::LEFT));
    }
}

void RoundExchange::mark_peer_left(std::size_t peer, RoundPeerFault fault) {
    PeerSlot& slot = peers_[peer];
    slot.state = PeerState::LEFT;
    slot.fault = fault;
    slot.payload.reset();
    slot.reassembler.reset(round_, options_.max_payload_bytes);
    slot.buffered_chunks.clear();
    announced_left_[peer] = true;

    if (session_.host()) {
        if (session_.playing(peer)) {
            static_cast<void>(session_.set_peer_state(peer, LeaveReason::LEFT));
        }

        const auto bytes = encode_peer_left({.round = round_, .peer = static_cast<std::uint8_t>(peer), .fault = fault},
                                            session_.peers())
                               .value();
        enqueue_own(bytes);
    }
}

void RoundExchange::check_progress(std::uint32_t elapsed_ticks) {
    if (!session_.host() && !session_.playing(0)) {
        // Host loss terminates the session without fabricating peer surrenders.
        enter_host_lost();
        return;
    }

    if (phase_ == RoundPhase::COMMITTING) {
        if (!session_.host()) {
            return;
        }

        check_commits(elapsed_ticks);
        return;
    }

    if (phase_ == RoundPhase::REVEALING) {
        if (!session_.host()) {
            // Clients wait for authoritative ROUND_FINAL from the host.
            return;
        }

        phase_ticks_ = saturating_add(phase_ticks_, elapsed_ticks);
        const bool limited = options_.reveal_limit_ticks > 0;
        const bool time_up = limited && phase_ticks_ >= options_.reveal_limit_ticks;
        for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
            PeerSlot& slot = peers_[peer];
            if (slot.state != PeerState::WAITING_REVEAL) {
                continue;
            }

            // With a limit only a new chunk counts: a peer that shows
            // progress still owes its recording.
            slot.quiet_ticks = saturating_add(slot.quiet_ticks, elapsed_ticks);
            slot.reveal_quiet_ticks = saturating_add(slot.reveal_quiet_ticks, elapsed_ticks);
            const std::uint32_t quiet = limited ? slot.reveal_quiet_ticks : slot.quiet_ticks;
            if (!session_.playing(peer)) {
                mark_peer_left(peer, RoundPeerFault::DISCONNECTED);
            } else if (time_up || (options_.reveal_timeout_ticks > 0 && quiet >= options_.reveal_timeout_ticks)) {
                mark_peer_left(peer, RoundPeerFault::REVEAL_TIMEOUT);
            }
        }

        finish_if_ready();
    }
}

bool RoundExchange::waits_for(std::size_t peer) const {
    return session_.playing(peer) && peers_[peer].state != PeerState::COMMITTED && !peers_[peer].left_out;
}

// Whether a peer that is waited for has shown nothing for as long as it may.
bool RoundExchange::stands_still(const PeerSlot& slot) const {
    const std::uint32_t allowed =
        slot.heard ? options_.stall_ticks : std::max(options_.stall_ticks, options_.first_progress_ticks);
    return options_.stall_ticks > 0 && slot.quiet_ticks >= allowed;
}

// The round goes on without the recordings that haven't come. Who stood still
// all the while isn't waited for again until it is heard.
void RoundExchange::close_without_the_silent() {
    for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
        if (waits_for(peer) && stands_still(peers_[peer])) {
            peers_[peer].left_out = true;
        }
    }

    static_cast<void>(close_round());
}

void RoundExchange::check_commits(std::uint32_t elapsed_ticks) {
    phase_ticks_ = saturating_add(phase_ticks_, elapsed_ticks);
    const std::uint32_t counted = std::min(elapsed_ticks, ROUND_MOST_STALL_TICKS_COUNTED);
    bool all_committed = true;
    bool all_stand_still = true;
    for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
        if (!waits_for(peer)) {
            continue;
        }

        PeerSlot& slot = peers_[peer];
        slot.quiet_ticks = saturating_add(slot.quiet_ticks, counted);
        all_committed = false;
        all_stand_still = all_stand_still && stands_still(slot);
    }

    if (all_committed) {
        static_cast<void>(close_round());
        return;
    }

    std::optional<RoundClosing> reason;
    if (options_.commit_timeout_ticks > 0 && phase_ticks_ >= options_.commit_timeout_ticks) {
        reason = RoundClosing::TIME_OVER;
    } else if (all_stand_still) {
        reason = RoundClosing::STOOD_STILL;
    }

    // Whoever goes on standing still as the time runs out isn't given the grace
    // twice.
    const bool still_closing = closing_ && (reason == closing_ || all_stand_still);
    closing_ticks_ = still_closing ? saturating_add(closing_ticks_, counted) : 0;
    if (reason != closing_) {
        closing_ = reason;
        if (reason && options_.closing_grace_ticks > 0) {
            enqueue_own(encode_closing({.round = round_, .reason = *reason}));
        }
    }

    if (closing_ && closing_ticks_ >= options_.closing_grace_ticks) {
        close_without_the_silent();
    }
}

void RoundExchange::tell_progress(std::uint32_t elapsed_ticks) {
    if (phase_ == RoundPhase::IDLE || phase_ == RoundPhase::HOST_LOST) {
        return;
    }

    if (!session_.host()) {
        // While it runs: a pause it only now comes back from doesn't count.
        std::uint32_t& own_quiet_ticks = peers_[session_.local()].quiet_ticks;
        own_quiet_ticks = saturating_add(own_quiet_ticks, std::min(elapsed_ticks, std::uint32_t{1}));

        PeerSlot& host = peers_[0];
        const std::uint32_t wait = host.heard ? options_.host_silence_ticks : options_.host_startup_ticks;
        if (wait > 0) {
            host.quiet_ticks =
                saturating_add(host.quiet_ticks, std::min(elapsed_ticks, ROUND_MOST_STALL_TICKS_COUNTED));
            if (host.quiet_ticks >= wait) {
                enter_host_lost();
                return;
            }
        }
    }

    progress_ticks_ = saturating_add(progress_ticks_, elapsed_ticks);
    if (options_.progress_interval_ticks == 0 || progress_ticks_ < options_.progress_interval_ticks ||
        (!session_.host() && !progressed_)) {
        return;
    }

    progress_ticks_ = 0;
    progressed_ = false;
    enqueue_own(encode_progress({.round = round_}));
}

void RoundExchange::refuse_version(std::size_t peer) {
    const PeerState state = peers_[peer].state;
    if ((phase_ == RoundPhase::COMMITTING || phase_ == RoundPhase::REVEALING) &&
        (state == PeerState::NONE || state == PeerState::WAITING_REVEAL) && !announced_left_[peer]) {
        mark_peer_left(peer, RoundPeerFault::OTHER_VERSION);
    }
}

void RoundExchange::finish_if_ready() {
    if (!session_.host()) {
        return;
    }

    const bool pending =
        std::ranges::any_of(peers_, [](const PeerSlot& slot) { return slot.state == PeerState::WAITING_REVEAL; });
    if (pending) {
        return;
    }

    RoundFinalMessage final_msg{.round = round_, .verified = {}, .left = {}};
    for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
        const PeerSlot& slot = peers_[peer];
        if (slot.payload) {
            final_msg.verified.push_back(static_cast<std::uint8_t>(peer));
        } else if (slot.state == PeerState::LEFT) {
            final_msg.left.push_back({.peer = static_cast<std::uint8_t>(peer), .fault = slot.fault});
        }
    }

    const auto bytes = encode_round_final(final_msg, session_.peers()).value();
    phase_ = RoundPhase::COMPLETE;
    enqueue_own(bytes);
}

RoundResult RoundExchange::result() const {
    RoundResult out{.round = round_, .accepted = accepted_, .verified = {}, .left_peers = {}};
    for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
        const PeerSlot& slot = peers_[peer];
        if (slot.payload) {
            out.verified.push_back({.peer = static_cast<std::uint8_t>(peer), .payload = *slot.payload});
        } else if (slot.state == PeerState::LEFT) {
            out.left_peers.push_back({.peer = static_cast<std::uint8_t>(peer), .fault = slot.fault});
        }
    }

    return out;
}

}  // namespace wh::protocol::session
