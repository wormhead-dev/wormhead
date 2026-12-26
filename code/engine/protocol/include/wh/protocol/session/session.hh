// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::session -- WA.exe 3.8.1's in-game session: the object that
// carries a networked match's commands between the machines. Its spec is
// docs/formats/protocol/session.md.
//
// Every machine runs the whole match. Each frame the engine flushes its
// network queue into the session (flush); the session sends the frames as
// LZSS-compressed data packets, a client to the host and the host to every
// client, and the host relays every client's packets to the others. What
// arrives is decoded into one inbound queue per peer, which the engine pops.
// The session also keeps who is still playing (a host's mask, countdowns for
// peers leaving), a barrier the engine waits on, and the socket errors the
// engine reports as command 112.
//
// The session owns no socket and no clock: it talks to its connections through
// Link, and the caller calls service() 50 times a second and flush() once a
// frame.
#pragma once

#include <wh/protocol/commands.hh>
#include <wh/protocol/framing.hh>
#include <wh/protocol/session/block_queue.hh>
#include <wh/protocol/session/packet.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace wh::protocol::session {

// The most participants a session has, host included (the 13 status slots).
inline constexpr std::size_t MAX_PEERS = 13;
// The frame capacity the engine gives the session after constructing it and
// the queues' sizes.
inline constexpr std::size_t FRAME_CAPACITY = 1017;
inline constexpr std::size_t OUTBOUND_CAPACITY = 0x1000;
inline constexpr std::size_t INBOUND_CAPACITY = 0x4000;
// What a receive asks of its connection: 0x407 bytes of packet and the frame's
// header, compared as framing::Receiver:: receive compares its capacity.
inline constexpr std::size_t RECEIVE_CAPACITY = 0x40B;
// The service ticks a second.
inline constexpr std::int32_t SERVICE_RATE = 50;
// Default host timeout (10 s at 50 Hz) before removing a peer whose round
// outbound queue remains stalled.
inline constexpr std::uint32_t DEFAULT_ROUND_BACKLOG_TIMEOUT_TICKS = 500;

// Why a peer leaves. The engine passes 4 for a turn time-out and 5 for a
// backlog that held the frames too long; any other number is kept and passed
// on as it is.
enum class LeaveReason : std::int32_t {
    MISSING_FROM_MASK = 1,
    CONNECTION_LOST = 2,
    LEFT = 3,
    TIMED_OUT = 4,
    BACKLOG_RAN_OUT = 5,  // a backlog that held the frames too long
};

// One of the session's connections: on the host, link i serves slot i + 1; on
// a client, its one link is the host. A link frames what it sends on its
// channel and keeps what the socket could not take yet as its backlog.
class Link {
public:
    Link() = default;
    Link(const Link&) = delete;
    Link& operator=(const Link&) = delete;
    Link(Link&&) = delete;
    Link& operator=(Link&&) = delete;
    virtual ~Link() = default;

    // The connection is up, and it is still connecting.
    [[nodiscard]] virtual bool connected() const = 0;
    [[nodiscard]] virtual bool connecting() const = 0;
    // The bytes waiting to be sent.
    [[nodiscard]] virtual std::int32_t send_backlog() const = 0;
    // The next message's body for the current channel, if its whole frame is
    // within `capacity` bytes; otherwise the socket error WA.exe would read
    // after the call (10035 when nothing waits).
    virtual std::expected<std::vector<std::uint8_t>, std::int32_t> receive(std::size_t capacity) = 0;
    // Framed and sent, or kept as backlog; the socket error when the send
    // failed.
    virtual std::expected<void, std::int32_t> send(std::span<const std::uint8_t> body) = 0;
    // Closed with `reason`; the socket error the close returned, 0 for none.
    virtual std::int32_t close(LeaveReason reason) = 0;
    // The channel the link frames on.
    virtual void set_channel(framing::Channel channel) = 0;

    // Marks whether the link carries WORMHEAD's opt-in round channel so
    // transport adapters close the underlying socket only while it does.
    virtual void set_round_transport(bool /*enabled*/) {}
};

// A peer's status: what the status queries read.
enum class PeerStatus : std::int32_t {
    GONE = -2,
    // Leaving, or never in the session.
    LEAVING = -1,
    // Left cleanly (reason 3).
    LEFT = 0,
    PLAYING = 1,
};

