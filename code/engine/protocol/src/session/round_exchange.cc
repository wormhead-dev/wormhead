// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/protocol/session/round_exchange.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace wh::protocol::session {

namespace {

std::uint32_t message_round(const RoundMessage& message) {
    return std::visit([](const auto& value) { return value.round; }, message);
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
    std::size_t total = 0;
    for (const PeerSlot& slot : peers_) {
        total += slot.pending_outbound.size();
    }

    return total;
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
    local_submitted_ = false;
    local_nonce_ = {};
    local_payload_ = {};
    local_encoded_.clear();
    local_hash_ = {};
    accepted_.clear();

    for (PeerSlot& slot : peers_) {
        slot.state = PeerState::NONE;
        slot.hash = {};
        slot.reassembler.reset(round_, options_.max_payload_bytes);
        slot.buffered_chunks.clear();
        slot.payload.reset();
        slot.fault = RoundPeerFault::INVALID_REVEAL;
    }
}

std::expected<void, RoundError> RoundExchange::submit_local(const RoundNonce& nonce, const RoundPayload& payload) {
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

    if (!session_.host()) {
        enqueue_own(encode_commit({.round = round_, .hash = local_hash_}));
    }

    return {};
}

bool RoundExchange::close_round() {
    if (!session_.host() || phase_ != RoundPhase::COMMITTING) {
        return false;
    }

    for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
        if (peer != session_.local() && !session_.playing(peer) && !announced_left_[peer]) {
            mark_peer_left(peer, RoundPeerFault::DISCONNECTED);
        }
    }

    CloseListMessage close_list{.round = round_, .entries = {}};
    for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
        if (peers_[peer].state == PeerState::COMMITTED) {
            close_list.entries.push_back({.peer = static_cast<std::uint8_t>(peer), .hash = peers_[peer].hash});
        }
    }

    const auto bytes = encode_close_list(close_list, session_.peers()).value();
    enqueue_own(bytes);
    enter_revealing(close_list);
    return true;
}

void RoundExchange::tick() {
    if (phase_ == RoundPhase::HOST_LOST) {
        return;
    }

    drain_pending();
    consume_inbound();
    check_progress();
    drain_pending();
}

void RoundExchange::enqueue_own(const std::vector<std::uint8_t>& body) {
    const auto sender = static_cast<std::uint8_t>(session_.local());
    if (!session_.host()) {
        peers_[0].pending_outbound.push_back({.sender = sender, .body = body});
        return;
    }

    for (std::size_t target = 1; target < peers_.size(); ++target) {
        if (session_.present(target)) {
            peers_[target].pending_outbound.push_back({.sender = sender, .body = body});
        }
    }
}

void RoundExchange::enqueue_relay(std::size_t sender, std::span<const std::uint8_t> body) {
    const auto slot = static_cast<std::uint8_t>(sender);
    for (std::size_t target = 1; target < peers_.size(); ++target) {
        if (target != sender && session_.present(target)) {
            peers_[target].pending_outbound.push_back({.sender = slot, .body = {body.begin(), body.end()}});
        }
    }
}

void RoundExchange::drain_pending() {
    for (std::size_t target = 0; target < peers_.size(); ++target) {
        if (target == session_.local()) {
            continue;
        }

        auto& queue = peers_[target].pending_outbound;
        if (!session_.present(target)) {
            queue.clear();
            continue;
        }

        while (!queue.empty()) {
            const PendingMessage& next = queue.front();
            if (!session_.queue_round_to(target, next.sender, next.body)) {
                break;
            }

            queue.pop_front();
        }
    }

    session_.drain_round_now();
}

void RoundExchange::consume_inbound() {
    if (phase_ == RoundPhase::IDLE) {
        return;
    }

    for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
        if (peer == session_.local()) {
            continue;
        }

        while (!session_.round_inbound(peer).empty()) {
            const auto front = session_.round_inbound(peer).front();
            const std::vector<std::uint8_t> raw(front.begin(), front.end());
            const auto decoded = decode_round_message(raw, session_.peers(), options_.max_payload_bytes);
            if (!decoded) {
                session_.pop_round_inbound(peer);
                if (phase_ == RoundPhase::REVEALING && peers_[peer].state == PeerState::WAITING_REVEAL) {
                    mark_peer_left(peer, RoundPeerFault::INVALID_REVEAL);
                }

                continue;
            }

            const std::uint32_t msg_round = message_round(*decoded);
            if (msg_round > round_) {
                if (msg_round - round_ <= ROUND_FUTURE_WINDOW) {
                    // Keep future-round messages queued across active phases so
                    // reveals for a retained close list are never discarded.
                    break;
                }

                if (!session_.host() && peer == 0) {
                    enter_host_lost();
                    return;
                }

                session_.pop_round_inbound(peer);
                continue;
            }

            session_.pop_round_inbound(peer);
            if (msg_round != round_) {
                continue;
            }

            handle_message(peer, *decoded, raw);
        }
    }
}

