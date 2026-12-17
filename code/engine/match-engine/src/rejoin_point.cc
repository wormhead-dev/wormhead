// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/rejoin_point.hh>

#include <wh/match_engine/hidden_script.hh>
#include <wh/protocol/session/session.hh>
#include <wh/protocol/sha256.hh>
#include <wh/sim/command.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_cursor.hh>
#include <wh/sim/state/match_transient.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace wh::match_engine {

namespace {

constexpr std::array<std::uint8_t, 4> MAGIC{'W', 'H', 'R', 'J'};
constexpr std::uint32_t FORM = 1;

// A step's tag.
constexpr std::uint8_t INPUT = 1;
constexpr std::uint8_t COMMANDS = 2;
constexpr std::uint8_t REPEAT = 4;

// A varint's bits a byte, and the bit that says another byte follows.
constexpr std::uint32_t VARINT_BITS = 7;
constexpr std::uint32_t VARINT_MORE = 0x80;
constexpr std::uint32_t VARINT_MASK = 0x7F;
// The fifth byte's place and bits.
constexpr std::uint32_t LAST_SHIFT = 4 * VARINT_BITS;
constexpr std::uint32_t LAST_BITS = 0x0F;

// The keys' flags.
constexpr std::uint8_t TEAM_REPLAY_KEY = 1U << 0U;
constexpr std::uint8_t MANAGER_REPLAY_KEY = 1U << 1U;
constexpr std::uint8_t SKIP_KEY = 1U << 2U;
constexpr std::uint8_t SLOWDOWN_ENDED = 1U << 3U;
constexpr std::uint8_t QUEUE_DRAINED = 1U << 4U;
constexpr std::uint8_t ENGINE_FRAME_HELD = 1U << 5U;
constexpr std::uint8_t HAS_CURSOR = 1U << 6U;
constexpr std::uint8_t HAS_ENDS_AFTER = 1U << 7U;

// A move's player: its script and commit are there.
constexpr std::uint8_t HAS_SCRIPT = 1;
constexpr std::uint8_t HAS_COMMIT = 2;

std::uint32_t zigzag(std::int32_t value) {
    const auto bits = static_cast<std::uint32_t>(value);
    return (bits << 1U) ^ (value < 0 ? ~std::uint32_t{0} : 0U);
}

std::int32_t unzigzag(std::uint32_t value) { return static_cast<std::int32_t>((value >> 1U) ^ (0U - (value & 1U))); }

class Writer {
public:
    void byte(std::uint8_t value) { bytes_.push_back(value); }

    void number(std::uint32_t value) {
        while (value > VARINT_MASK) {
            byte(static_cast<std::uint8_t>((value & VARINT_MASK) | VARINT_MORE));
            value >>= VARINT_BITS;
        }

        byte(static_cast<std::uint8_t>(value));
    }

    void size(std::size_t value) { number(static_cast<std::uint32_t>(value)); }

    void signed_number(std::int32_t value) { number(zigzag(value)); }

    void bytes(std::span<const std::uint8_t> values) { bytes_.insert(bytes_.end(), values.begin(), values.end()); }

    template <std::size_t N>
    void numbers(const std::array<std::uint8_t, N>& values) {
        for (const std::uint8_t value : values) {
            number(value);
        }
    }

    template <std::size_t N>
    void numbers(const std::array<std::int32_t, N>& values) {
        for (const std::int32_t value : values) {
            signed_number(value);
        }
    }

    // A set of flags, a bit each.
    template <std::size_t N>
    void flags(const std::array<bool, N>& values) {
        std::uint32_t bits = 0;

        for (std::size_t index = 0; index < N; ++index) {
            bits |= values[index] ? 1U << index : 0U;
        }

        number(bits);
    }

    [[nodiscard]] std::vector<std::uint8_t> take() { return std::move(bytes_); }

private:
    std::vector<std::uint8_t> bytes_;
};

// Reads the bytes in order; once anything is wrong every read gives zeros
// and the reader stays failed.
class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    std::uint8_t byte() {
        if (bytes_.empty()) {
            failed_ = true;
            return 0;
        }

        const std::uint8_t value = bytes_.front();
        bytes_ = bytes_.subspan(1);
        return value;
    }