// Which call failed (the close's report has 0xFF).
enum class SocketCall : std::uint8_t {
    HOST_RECEIVE = 0,
    HOST_RELAY = 1,
    CLIENT_RECEIVE = 2,
    HOST_SEND = 3,
    CLIENT_SEND = 4,
    CLOSE = 0xFF,
};

// A socket error the engine reports as command 112 subtype 1: {1, slot, a
// value of the match's own, error - 10000 as 16 bits, the call}.
struct SocketReport {
    std::size_t slot = 0;
    std::int32_t error = 0;
    SocketCall call = SocketCall::HOST_RECEIVE;

    friend bool operator==(const SocketReport&, const SocketReport&) = default;
};

// The barrier's phase.
enum class BarrierPhase : std::int32_t {
    IDLE = 0,
    ARMED = 1,
    WAITING = 2,
};

struct SessionOptions {
    // The participants, host included, and this machine's slot (0 on the
    // host).
    std::size_t peers = 0;
    std::size_t local = 0;
    // The logic version every command is encoded and decoded at.
    std::int32_t logic_version = 0;
    // Each participant's logic version.
    std::vector<std::int32_t> peer_versions;
    std::size_t frame_capacity = session::FRAME_CAPACITY;
};

enum class SetupError : std::uint8_t {
    NO_PEERS,           // no participants, or more than max_peers
    LOCAL_OUT_OF_RANGE,
    VERSIONS_MISMATCH,  // not one version per participant
    LINKS_MISMATCH,     // a host needs peers - 1 links, a client one
    NULL_LINK,
};

// Options and links checked for a session.
class Setup {
public:
    [[nodiscard]] static std::expected<Setup, SetupError> make(SessionOptions options, std::vector<Link*> links);

private:
    friend class Session;

    Setup(SessionOptions options, std::vector<Link*> links) : options_(std::move(options)), links_(std::move(links)) {}

    SessionOptions options_;
    std::vector<Link*> links_;
};

// A data packet the session took in.
struct Received {
    std::size_t sender = 0;
    // The sequence number less the one expected (0 when in order).
    std::int32_t gap = 0;
    std::vector<std::uint8_t> body;
};

// Every call naming a peer takes one below peers(); WA.exe reads past its
// connections for any other.
class Session {
public:
    // Every link goes on the game channel.
    explicit Session(Setup setup);
    // The links go back on the lobby channel.
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Session(Session&&) = delete;
    Session& operator=(Session&&) = delete;

    // The barrier is armed and the queue's commands become one block of the
    // outbound queue (serialize_frame). False when the outbound queue has no
    // room for it: the game crashes there; the library drops it.
    bool flush(std::deque<commands::Command>& queue);

    // 50 times a second: the peers' connections are checked (the host's mask
    // goes out when it changes), the leaving countdowns run, the outbound
    // queue drains when due, and what arrived is decoded into the inbound
    // queues.
    void service();

    // The drain as the engine and the manager call it, the countdown then at
    // 100: what the outbound queue holds goes out now, unless a peer's backlog
    // holds it.
    void drain_now();

    // `peer` leaves for `reason`. False for the local slot, or a peer already
    // leaving or gone.
    bool set_peer_state(std::size_t peer, LeaveReason reason);

    // The send backlog of the link that serves `peer`, in percent of 4096
    // bytes, at least 1 while anything waits; 0 for the local slot or a peer
    // not present.
    [[nodiscard]] std::int32_t send_backlog(std::size_t peer) const;
    // The outbound queue's fill, 1 when it holds blocks and the fill rounds to
    // 0.
    [[nodiscard]] std::int32_t outbound_fill() const;

    // The three status queries: the peer's status is at least LEAVING,
    // PLAYING, at least LEFT.
    [[nodiscard]] bool present(std::size_t peer) const { return status(peer) >= PeerStatus::LEAVING; }

    [[nodiscard]] bool playing(std::size_t peer) const { return status(peer) == PeerStatus::PLAYING; }

    [[nodiscard]] bool in_match(std::size_t peer) const { return status(peer) >= PeerStatus::LEFT; }