void RoundExchange::handle_message(std::size_t sender, const RoundMessage& message, std::span<const std::uint8_t> raw) {
    if (const auto* commit = std::get_if<CommitMessage>(&message)) {
        if (session_.host() && phase_ == RoundPhase::COMMITTING && peers_[sender].state == PeerState::NONE &&
            session_.playing(sender)) {
            peers_[sender].state = PeerState::COMMITTED;
            peers_[sender].hash = commit->hash;
        }

        return;
    }

    if (const auto* close_list = std::get_if<CloseListMessage>(&message)) {
        if (!session_.host() && sender == 0 && phase_ == RoundPhase::COMMITTING) {
            enter_revealing(*close_list);
        }

        return;
    }

    if (const auto* chunk = std::get_if<RevealChunkMessage>(&message)) {
        handle_reveal_chunk(sender, *chunk, raw);
        return;
    }

    const auto& left = std::get<PeerLeftMessage>(message);
    if (!session_.host() && sender == 0) {
        PeerSlot& slot = peers_[left.peer];
        if (phase_ == RoundPhase::COMMITTING) {
            if (left.fault == RoundPeerFault::DISCONNECTED && left.peer != 0 && left.peer != session_.local()) {
                mark_peer_left(left.peer, left.fault);
            }
        } else if (phase_ == RoundPhase::REVEALING &&
                   (slot.state == PeerState::WAITING_REVEAL || slot.state == PeerState::VERIFIED)) {
            mark_peer_left(left.peer, left.fault);
        }
    }
}

void RoundExchange::handle_reveal_chunk(std::size_t sender, const RevealChunkMessage& chunk,
                                        std::span<const std::uint8_t> raw) {
    if (phase_ != RoundPhase::REVEALING) {
        return;
    }

    PeerSlot& slot = peers_[sender];
    if (slot.state != PeerState::WAITING_REVEAL) {
        return;
    }

    const auto assembled = slot.reassembler.push(chunk);
    if (!assembled) {
        mark_peer_left(sender, RoundPeerFault::INVALID_REVEAL);
        return;
    }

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
        mark_peer_left(sender, RoundPeerFault::HASH_MISMATCH);
        return;
    }

    auto payload = decode_round_payload(envelope.payload, rules_for(sender));
    if (!payload) {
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

void RoundExchange::enter_revealing(const CloseListMessage& close_list) {
    phase_ = RoundPhase::REVEALING;
    phase_ticks_ = 0;
    accepted_ = close_list.entries;

    for (PeerSlot& slot : peers_) {
        if (slot.state == PeerState::LEFT) {
            continue;
        }

        slot.state = PeerState::NONE;
        slot.hash = {};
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
        if (!local_submitted_) {
            peers_[local].state = PeerState::LEFT;
            peers_[local].fault = RoundPeerFault::INVALID_REVEAL;
        } else if (!sha256::constant_time_equal(peers_[local].hash, local_hash_)) {
            peers_[local].state = PeerState::LEFT;
            peers_[local].fault = RoundPeerFault::HASH_MISMATCH;
        } else {
            peers_[local].state = PeerState::VERIFIED;
            peers_[local].payload = local_payload_;
            auto chunks = chunk_round_reveal(round_, local_nonce_, local_encoded_, options_.max_payload_bytes).value();
            for (std::vector<std::uint8_t>& chunk : chunks) {
                enqueue_own(chunk);
            }
        }
    }

    finish_if_ready();
}

void RoundExchange::enter_host_lost() {
    phase_ = RoundPhase::HOST_LOST;
    accepted_.clear();
    for (PeerSlot& slot : peers_) {
        slot.state = PeerState::NONE;
        slot.reassembler.reset(round_, options_.max_payload_bytes);
        slot.buffered_chunks.clear();
        slot.payload.reset();
        slot.pending_outbound.clear();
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

void RoundExchange::check_progress() {
    if (!session_.host() && !session_.playing(0)) {
        // Host loss terminates the session without fabricating peer surrenders.
        enter_host_lost();
        return;
    }

    if (phase_ == RoundPhase::COMMITTING) {
        if (!session_.host()) {
            return;
        }

        ++phase_ticks_;
        const bool all_committed = [&] {
            for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
                if (session_.playing(peer) && peers_[peer].state != PeerState::COMMITTED) {
                    return false;
                }
            }

            return true;
        }();
        if (all_committed || (options_.commit_timeout_ticks > 0 && phase_ticks_ >= options_.commit_timeout_ticks)) {
            static_cast<void>(close_round());
        }

        return;
    }

    if (phase_ == RoundPhase::REVEALING) {
        ++phase_ticks_;
        if (!session_.host()) {
            // The host owns PEER_LEFT for every other peer so MASK can never
            // race ahead of relayed chunks.
            finish_if_ready();
            return;
        }

        for (std::size_t peer = 0; peer < peers_.size(); ++peer) {
            if (peers_[peer].state != PeerState::WAITING_REVEAL) {
                continue;
            }

            if (!session_.playing(peer)) {
                mark_peer_left(peer, RoundPeerFault::DISCONNECTED);
            } else if (options_.reveal_timeout_ticks > 0 && phase_ticks_ >= options_.reveal_timeout_ticks) {
                mark_peer_left(peer, RoundPeerFault::REVEAL_TIMEOUT);
            }
        }

        finish_if_ready();
    }
}

void RoundExchange::finish_if_ready() {
    const bool pending =
        std::ranges::any_of(peers_, [](const PeerSlot& slot) { return slot.state == PeerState::WAITING_REVEAL; });
    if (!pending) {
        phase_ = RoundPhase::COMPLETE;
    }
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