    // A number of five bytes at most, the fifth holding the top four bits.
    std::uint32_t number() {
        std::uint32_t value = 0;

        for (std::uint32_t shift = 0;; shift += VARINT_BITS) {
            const std::uint32_t next = byte();
            if (shift == LAST_SHIFT && next > LAST_BITS) {
                failed_ = true;
                return 0;
            }

            value |= (next & VARINT_MASK) << shift;

            if ((next & VARINT_MORE) == 0) {
                return value;
            }
        }
    }

    // A number no more than `most`.
    std::size_t count(std::size_t most) {
        const std::uint32_t value = number();
        if (value > most) {
            failed_ = true;
            return 0;
        }

        return value;
    }

    std::int32_t signed_number() { return unzigzag(number()); }

    // A signed number within T's range.
    template <typename T>
    T narrow() {
        const std::int32_t value = signed_number();
        if (value < std::numeric_limits<T>::min() || value > std::numeric_limits<T>::max()) {
            failed_ = true;
            return 0;
        }

        return static_cast<T>(value);
    }

    std::span<const std::uint8_t> bytes(std::size_t count) {
        if (bytes_.size() < count) {
            failed_ = true;
            bytes_ = {};
            return {};
        }

        const auto taken = bytes_.first(count);
        bytes_ = bytes_.subspan(count);
        return taken;
    }

    template <std::size_t N>
    void numbers(std::array<std::uint8_t, N>& values) {
        for (std::uint8_t& value : values) {
            value = static_cast<std::uint8_t>(count(std::numeric_limits<std::uint8_t>::max()));
        }
    }

    template <std::size_t N>
    void numbers(std::array<std::int32_t, N>& values) {
        for (std::int32_t& value : values) {
            value = signed_number();
        }
    }

    template <std::size_t N>
    void flags(std::array<bool, N>& values) {
        const std::size_t bits = count((std::size_t{1} << N) - 1);

        for (std::size_t index = 0; index < N; ++index) {
            values[index] = ((bits >> index) & 1U) != 0;
        }
    }

    void fail() { failed_ = true; }

    [[nodiscard]] bool failed() const { return failed_; }

    // Every byte was read, and no more.
    [[nodiscard]] bool whole() const { return !failed_ && bytes_.empty(); }

private:
    std::span<const std::uint8_t> bytes_;
    bool failed_ = false;
};

void write_session(Writer& out, const protocol::session::Rejoining& session) {
    out.size(session.expected.size());

    for (const std::uint32_t sequence : session.expected) {
        out.number(sequence);
    }

    out.size(session.statuses.size());

    for (const protocol::session::PeerStatus status : session.statuses) {
        out.signed_number(std::to_underlying(status));
    }
}

protocol::session::Rejoining read_session(Reader& in) {
    protocol::session::Rejoining session;
    session.expected.resize(in.count(NETWORK_PEERS));

    for (std::uint32_t& sequence : session.expected) {
        sequence = in.number();
    }

    session.statuses.resize(in.count(NETWORK_PEERS));

    for (protocol::session::PeerStatus& status : session.statuses) {
        const std::int32_t value = in.signed_number();
        if (value < std::to_underlying(protocol::session::PeerStatus::GONE) ||
            value > std::to_underlying(protocol::session::PeerStatus::PLAYING)) {
            in.fail();
        }

        status = static_cast<protocol::session::PeerStatus>(value);
    }

    return session;
}

void write_presence(Writer& out, const sim::PlayerPresence& presence) {
    for (const sim::LeaveReason reason : presence.left_reason) {
        out.signed_number(std::to_underlying(reason));
    }

    out.numbers(presence.in_match);
    out.numbers(presence.connected);
    out.numbers(presence.leave_noted);

    for (const sim::HostMark mark : presence.host_marks) {
        out.signed_number(std::to_underlying(mark));
    }

    out.signed_number(presence.host);
    out.numbers(presence.quit_waiting);
    out.signed_number(presence.quit_queue_end);
    out.signed_number(std::to_underlying(presence.end_assumed));
    out.numbers(presence.in_match_before);
    out.signed_number(presence.assumption_dropped_frame);
}

sim::PlayerPresence read_presence(Reader& in) {
    sim::PlayerPresence presence;

    for (sim::LeaveReason& reason : presence.left_reason) {
        reason = static_cast<sim::LeaveReason>(in.signed_number());
    }

    in.numbers(presence.in_match);
    in.numbers(presence.connected);
    in.numbers(presence.leave_noted);

    for (sim::HostMark& mark : presence.host_marks) {
        mark = static_cast<sim::HostMark>(in.signed_number());
    }

    presence.host = in.narrow<std::int8_t>();
    in.numbers(presence.quit_waiting);
    presence.quit_queue_end = in.narrow<std::int8_t>();
    presence.end_assumed = static_cast<sim::EndAssumption>(in.narrow<std::int8_t>());
    in.numbers(presence.in_match_before);
    presence.assumption_dropped_frame = in.signed_number();
    return presence;
}