    // The link serving `peer` is still connecting; false for the local slot.
    [[nodiscard]] bool connecting(std::size_t peer) const;

    // True while the barrier is busy. It waits for the outbound queue and
    // every backlog to empty, then sends a request and waits for every present
    // peer's acknowledgement. The host does not relay control packets, so with
    // three peers or more a client's barrier waits on clients that never
    // answer, until they leave, as in WA.exe.
    bool barrier();

    // The commands that arrived from `peer`, oldest first: each block is the
    // command's id as a dword, then its payload rounded up to dwords
    // (inbound_command reads one).
    [[nodiscard]] const BlockQueue& inbound(std::size_t peer) const { return peers_[peer].inbound; }

    void pop_inbound(std::size_t peer) { peers_[peer].inbound.pop(); }

    // WORMHEAD's opt-in round channel (PacketType::ROUND). Disabled by default
    // so WA.exe sessions stay byte-identical and ignore type 4.
    void enable_round_channel();

    [[nodiscard]] bool round_channel() const { return round_channel_; }

    // Queues a round message from this machine (host broadcasts to all other
    // present peers atomically; a client sends to the host). Returns false
    // without dropping when disabled, invalidly sized, or a target queue is full.
    [[nodiscard]] bool queue_round(std::span<const std::uint8_t> body);

    // Host-only relay: queues `body` with header slot set to the authenticated
    // `sender` for every other present peer atomically.
    [[nodiscard]] bool queue_round_from(std::size_t sender, std::span<const std::uint8_t> body);

    // Queues `body` with header slot `sender` for a single recipient `target`,
    // isolating per-link outbound backpressure on the host.
    [[nodiscard]] bool queue_round_to(std::size_t target, std::size_t sender, std::span<const std::uint8_t> body);

    // Sets how many stalled service ticks the host tolerates on one peer's
    // round outbound queue before removing that peer (0 disables removal).
    void set_round_backlog_timeout(std::uint32_t ticks) { round_backlog_timeout_ticks_ = ticks; }

    // Sends queued round messages now while each peer's backlog stays below 75%.
    void drain_round_now() { drain_round(false); }

    // Polls inbound round messages up to the fill limit without advancing
    // service ticks or stall counters. True when round messages wait to read.
    [[nodiscard]] bool poll_round_now();

    [[nodiscard]] const BlockQueue& round_inbound(std::size_t peer) const { return peers_[peer].round_inbound; }

    void pop_round_inbound(std::size_t peer) { peers_[peer].round_inbound.pop(); }

    [[nodiscard]] std::int32_t round_outbound_fill() const;

    [[nodiscard]] bool round_outbound_empty(std::size_t peer) const { return peers_[peer].round_outbound.empty(); }

    [[nodiscard]] bool has_pending_round_delivery() const;

    // The match engine is attached: from now on socket errors are kept and
    // reported.
    void attach_engine() { engine_attached_ = true; }

    // The socket errors since the last take, in order.
    [[nodiscard]] std::vector<SocketReport> take_reports() { return std::exchange(reports_, {}); }

    [[nodiscard]] std::size_t peers() const { return peer_count_; }

    [[nodiscard]] std::size_t local() const { return local_; }

    [[nodiscard]] bool host() const { return local_ == 0; }

    [[nodiscard]] std::int32_t logic_version() const { return logic_version_; }

    [[nodiscard]] PeerStatus status(std::size_t peer) const { return statuses_[peer]; }

    // The leaving countdown in service ticks, and the reason kept for it.
    [[nodiscard]] std::int32_t leaving_countdown(std::size_t peer) const { return peers_[peer].countdown; }

    [[nodiscard]] LeaveReason leaving_reason(std::size_t peer) const { return peers_[peer].reason; }

    // The next sequence number out, and the next expected from `peer`.
    [[nodiscard]] std::uint32_t next_sequence() const { return next_sequence_; }

    [[nodiscard]] std::uint32_t expected_sequence(std::size_t peer) const { return peers_[peer].expected; }

    // The host's mask of the peers still in the match.
    [[nodiscard]] std::uint32_t mask() const { return mask_; }

    [[nodiscard]] BarrierPhase barrier_phase() const { return barrier_phase_; }