void write_move(Writer& out, const HiddenMove& move) {
    out.number(move.turn);
    out.number(move.players);
    out.number(move.refused);
    out.number(move.sitting);

    for (std::size_t player = 0; player < NETWORK_PEERS; ++player) {
        const std::optional<HiddenScript>& script = move.scripts.at(player);
        const std::optional<HiddenCommit>& commit = move.commits.at(player);
        out.byte(
            static_cast<std::uint8_t>((script.has_value() ? HAS_SCRIPT : 0U) | (commit.has_value() ? HAS_COMMIT : 0U)));

        if (script.has_value()) {
            const std::vector<std::uint8_t> bytes = script_bytes(script.value());
            out.size(bytes.size());
            out.bytes(bytes);
        }

        if (commit.has_value()) {
            out.number(commit->check);
            out.bytes(commit->digest);
        }

        out.size(move.reveals.at(player).size());
        out.bytes(move.reveals.at(player));
    }
}

HiddenMove read_move(Reader& in) {
    HiddenMove move;
    move.turn = in.number();
    move.players = in.number();
    move.refused = in.number();
    move.sitting = in.number();

    for (std::size_t player = 0; player < NETWORK_PEERS && !in.failed(); ++player) {
        const std::uint8_t held = in.byte();
        if ((held & ~(HAS_SCRIPT | HAS_COMMIT)) != 0) {
            in.fail();
        }

        if ((held & HAS_SCRIPT) != 0) {
            const std::uint32_t size = in.number();
            move.scripts.at(player) = script_of(in.bytes(size));

            if (!move.scripts.at(player).has_value()) {
                in.fail();
            }
        }

        if ((held & HAS_COMMIT) != 0) {
            HiddenCommit commit;
            commit.check = in.number();
            std::ranges::copy(in.bytes(protocol::SHA256_BYTES), commit.digest.begin());
            move.commits.at(player) = commit;
        }

        const std::span<const std::uint8_t> reveal = in.bytes(in.number());
        move.reveals.at(player).assign(reveal.begin(), reveal.end());
    }

    return move;
}

void write_input(Writer& out, const sim::LocalInput& input) {
    out.byte(static_cast<std::uint8_t>(
        (input.team_replay_key ? TEAM_REPLAY_KEY : 0U) | (input.manager_replay_key ? MANAGER_REPLAY_KEY : 0U) |
        (input.skip_key ? SKIP_KEY : 0U) | (input.slowdown_ended ? SLOWDOWN_ENDED : 0U) |
        (input.queue_drained ? QUEUE_DRAINED : 0U) | (input.engine_frame_held ? ENGINE_FRAME_HELD : 0U) |
        (input.cursor.has_value() ? HAS_CURSOR : 0U) | (input.ends_after.has_value() ? HAS_ENDS_AFTER : 0U)));
    out.signed_number(input.display_ticks);

    if (input.cursor.has_value()) {
        out.signed_number(input.cursor->x.raw());
        out.signed_number(input.cursor->y.raw());
    }

    out.flags(input.peers.present);
    out.flags(input.peers.playing);

    if (input.ends_after.has_value()) {
        out.size(input.ends_after.value());
    }
}

sim::LocalInput read_input(Reader& in) {
    sim::LocalInput input;
    const std::uint8_t flags = in.byte();
    input.team_replay_key = (flags & TEAM_REPLAY_KEY) != 0;
    input.manager_replay_key = (flags & MANAGER_REPLAY_KEY) != 0;
    input.skip_key = (flags & SKIP_KEY) != 0;
    input.slowdown_ended = (flags & SLOWDOWN_ENDED) != 0;
    input.queue_drained = (flags & QUEUE_DRAINED) != 0;
    input.engine_frame_held = (flags & ENGINE_FRAME_HELD) != 0;
    input.display_ticks = in.signed_number();

    if ((flags & HAS_CURSOR) != 0) {
        const math::Fixed x = math::Fixed::from_raw(in.signed_number());
        input.cursor = sim::MatchCursor{.x = x, .y = math::Fixed::from_raw(in.signed_number())};
    }

    in.flags(input.peers.present);
    in.flags(input.peers.playing);

    if ((flags & HAS_ENDS_AFTER) != 0) {
        input.ends_after = in.count(MOST_STEP_COMMANDS);
    }

    return input;
}