    [[nodiscard]] std::uint32_t barrier_sequence() const { return barrier_sequence_; }

    [[nodiscard]] bool acknowledged(std::size_t peer) const { return acknowledgements_[peer]; }

    // The service ticks until the outbound queue drains.
    [[nodiscard]] std::int32_t drain_countdown() const { return drain_countdown_; }

    [[nodiscard]] const BlockQueue& outbound() const { return outbound_; }

private:
    struct Peer {
        BlockQueue inbound{INBOUND_CAPACITY};
        BlockQueue round_inbound{INBOUND_CAPACITY};
        BlockQueue round_outbound{OUTBOUND_CAPACITY};
        std::uint32_t round_stall_ticks = 0;
        std::int32_t version = 0;
        // The last error kept for each SocketCall 0 to 4.
        std::array<std::int32_t, 5> errors{-1, -1, -1, -1, -1};
        std::uint32_t expected = 1;
        std::int32_t countdown = 0;
        LeaveReason reason{};
    };

    [[nodiscard]] Link& link_for(std::size_t peer) const;
    void send(std::span<const std::uint8_t> packet);
    void send_data(std::span<const std::uint8_t> body);
    void send_control(PacketType type, std::uint32_t value);
    [[nodiscard]] std::optional<Received> receive();
    [[nodiscard]] std::optional<Received> host_receive();
    [[nodiscard]] std::optional<Received> client_receive();
    void control(PacketType type, std::uint32_t value, std::size_t sender);
    void leave_missing(std::uint32_t mask);
    std::int32_t sink_leave(std::size_t peer, LeaveReason reason);
    void drop(std::size_t peer, LeaveReason reason);
    void check_host_links();
    void drain();
    void drain_round(bool count_stall);
    void poll();
    void process_data(const Received& received);
    void decode(std::size_t sender, std::span<const std::uint8_t> body);
    void push_inbound(std::size_t peer, commands::Id id, std::span<const std::uint8_t> payload);
    void push_words(std::size_t peer, commands::Id id, std::span<const std::int32_t> words);
    void report(SocketCall call, std::size_t slot, bool succeeded, std::int32_t error);
    [[nodiscard]] std::int32_t max_backlog() const;
    [[nodiscard]] std::int32_t max_inbound_fill() const;
    [[nodiscard]] std::int32_t max_round_inbound_fill() const;
    [[nodiscard]] bool push_round_to(std::size_t target, std::uint8_t sender, std::span<const std::uint8_t> body);
    [[nodiscard]] bool queue_round_except(std::size_t sender, std::size_t exclude, std::span<const std::uint8_t> body);

    std::size_t peer_count_;
    std::size_t local_;
    std::int32_t logic_version_;
    std::size_t frame_capacity_;
    std::vector<Link*> links_;
    std::vector<Peer> peers_;
    std::array<PeerStatus, MAX_PEERS> statuses_{};
    std::array<bool, MAX_PEERS> acknowledgements_{};
    BlockQueue outbound_{OUTBOUND_CAPACITY};
    bool round_channel_ = false;
    bool round_message_taken_ = false;
    bool round_control_taken_ = false;
    bool round_non_round_taken_ = false;
    std::uint32_t round_backlog_timeout_ticks_ = DEFAULT_ROUND_BACKLOG_TIMEOUT_TICKS;
    std::int32_t drain_countdown_ = 100;
    std::uint32_t next_sequence_ = 1;
    std::uint32_t mask_ = 0xFFFFFFFF;
    BarrierPhase barrier_phase_ = BarrierPhase::IDLE;
    std::uint32_t barrier_sequence_ = 0;
    bool engine_attached_ = false;
    std::vector<SocketReport> reports_;
};

// The command an inbound block holds: its id and its payload, rounded up to
// dwords. A block the session pushed for an undecompressed body (id 110) can
// be longer than commands::Payload holds.
struct InboundCommand {
    std::uint32_t id = 0;
    std::span<const std::uint8_t> payload;
};

[[nodiscard]] InboundCommand inbound_command(std::span<const std::uint8_t> block);

// The ids that pass whatever the sender's status, and that a clean leave
// keeps.
[[nodiscard]] bool control_command(std::uint32_t id);

}  // namespace wh::protocol::session