void write_commands(Writer& out, const std::vector<sim::Command>& commands) {
    out.size(commands.size());

    for (const sim::Command& command : commands) {
        out.signed_number(std::to_underlying(command.id));
        out.signed_number(command.size);
        out.size(command.payload.size());

        for (const std::int32_t word : command.payload) {
            out.signed_number(word);
        }
    }
}

std::vector<sim::Command> read_commands(Reader& in) {
    std::vector<sim::Command> commands(in.count(MOST_STEP_COMMANDS));

    for (sim::Command& command : commands) {
        command.id = static_cast<sim::MessageId>(in.signed_number());
        command.size = in.signed_number();
        command.payload.resize(in.count(MOST_PAYLOAD_WORDS));

        for (std::int32_t& word : command.payload) {
            word = in.signed_number();
        }

        if (in.failed()) {
            return {};
        }
    }

    return commands;
}

void write_steps(Writer& out, const std::vector<KeptStep>& steps) {
    out.size(steps.size());
    KeptStep before;
    std::size_t index = 0;

    while (index < steps.size()) {
        const auto run = static_cast<std::size_t>(
            std::distance(std::next(steps.begin(), static_cast<std::ptrdiff_t>(index)),
                          std::find_if(std::next(steps.begin(), static_cast<std::ptrdiff_t>(index)), steps.end(),
                                       [&](const KeptStep& step) { return step != before; })));
        if (run > 0) {
            out.byte(REPEAT);
            out.size(run);
            index += run;
            continue;
        }

        const KeptStep& step = steps[index];
        const bool input = step.input != before.input;
        const bool commands = step.commands != before.commands;
        out.byte(static_cast<std::uint8_t>((input ? INPUT : 0U) | (commands ? COMMANDS : 0U)));

        if (input) {
            write_input(out, step.input);
        }

        if (commands) {
            write_commands(out, step.commands);
        }

        before = step;
        ++index;
    }
}

std::vector<KeptStep> read_steps(Reader& in) {
    const std::size_t count = in.count(MOST_KEPT_STEPS);
    std::vector<KeptStep> steps;
    KeptStep before;

    while (steps.size() < count && !in.failed()) {
        const std::uint8_t tag = in.byte();

        if (tag == REPEAT) {
            const std::size_t run = in.count(count - steps.size());
            if (run == 0) {
                in.fail();
            }

            steps.insert(steps.end(), run, before);
            continue;
        }

        if ((tag & ~(INPUT | COMMANDS)) != 0) {
            in.fail();
        }

        if ((tag & INPUT) != 0) {
            before.input = read_input(in);
        }

        if ((tag & COMMANDS) != 0) {
            before.commands = read_commands(in);
        }

        steps.push_back(before);
    }

    return steps;
}

}  // namespace

std::vector<std::uint8_t> rejoin_point_bytes(const RejoinPoint& point) {
    Writer out;
    out.bytes(MAGIC);
    out.number(FORM);
    write_session(out, point.session);
    write_presence(out, point.presence);
    out.number(point.players);
    out.number(point.turn);
    out.number(point.quit);

    for (const RealtimeCheck& check : point.checks) {
        out.number(check.frame);
        out.number(check.checksum);
    }

    write_move(out, point.move);
    write_steps(out, point.steps);
    return out.take();
}

std::optional<RejoinPoint> rejoin_point_of(std::span<const std::uint8_t> bytes) {
    Reader in(bytes);
    const std::span<const std::uint8_t> magic = in.bytes(MAGIC.size());
    if (in.failed() || !std::ranges::equal(magic, MAGIC) || in.number() != FORM) {
        return std::nullopt;
    }

    RejoinPoint point;
    point.session = read_session(in);
    point.presence = read_presence(in);
    point.players = in.number();
    point.turn = in.number();
    point.quit = in.number();

    for (RealtimeCheck& check : point.checks) {
        check.frame = in.number();
        check.checksum = in.number();
    }

    point.move = read_move(in);
    point.steps = read_steps(in);

    if (!in.whole()) {
        return std::nullopt;
    }

    return point;
}

}  // namespace wh::match_engine
