// SPDX-License-Identifier: GPL-3.0-or-later
// The engine over a network (network.hh) on the start of a match the test
// sets up from a game folder it writes, made an online round of two
// machines: team 1 is the host's player's, team 2 the client's. Two engines
// joined by sessions over an in-memory wire play the same match; a host
// session the test drives gives one engine the commands WA.exe's host would
// send.
#include <wh/ids/weapon.hh>
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/hidden_script.hh>
#include <wh/match_engine/recording.hh>
#include <wh/match_engine/rejoin_point.hh>
#include <wh/protocol/lzss.hh>
#include <wh/protocol/session/packet.hh>
#include <wh/protocol/session/session.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/sync_command.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/match_data.hh>
#include <wh/sim/state/realtime.hh>
#include <wh/sim/state/team.hh>
#include <wh/sim/state/worm.hh>

#include <support/match_checks.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::match_engine;
namespace sim = wh::sim;
namespace protocol = wh::protocol;
namespace session = wh::protocol::session;

namespace {

// No keys: no team's commands, no presses.
class NoInput final : public LiveInput {
public:
    std::vector<sim::Command> produce(const sim::MatchState& /*match*/) override { return {}; }

    sim::LocalInput keys(const sim::MatchState& /*match*/) override { return {}; }
};

// One end of a connection: what it sends arrives at its peer's end.
class WireEnd final : public session::Link {
public:
    [[nodiscard]] bool connected() const override { return state == 3; }

    [[nodiscard]] bool connecting() const override { return state == 2; }

    [[nodiscard]] std::int32_t send_backlog() const override { return backlog; }

    std::expected<std::vector<std::uint8_t>, std::int32_t> receive(std::size_t /*capacity*/) override {
        while (!flight.empty() && flight.front().first <= clock) {
            inbox.push_back(std::move(flight.front().second));
            flight.pop_front();
        }

        if (inbox.empty()) {
            return std::unexpected(WOULD_BLOCK);
        }

        std::vector<std::uint8_t> next = std::move(inbox.front());
        inbox.pop_front();
        return next;
    }

    std::expected<void, std::int32_t> send(std::span<const std::uint8_t> body) override {
        if (send_error != 0) {
            return std::unexpected(send_error);
        }

        if (peer != nullptr) {
            peer->flight.emplace_back(peer->clock + latency, std::vector<std::uint8_t>(body.begin(), body.end()));
        }

        return {};
    }

    std::int32_t close(session::LeaveReason /*reason*/) override {
        state = 0;
        return 0;
    }

    void set_channel(protocol::framing::Channel /*channel*/) override {}

    static constexpr std::int32_t WOULD_BLOCK = 10035;
    std::int32_t state = 3;
    std::int32_t backlog = 0;
    std::int32_t send_error = 0;
    std::deque<std::vector<std::uint8_t>> inbox;
    WireEnd* peer = nullptr;
    // What is sent arrives `latency` ticks of its peer's clock on.
    std::uint64_t latency = 0;
    std::uint64_t clock = 0;
    std::deque<std::pair<std::uint64_t, std::vector<std::uint8_t>>> flight;
};

struct Wire {
    Wire() {
        host_end.peer = &client_end;
        client_end.peer = &host_end;
    }

    Wire(const Wire&) = delete;
    Wire& operator=(const Wire&) = delete;
    Wire(Wire&&) = delete;
    Wire& operator=(Wire&&) = delete;
    ~Wire() = default;

    WireEnd host_end;
    WireEnd client_end;
};

using Adjust = std::function<void(sim::MatchState&)>;

// An even rolling seed: the first team takes the first turn.
constexpr std::uint32_t FIRST_TEAM_OPENS = 0xDEADBEEE;

// The match's start as an online round sets it up on `local`'s machine.
sim::MatchState online_start(std::int8_t local) {
    wh::testing::SyntheticMatch match({.rolling_seed = FIRST_TEAM_OPENS});
    sim::MatchState state = std::move(match.built->state);
    sim::testing::time_sprites(state);
    state.setup.network = true;
    state.setup.local_player = local;
    sim::Settings& settings = state.settings;
    settings.participant_count = 2;
    settings.local_player = local;
    settings.local_participant = local;

    for (std::int8_t team = 0; team < 2; ++team) {
        settings.roster.at(static_cast<std::size_t>(team)).player = team;
        state.data.teams.teams.at(static_cast<std::size_t>(team)).player = team;
    }

    // As reset_presence leaves the players (wh-sim's presence.cc).
    sim::PlayerPresence& presence = state.transient.presence;
    presence = {};
    presence.host = local;

    for (std::size_t player = 0; player < 2; ++player) {
        presence.in_match.at(player) = 1;
        presence.connected.at(player) = 1;
        presence.host_marks.at(player) = sim::HostMark::GONE;
    }

    presence.host_marks.at(static_cast<std::size_t>(local)) = sim::HostMark::HOSTS;
    return state;
}

std::unique_ptr<session::Session> session_on(std::size_t local, std::vector<session::Link*> links, std::int32_t version,
                                             std::size_t peers = 2) {
    auto setup = session::Setup::make({.peers = peers,
                                       .local = local,
                                       .logic_version = version,
                                       .peer_versions = std::vector<std::int32_t>(peers, version)},
                                      std::move(links));
    REQUIRE(setup.has_value());
    return std::make_unique<session::Session>(std::move(setup).value());
}

EngineOptions recorded_options() {
    EngineOptions options;
    options.records = true;
    return options;
}

// One machine: its session, its engine, and what its steps were.
class Machine {
public:
    Machine(std::int8_t local, session::Link& link, const Adjust& adjust = {},
            EngineOptions options = recorded_options(), std::size_t peers = 2) {
        sim::MatchState state = online_start(local);
        state.settings.participant_count = static_cast<std::uint8_t>(peers);

        if (adjust) {
            adjust(state);
        }

        session = session_on(static_cast<std::size_t>(local), {&link}, state.settings.logic_version, peers);
        options.clock = [this] { return now; };
        options.after_step = [this](const sim::MatchState& match, const TakenStep& taken) {
            constexpr std::uint32_t CHECKED_EVERY = 100;

            if (match.data.frame.frame % CHECKED_EVERY == 0) {
                checksums[match.data.frame.frame] = sim::match_checksum(match);
            }

            if (match.transient.active_teams.remote > 0) {
                ++remote_steps;
            }

            steps.emplace_back(taken.commands.begin(),
                               std::next(taken.commands.begin(), static_cast<std::ptrdiff_t>(taken.taken)));
        };
        const std::uint32_t checksum = sim::match_checksum(state);
        engine = std::make_unique<Engine>(std::move(state), checksum, std::move(options),
                                          NetworkSource{.session = session.get(), .input = &keys});
    }

    EngineFrame frame() {
        ++now;
        return engine->frame();
    }

    [[nodiscard]] const NetworkWaits& waits() const { return engine->network_waits(); }

    [[nodiscard]] std::uint32_t frames() const { return engine->match().data.frame.frame; }

    std::uint64_t now = 5000;
    NoInput keys;
    std::unique_ptr<session::Session> session;
    // Every 100th frame's checksum.
    std::map<std::uint32_t, std::uint32_t> checksums;
    // The steps taken while a team of another machine's player was in play.
    std::size_t remote_steps = 0;
    std::vector<std::vector<sim::Command>> steps;
    std::unique_ptr<Engine> engine;
};

// Two machines over one wire.
struct Pair {
    explicit Pair(const Adjust& adjust = {}) : host(0, wire.host_end, adjust), client(1, wire.client_end, adjust) {}

    void frame() {
        host.frame();
        client.frame();
        host.session->service();
        client.session->service();
    }

    Wire wire;
    Machine host;
    Machine client;
};

// A client whose host is a session the test drives.
struct Scripted {
    explicit Scripted(const Adjust& adjust = {}, EngineOptions options = recorded_options(), std::size_t peers = 2)
        : client(1, wire.client_end, adjust, std::move(options), peers)
        , host(session_on(0, links(peers), client.engine->match().settings.logic_version, peers)) {}

    // The host's links: the client's wire, and for any other client one
    // that goes nowhere.
    std::vector<session::Link*> links(std::size_t peers) {
        std::vector<session::Link*> all{&wire.host_end};

        for (std::size_t peer = 2; peer < peers; ++peer) {
            all.push_back(&others.emplace_back());
        }

        return all;
    }

    // The host sends `commands` as one frame, and the client's session takes
    // them in.
    void send(const std::vector<sim::Command>& commands) {
        std::deque<protocol::commands::Command> queue;

        for (const sim::Command& command : commands) {
            queue.push_back(wire_command(command));
        }

        REQUIRE(host->flush(queue));
        host->drain_now();
        client.session->service();
    }

    // A data packet from the host the test makes: `body` compressed or as it
    // is, `skip` packets past the next the client expects from `slot`.
    void inject(std::span<const std::uint8_t> body, bool compress = true, std::uint32_t skip = 0,
                std::uint8_t slot = 0) {
        const session::PacketHeader header{
            .slot = slot, .type = session::PacketType::DATA, .value = client.session->expected_sequence(slot) + skip};
        const std::vector<std::uint8_t> bytes =
            compress ? protocol::lzss::compress(body) : std::vector<std::uint8_t>(body.begin(), body.end());
        wire.client_end.inbox.push_back(session::packet(header, bytes));
        client.session->service();
    }

    // What the session makes of the host's packets that are not commands:
    // an opcode the client does not take (111), a body that does not
    // decompress (110), and a packet past the one expected (116) whose
    // command `last` follows.
    void inject_session_commands(std::uint8_t last) {
        constexpr std::array<std::uint8_t, 1> UNKNOWN_OPCODE{200};
        inject(UNKNOWN_OPCODE);
        inject(undecompressable(), false);
        const std::array<std::uint8_t, 1> after{last};
        inject(after, true, 1);
    }

    // A body the LZSS decoder refuses.
    static std::vector<std::uint8_t> undecompressable() {
        std::array<std::uint8_t, protocol::lzss::MAX_DECODED_SIZE> out{};

        for (std::uint32_t first = 0; first < 256; ++first) {
            std::vector<std::uint8_t> body{static_cast<std::uint8_t>(first), 0xFF, 0xFF};
            if (!protocol::lzss::decompress(body, out)) {
                return body;
            }
        }

        FAIL("no body fails to decompress");
        return {};
    }

    // The host's start checksum, as the client's own.
    void agree() { send({{.id = sim::MessageId::START_CHECKSUM, .payload = {checksum()}, .size = 4}}); }

    [[nodiscard]] std::int32_t checksum() const {
        return static_cast<std::int32_t>(sim::match_checksum(client.engine->match()));
    }

    // The client's frames until the host's team is in play.
    void until_host_turn() {
        agree();

        for (int frame = 0; frame < 5000 && client.engine->match().transient.active_teams.remote == 0; ++frame) {
            client.frame();
        }

        REQUIRE(client.engine->match().transient.active_teams.remote > 0);
        REQUIRE(client.engine->match().transient.active_teams.last_player == 0);
    }

    Wire wire;
    std::deque<WireEnd> others;
    Machine client;
    std::unique_ptr<session::Session> host;
};

sim::Manager& manager_of(Engine& engine) {
    auto* const root = engine.match().objects.find(engine.match().objects.root());
    REQUIRE(root != nullptr);
    return std::get<sim::Manager>(root->kind);
}

bool noted(const Engine& engine, std::string_view part) {
    return std::ranges::find(engine.unported(), part) != engine.unported().end();
}

std::optional<sim::Command> recorded(std::span<const sim::Command> commands, sim::MessageId id) {
    const auto found = std::ranges::find_if(commands, [id](const sim::Command& command) { return command.id == id; });
    if (found == commands.end()) {
        return std::nullopt;
    }

    return *found;
}

// A chat line as wh-controls sends it: the sender, its name's player, whom it is
// for, then the text.
sim::Command chat_line(std::int32_t sender, std::int32_t target) {
    constexpr std::size_t WORDS = 296 / 4;
    std::vector<std::int32_t> payload(WORDS, 0);
    payload[0] = sender;
    payload[1] = sender;
    payload[2] = target;
    payload[3] = 0x6968;  // "hi"
    return sim::Command{.id = sim::MessageId::CHAT, .payload = std::move(payload), .size = 296};
}

sim::Command frame_end() { return sim::Command{.id = sim::MessageId::FRAME}; }

}  // namespace

TEST_CASE("a match on the heap copies as a value", "[network]") {
    HeapMatch empty;
    CHECK_FALSE(static_cast<bool>(empty));

    HeapMatch one;
    one = std::make_unique<sim::MatchState>();
    REQUIRE(static_cast<bool>(one));
    (*one).settings.turn_seconds = 7;

    HeapMatch copy(one);
    REQUIRE(static_cast<bool>(copy));
    CHECK(&*copy != &*one);
    CHECK((*copy).settings.turn_seconds == 7);
    (*copy).settings.turn_seconds = 3;
    CHECK((*one).settings.turn_seconds == 7);

    HeapMatch assigned;
    assigned = one;
    REQUIRE(static_cast<bool>(assigned));
    CHECK(&*assigned != &*one);
    CHECK((*assigned).settings.turn_seconds == 7);
    assigned = copy;
    CHECK((*assigned).settings.turn_seconds == 3);
    const auto self = [](HeapMatch& match) -> HeapMatch& { return match; };
    assigned = self(assigned);
    CHECK((*assigned).settings.turn_seconds == 3);

    HeapMatch emptied;
    emptied = one;
    REQUIRE(static_cast<bool>(emptied));
    emptied = empty;
    CHECK_FALSE(static_cast<bool>(emptied));
    emptied = copy;
    REQUIRE(static_cast<bool>(emptied));
    CHECK((*emptied).settings.turn_seconds == 3);
}

TEST_CASE("two machines over a session play the same match, each its own player's turns", "[network]") {
    Pair pair;

    for (int frame = 0; frame < 8000; ++frame) {
        pair.frame();
    }

    INFO("host frames " << pair.host.frames() << ", client frames " << pair.client.frames());
    CHECK(pair.host.frames() > 4000u);
    std::size_t compared = 0;

    for (const auto& [frame, checksum] : pair.host.checksums) {
        if (const auto other = pair.client.checksums.find(frame); other != pair.client.checksums.end()) {
            CHECK(other->second == checksum);
            ++compared;
        }
    }

    CHECK(compared > 30);
    // Each played the other's turn from its steps.
    CHECK(pair.host.remote_steps > 0);
    CHECK(pair.client.remote_steps > 0);
    CHECK(pair.host.engine->unported().empty());
    CHECK(pair.client.engine->unported().empty());
    // The start's checksum went out once and is recorded first.
    const std::vector<sim::Command> host_recorded = pair.host.engine->take_recorded();
    REQUIRE_FALSE(host_recorded.empty());
    CHECK(host_recorded.front().id == sim::MessageId::START_CHECKSUM);
    CHECK_FALSE(pair.host.waits().start_unsent);
}

TEST_CASE("the frames wait for every peer's start checksum", "[network]") {
    Pair pair;
    // The host's first frame sends its checksum and waits for the client's.
    CHECK(pair.host.frame().outcome == FrameOutcome::HELD);
    CHECK(pair.host.waits().peers[0].start == StartCheck::AGREED);
    CHECK(pair.host.waits().peers[1].start == StartCheck::WAITING);
    CHECK(pair.host.waits().peers[1].start_countdown == 50 * 150 - 1);
    CHECK(pair.client.frame().outcome == FrameOutcome::HELD);
    pair.host.session->service();
    pair.client.session->service();
    CHECK(pair.host.frame().outcome == FrameOutcome::STEPPED);
    CHECK(pair.client.frame().outcome == FrameOutcome::STEPPED);
    CHECK(pair.host.waits().peers[1].start == StartCheck::AGREED);
    CHECK(pair.host.frames() == 1u);
}

TEST_CASE("a peer whose start checksum differs is refused and leaves", "[network]") {
    Scripted scripted;
    const std::int32_t other = scripted.checksum() + 1;
    scripted.send({{.id = sim::MessageId::START_CHECKSUM, .payload = {other}, .size = 4}});
    CHECK(scripted.client.frame().outcome == FrameOutcome::STEPPED);
    CHECK(scripted.client.waits().peers[0].start == StartCheck::REFUSED);
    CHECK_FALSE(scripted.client.session->playing(0));
    const sim::Command refused =
        recorded(scripted.client.engine->take_recorded(), sim::MessageId::CHECKSUM_DISAGREED).value();
    CHECK(refused.payload == std::vector<std::int32_t>{other, 0});
    // A second checksum is not looked at.
    scripted.send({{.id = sim::MessageId::START_CHECKSUM, .payload = {scripted.checksum()}, .size = 4}});
    scripted.client.frame();
    CHECK(scripted.client.waits().peers[0].start == StartCheck::REFUSED);
}

TEST_CASE("a peer's control commands at its queue's front are taken before anything waits", "[network]") {
    Scripted scripted;
    const std::vector<sim::Command> control{
        {.id = sim::MessageId::LOADING_PERCENT, .payload = {123}, .size = 4},
        {.id = sim::MessageId::TEAM_CONTROL, .payload = {0}, .size = 4},
        {.id = sim::MessageId::BLOB, .payload = {0, 4, 0x01020304}, .size = 12},
        chat_line(0, -1),
        {.id = sim::MessageId::TEAM_STATUS, .payload = {0, 1}, .size = 8},
    };
    scripted.send(control);
    // A 6 after the session's 116: still a control command.
    scripted.inject_session_commands(6);
    CHECK(scripted.client.frame().outcome == FrameOutcome::HELD);
    const PeerWait& host = scripted.client.waits().peers[0];
    CHECK(host.loading_percent == 123);
    CHECK(host.start_countdown == 50 * 150 - 1);
    const sim::PlayerPresence& presence = scripted.client.engine->match().transient.presence;
    CHECK(presence.leave_noted[0] == 1);
    // 13's code 1: reason 6.
    CHECK(presence.left_reason[0] == sim::LeaveReason::OUT_OF_STEP);
    CHECK(scripted.client.engine->take_heard_lines().size() == 1);
    const std::vector<sim::Command> kept = scripted.client.engine->take_recorded();

    for (const sim::MessageId id :
         {sim::MessageId::TEAM_CONTROL, sim::MessageId::BLOB, sim::MessageId::CHAT, sim::MessageId::TEAM_STATUS,
          sim::MessageId::BAD_COMMANDS, sim::MessageId::BAD_PACKET, sim::MessageId::PACKETS_SKIPPED}) {
        CHECK(recorded(kept, id).has_value());
    }

    // Command 10, and another checksum, after the start checksum change
    // nothing.
    scripted.agree();
    scripted.send({{.id = sim::MessageId::LOADING_PERCENT, .payload = {99}, .size = 4},
                   {.id = sim::MessageId::START_CHECKSUM, .payload = {7}, .size = 4}});
    scripted.client.frame();
    CHECK(scripted.client.waits().peers[0].loading_percent == 123);
    CHECK(scripted.client.waits().peers[0].start == StartCheck::AGREED);
}

TEST_CASE("a peer that never sends its start checksum is given up, and the frames go on", "[network]") {
    Wire wire;
    Machine host(0, wire.host_end, [](sim::MatchState& state) { state.settings.start_wait_seconds = 1; });

    for (int frame = 0; frame < 50; ++frame) {
        CHECK(host.frame().outcome == FrameOutcome::HELD);
    }

    CHECK(host.waits().peers[1].start_countdown == 0);
    CHECK(host.session->playing(1));
    host.frame();
    CHECK_FALSE(host.session->playing(1));

    // Once the peer is gone its checksum is refused.
    for (int frame = 0; frame < 1000 && host.waits().peers[1].start == StartCheck::WAITING; ++frame) {
        host.frame();
        host.session->service();
    }

    CHECK(host.waits().peers[1].start == StartCheck::REFUSED);
    CHECK(host.frame().outcome == FrameOutcome::STEPPED);
}

TEST_CASE("a client gives up only the host's start checksum", "[network]") {
    Wire wire;
    Machine client(1, wire.client_end, [](sim::MatchState& state) { state.settings.start_wait_seconds = 1; });

    for (int frame = 0; frame < 51; ++frame) {
        client.frame();
    }

    CHECK_FALSE(client.session->playing(0));
}

TEST_CASE("a peer still connecting holds the frames until its countdown runs out", "[network]") {
    Wire wire;
    wire.host_end.state = 2;
    Machine host(0, wire.host_end, [](sim::MatchState& state) { state.settings.start_wait_seconds = 1; });

    for (int frame = 0; frame < 50; ++frame) {
        CHECK(host.frame().outcome == FrameOutcome::HELD);
    }

    CHECK(host.waits().peers[1].start_countdown == 0);
    CHECK(host.session->playing(1));
    host.frame();
    CHECK_FALSE(host.session->playing(1));
}

TEST_CASE("a peer's long backlog holds the frames, then the peer is let go", "[network]") {
    Scripted scripted([](sim::MatchState& state) { state.settings.lag_wait_seconds = 1; });
    scripted.agree();
    // 73 percent of the link's 4096 bytes.
    scripted.wire.client_end.backlog = 3000;

    for (int frame = 0; frame < 49; ++frame) {
        CHECK(scripted.client.frame().outcome == FrameOutcome::HELD);
        CHECK(scripted.client.waits().peers[0].lagging);
    }

    CHECK(scripted.client.waits().peers[0].backlog_countdown == 1);
    CHECK(scripted.client.session->playing(0));
    // The 50th: the countdown has run out, and the frame goes on.
    CHECK(scripted.client.frame().outcome == FrameOutcome::STEPPED);
    CHECK_FALSE(scripted.client.session->playing(0));
    CHECK_FALSE(scripted.client.waits().peers[0].lagging);
}

TEST_CASE("a backlog of more than 40 percent lags without holding the frames", "[network]") {
    Scripted scripted;
    scripted.agree();
    scripted.wire.client_end.backlog = 2000;
    CHECK(scripted.client.frame().outcome == FrameOutcome::STEPPED);
    CHECK(scripted.client.waits().peers[0].lagging);
    CHECK(scripted.client.waits().peers[0].backlog_countdown == 50 * 150 - 1);
}

TEST_CASE("during the host's turn a client steps on the host's steps alone, and holds without one", "[network]") {
    Scripted scripted([](sim::MatchState& state) { state.settings.lag_wait_seconds = 1; });
    scripted.until_host_turn();
    const std::uint32_t at = scripted.client.frames();
    CHECK(scripted.client.frame().outcome == FrameOutcome::HELD);
    CHECK(scripted.client.waits().held_frames == 1);
    CHECK(scripted.client.waits().peers[0].lagging);
    CHECK(scripted.client.frames() == at);

    // The host's step: its control commands are taken as they come, the
    // rest is the step, up to its frame.
    scripted.send({
        {.id = sim::TimingReport::ID, .payload = {0x02020202, 30}, .size = 8},
        {.id = sim::MessageId::START_CHECKSUM, .payload = {1}, .size = 4},
        {.id = sim::MessageId::LOADING_PERCENT, .payload = {2}, .size = 4},
        {.id = sim::MessageId::TEAM_STATUS, .payload = {0, 5}, .size = 8},
        chat_line(0, 1),
        {.id = sim::MessageId::BLOB, .payload = {0, 4, 0}, .size = 12},
        frame_end(),
        frame_end(),
    });
    CHECK(scripted.client.frame().outcome == FrameOutcome::STEPPED);
    CHECK(scripted.client.frames() == at + 1);
    CHECK(scripted.client.waits().held_frames == 0);
    CHECK_FALSE(scripted.client.waits().peers[0].lagging);
    REQUIRE_FALSE(scripted.client.steps.empty());
    const std::vector<sim::Command> host_step{{.id = sim::TimingReport::ID, .payload = {0x02020202, 30}, .size = 8},
                                              frame_end()};
    CHECK(scripted.client.steps.back() == host_step);
    CHECK(scripted.client.engine->take_heard_lines().size() == 1);
    // No team of the client's in play: its line goes out at once.
    scripted.client.engine->chat(std::vector<sim::Command>{chat_line(1, -1)});
    // The second frame waited in the queue for the next.
    CHECK(scripted.client.frame().outcome == FrameOutcome::STEPPED);
    CHECK(scripted.client.frames() == at + 2);
    CHECK(scripted.client.session->outbound().empty());

    // A host that keeps its steps is given up once its wait runs out.
    for (int frame = 0; frame < 49; ++frame) {
        CHECK(scripted.client.frame().outcome == FrameOutcome::HELD);
    }

    CHECK(scripted.client.session->playing(0));
    scripted.client.frame();
    CHECK_FALSE(scripted.client.session->playing(0));
    CHECK_FALSE(scripted.client.waits().peers[0].lagging);
}

TEST_CASE("a team in play whose player no longer plays quits on every machine", "[network]") {
    Scripted scripted;
    scripted.until_host_turn();
    // Behind the host's first command, its 6, the session's own 111, 110 and
    // 116, and its 109 as the host's connection closes.
    scripted.send({{.id = sim::TimingReport::ID, .payload = {0x02020202, 30}, .size = 8},
                   {.id = sim::MessageId::TEAM_CONTROL, .payload = {0}, .size = 4}});
    scripted.inject_session_commands(2);
    scripted.wire.client_end.state = 0;
    scripted.client.session->service();
    REQUIRE_FALSE(scripted.client.session->playing(0));
    static_cast<void>(scripted.client.engine->take_recorded());
    CHECK(scripted.client.frame().outcome == FrameOutcome::STEPPED);
    CHECK(scripted.client.engine->match().transient.presence.leave_noted[0] == 1);
    const std::vector<sim::Command> kept = scripted.client.engine->take_recorded();

    for (const sim::MessageId id : {sim::MessageId::TEAM_CONTROL, sim::MessageId::BAD_COMMANDS,
                                    sim::MessageId::BAD_PACKET, sim::MessageId::PACKETS_SKIPPED}) {
        CHECK(recorded(kept, id).has_value());
    }

    // With its step taken and its player gone, the team quits; the 109 at the
    // queue's front is taken first.
    const std::size_t before = scripted.client.steps.size();
    CHECK(scripted.client.frame().outcome == FrameOutcome::STEPPED);
    CHECK(scripted.client.engine->match().transient.presence.left_reason[0] == sim::LeaveReason::REASON_2);
    CHECK(recorded(scripted.client.engine->take_recorded(), sim::MessageId::PLAYER_LEFT).has_value());
    REQUIRE(scripted.client.steps.size() > before);
    const std::vector<sim::Command> quit{{.id = sim::MessageId::SURRENDER, .payload = {1}, .size = 4}, frame_end()};
    CHECK(scripted.client.steps[before] == quit);
    CHECK(scripted.client.engine->match().data.teams.teams[0].active_worm == 0u);
}

TEST_CASE("a team that stays in play after its quit is noted", "[network]") {
    Scripted scripted;
    scripted.until_host_turn();
    scripted.wire.client_end.state = 0;
    scripted.client.session->service();
    sim::MatchState& match = scripted.client.engine->match();
    SECTION("a sixth team, not in the match, its worm marked in play") {
        match.transient.active_teams.last_team = 6;
        match.data.teams.teams[5].active_worm = 1;
        CHECK(scripted.client.engine->frame().steps == 1000);
        CHECK(noted(*scripted.client.engine, "a quit team whose worm stays in play"));
    }

    SECTION("no team, or one past the six: one step") {
        match.transient.active_teams.last_team = GENERATE(0, 7);
        CHECK(scripted.client.engine->frame().steps == 1);
    }
}

TEST_CASE("the host's leaving behind its first command is taken within its step", "[network]") {
    Scripted scripted;
    scripted.until_host_turn();
    scripted.send({{.id = sim::TimingReport::ID, .payload = {0x02020202, 30}, .size = 8}});
    scripted.wire.client_end.state = 0;
    scripted.client.session->service();
    static_cast<void>(scripted.client.engine->take_recorded());
    // The step has no frame of the host's: the engine takes its own.
    const std::uint32_t at = scripted.client.frames();
    CHECK(scripted.client.frame().outcome == FrameOutcome::STEPPED);
    CHECK(scripted.client.frames() == at + 1);
    CHECK(scripted.client.engine->match().transient.presence.left_reason[0] == sim::LeaveReason::REASON_2);
    CHECK(recorded(scripted.client.engine->take_recorded(), sim::MessageId::PLAYER_LEFT).has_value());
}

TEST_CASE("a team in play of a player outside the session is noted, and holds", "[network]") {
    Scripted scripted;
    scripted.until_host_turn();
    scripted.client.engine->match().transient.active_teams.last_player = 5;
    CHECK(scripted.client.frame().outcome == FrameOutcome::HELD);
    CHECK(noted(*scripted.client.engine, "a team in play of a player outside the session"));
}

TEST_CASE("the host's timing report of a player's quit becomes command 119", "[network]") {
    Scripted scripted([](sim::MatchState& state) { state.setup.participant_builds_57_to_72[1] = 1; });
    scripted.until_host_turn();
    scripted.send({{.id = sim::TimingReport::ID, .payload = {0x00002745, 32}, .size = 8}, frame_end()});
    scripted.client.frame();
    REQUIRE_FALSE(scripted.client.steps.empty());
    const std::vector<sim::Command>& step = scripted.client.steps.back();
    REQUIRE_FALSE(step.empty());
    CHECK(step.front() == sim::Command{.id = sim::MessageId::PLAYER_QUITS, .payload = {0, 0x2745}, .size = 8});
}

TEST_CASE("the host's sync checksum must be the client's own", "[network]") {
    Scripted scripted;
    scripted.until_host_turn();
    Engine& client = *scripted.client.engine;
    // The client takes a sync point: its checksum waits for the host's.
    client.match().transient.sync.ready = 1;
    scripted.send({frame_end()});
    scripted.client.frame();
    REQUIRE(client.sync_pending());
    static_cast<void>(client.take_recorded());

    SECTION("the same: the step goes on") {
        scripted.send({{.id = sim::TimingReport::ID, .payload = {0x02020202, 30}, .size = 8},
                       {.id = sim::MessageId::SYNC_CHECKSUM,
                        .payload = {static_cast<std::int32_t>(client.match().data.frame.frame),
                                    static_cast<std::int32_t>(client.sync_checksum())},
                        .size = 8},
                       frame_end()});
        const std::uint32_t at = scripted.client.frames();
        scripted.client.frame();
        CHECK(scripted.client.frames() == at + 1);
        CHECK_FALSE(client.sync_pending());
        CHECK(scripted.client.session->playing(0));
        // This machine's own is recorded.
        CHECK(recorded(client.take_recorded(), sim::MessageId::SYNC_CHECKSUM).has_value());
    }

    SECTION("another: reported, the host dropped, the step cut") {
        const std::int32_t frame = static_cast<std::int32_t>(client.match().data.frame.frame);
        const std::uint32_t own = client.sync_checksum();
        scripted.send({{.id = sim::MessageId::SYNC_CHECKSUM, .payload = {frame, 77}, .size = 8},
                       {.id = sim::TimingReport::ID, .payload = {0x02020202, 30}, .size = 8},
                       frame_end()});
        const std::uint32_t at = scripted.client.frames();
        scripted.client.frame();
        CHECK(scripted.client.frames() == at);
        CHECK_FALSE(client.sync_pending());
        CHECK_FALSE(scripted.client.session->playing(0));
        const sim::Command report = recorded(client.take_recorded(), sim::MessageId::BLOB).value();
        // {this machine's player, 18 bytes: 2, the player, the host's frame
        // and checksum, then this machine's}.
        CHECK(report.payload.at(0) == 1);
        CHECK(report.payload.at(1) == 18);
        CHECK((report.payload.at(2) & 0xFFFF) == 0x0002);
        CHECK(static_cast<std::uint32_t>(report.payload.at(5)) >> 16 == (own & 0xFFFF));
        // The rest of the step is dropped: the host's team quits next.
        const std::size_t before = scripted.client.steps.size();
        scripted.client.frame();
        REQUIRE(scripted.client.steps.size() > before);
        CHECK(scripted.client.steps[before].front().id == sim::MessageId::SURRENDER);
    }

    SECTION("another frame: reported") {
        const std::int32_t frame = static_cast<std::int32_t>(client.match().data.frame.frame);
        scripted.send({{.id = sim::MessageId::SYNC_CHECKSUM,
                        .payload = {frame + 1, static_cast<std::int32_t>(client.sync_checksum())},
                        .size = 8},
                       frame_end()});
        scripted.client.frame();
        CHECK_FALSE(scripted.client.session->playing(0));
        CHECK(recorded(client.take_recorded(), sim::MessageId::BLOB).has_value());
    }

    SECTION("one with none pending: reported with the frame counter") {
        scripted.send({{.id = sim::MessageId::SYNC_CHECKSUM,
                        .payload = {static_cast<std::int32_t>(client.match().data.frame.frame),
                                    static_cast<std::int32_t>(client.sync_checksum())},
                        .size = 8},
                       frame_end()});
        scripted.client.frame();
        REQUIRE_FALSE(client.sync_pending());
        static_cast<void>(client.take_recorded());
        client.match().settings.logic_version = 120;
        scripted.send({{.id = sim::MessageId::SYNC_CHECKSUM, .payload = {1, 2}, .size = 8}, frame_end()});
        scripted.client.frame();
        const sim::Command report = recorded(client.take_recorded(), sim::MessageId::BLOB).value();
        CHECK(report.payload.at(1) == 14);
        CHECK((report.payload.at(2) & 0xFF) == 3);
        CHECK(noted(client, "a sync report sent as a chat line, below logic version 121"));
    }
}

TEST_CASE("at the round's end each machine waits for the others to reach theirs", "[network]") {
    Pair pair;

    // Until the host's team is in play.
    for (int frame = 0; frame < 1000 && pair.host.engine->match().transient.active_teams.local == 0; ++frame) {
        pair.frame();
    }

    REQUIRE(pair.host.engine->match().transient.active_teams.local > 0);

    manager_of(*pair.host.engine).turn.round_over = 1;
    manager_of(*pair.client.engine).turn.round_over = 1;
    static_cast<void>(pair.host.engine->take_recorded());
    pair.host.frame();
    CHECK(pair.host.engine->phase() == EnginePhase::WAITING);
    CHECK(pair.host.engine->results().end_state == sim::EndState::ROUND_OVER);
    CHECK(pair.host.engine->match().transient.presence.leave_noted[0] == 1);
    CHECK(pair.host.waits().peers[1].backlog_countdown == 1000);
    const sim::Command told = recorded(pair.host.engine->take_recorded(), sim::MessageId::TEAM_CONTROL).value();
    CHECK(told.payload == std::vector<std::int32_t>{0});
    // Its frames go on while it waits.
    CHECK(pair.host.frame().outcome == FrameOutcome::STEPPED);
    CHECK(pair.host.engine->phase() == EnginePhase::WAITING);
    CHECK(pair.host.waits().round_end_countdown == 498);

    pair.client.frame();
    CHECK(pair.client.engine->phase() == EnginePhase::WAITING);
    pair.host.session->service();
    pair.client.session->service();
    // The client fades once the host's 6 is in; the host, whose team is in
    // play, keeps sending its steps, and waits out its countdown.
    std::int32_t client_left_at = -1;

    for (int frame = 0; frame < 600 && pair.host.engine->phase() == EnginePhase::WAITING; ++frame) {
        pair.frame();

        if (client_left_at < 0 && pair.client.engine->phase() != EnginePhase::WAITING) {
            client_left_at = pair.client.waits().round_end_countdown;
        }
    }

    CHECK(client_left_at > 0);
    CHECK(pair.host.engine->phase() == EnginePhase::FADING);
    CHECK(pair.host.engine->match().transient.presence.leave_noted[1] == 1);
    CHECK(pair.host.waits().round_end_countdown == 0);
    // The fade then runs as offline.
    int frames = 0;
    while (pair.host.frame().outcome != FrameOutcome::ENDED && frames < 100) {
        ++frames;
    }

    CHECK(pair.host.engine->phase() == EnginePhase::STOPPED);
    CHECK(pair.host.frame().outcome == FrameOutcome::ENDED);
}

TEST_CASE("the round's end waits 500 frames at most for a peer", "[network]") {
    Scripted scripted;
    scripted.agree();
    scripted.client.frame();
    manager_of(*scripted.client.engine).turn.round_over = 1;
    int waiting = 0;
    while (waiting < 1000) {
        scripted.client.frame();

        if (scripted.client.engine->phase() != EnginePhase::WAITING) {
            break;
        }

        ++waiting;
    }

    CHECK(waiting == 499);
    CHECK(scripted.client.engine->phase() == EnginePhase::FADING);
}

TEST_CASE("the round's end waits for no peer that has gone", "[network]") {
    Scripted scripted;
    scripted.agree();
    scripted.client.frame();
    scripted.wire.client_end.state = 0;

    for (int frame = 0; frame < 1000 && scripted.client.session->present(0); ++frame) {
        scripted.client.session->service();
    }

    REQUIRE_FALSE(scripted.client.session->present(0));
    manager_of(*scripted.client.engine).turn.round_over = 1;
    scripted.client.frame();
    CHECK(scripted.client.engine->phase() == EnginePhase::FADING);
}

TEST_CASE("the round's end waits while the session still holds what it sends", "[network]") {
    Scripted scripted;
    scripted.agree();
    scripted.client.frame();
    // The host has reached its end; a backlog to it holds the end.
    scripted.send({{.id = sim::MessageId::TEAM_CONTROL, .payload = {0}, .size = 4}});
    scripted.wire.client_end.backlog = 100;
    manager_of(*scripted.client.engine).turn.round_over = 1;
    scripted.client.frame();
    scripted.client.frame();
    CHECK(scripted.client.engine->phase() == EnginePhase::WAITING);
    scripted.wire.client_end.backlog = 0;
    scripted.client.frame();
    CHECK(scripted.client.engine->phase() == EnginePhase::FADING);
}

TEST_CASE("over a network the chat line's lines go out with the next frame", "[network]") {
    Pair pair;

    for (int frame = 0; frame < 3; ++frame) {
        pair.frame();
    }

    static_cast<void>(pair.host.engine->take_recorded());
    static_cast<void>(pair.client.engine->take_recorded());
    const std::vector<sim::Command> lines{chat_line(0, -1), {.id = sim::MessageId::FRAME}, chat_line(0, -1)};
    pair.host.engine->chat(lines);
    // Not recorded, nor shown, until the frame takes it.
    CHECK(pair.host.engine->take_recorded().empty());
    CHECK(pair.host.engine->take_heard_lines().empty());
    pair.frame();
    CHECK(recorded(pair.host.engine->take_recorded(), sim::MessageId::CHAT).has_value());
    // Sent, the host's own line is shown on its own screen too.
    CHECK(pair.host.engine->take_heard_lines() == std::vector<sim::Command>{lines.front()});
    std::vector<sim::Command> heard;
    for (int frame = 0; frame < 200 && heard.empty(); ++frame) {
        pair.frame();
        heard = pair.client.engine->take_heard_lines();
    }

    // As the wire carries it: from the host, for everyone, its text.
    REQUIRE(heard.size() == 1);
    CHECK(heard[0].id == sim::MessageId::CHAT);
    CHECK(heard[0].payload.at(0) == 0);
    CHECK(heard[0].payload.at(2) == -1);
    CHECK(heard[0].payload.at(3) == 0x6968);
    CHECK(recorded(pair.client.engine->take_recorded(), sim::MessageId::CHAT).has_value());

    // While the round's end waits for the peers the lines wait too.
    manager_of(*pair.host.engine).turn.round_over = 1;
    pair.host.frame();
    REQUIRE(pair.host.engine->phase() == EnginePhase::WAITING);
    static_cast<void>(pair.host.engine->take_recorded());
    pair.host.engine->chat(std::vector<sim::Command>{chat_line(0, -1)});
    pair.host.frame();
    CHECK_FALSE(recorded(pair.host.engine->take_recorded(), sim::MessageId::CHAT).has_value());
}

TEST_CASE("a chat line sent during this machine's turn goes out with the frame's commands", "[network]") {
    Pair pair;
    for (int frame = 0; frame < 2000 && pair.host.engine->match().transient.active_teams.local == 0; ++frame) {
        pair.frame();
    }

    REQUIRE(pair.host.engine->match().transient.active_teams.local > 0);
    const sim::Command line = chat_line(0, -1);
    pair.host.engine->chat(std::vector<sim::Command>{line});
    pair.frame();
    CHECK(pair.host.engine->take_heard_lines() == std::vector<sim::Command>{line});
    std::vector<sim::Command> heard;
    for (int frame = 0; frame < 200 && heard.empty(); ++frame) {
        pair.frame();
        heard = pair.client.engine->take_heard_lines();
    }

    CHECK(heard.size() == 1);
}

TEST_CASE("over a network the socket errors and the module report go out as reports", "[network]") {
    EngineOptions options = recorded_options();
    options.module_report = {6, 1, 2};
    Scripted scripted({}, std::move(options));
    scripted.agree();
    scripted.wire.client_end.send_error = 10054;
    // The start checksum's send fails: reported with the next frame, which
    // sends it.
    scripted.client.frame();
    scripted.client.frame();
    const std::vector<sim::Command> kept = scripted.client.engine->take_recorded();
    std::vector<sim::Command> reports;
    std::ranges::copy_if(kept, std::back_inserter(reports),
                         [](const sim::Command& command) { return command.id == sim::MessageId::BLOB; });
    REQUIRE(reports.size() >= 2);
    // The module report, then the socket's: {1, the slot, the frame, 54, the
    // call (a client's send, 4)}.
    CHECK(reports[0].payload.at(1) == 3);
    CHECK(reports[1].payload.at(1) == 12);
    CHECK((reports[1].payload.at(2) & 0xFF) == 1);
    CHECK(static_cast<std::uint32_t>(reports[1].payload.at(4)) >> 8 == ((4u << 16) | 54u));
}

TEST_CASE("a frame the outbound queue has no room for is noted", "[network]") {
    Pair pair;
    for (int frame = 0; frame < 4000 && pair.host.engine->match().transient.active_teams.local == 0; ++frame) {
        pair.frame();
    }

    REQUIRE(pair.host.engine->match().transient.active_teams.local > 0);

    // The host's turn with no service: its frames fill the outbound queue.
    for (int frame = 0; frame < 1000; ++frame) {
        pair.host.frame();
    }

    CHECK(noted(*pair.host.engine, "a network frame the outbound queue has no room for"));
}

TEST_CASE("a network match's menu does not draw the round", "[network]") {
    Pair pair;
    pair.frame();
    CHECK_FALSE(pair.host.engine->draw_round());
    CHECK(noted(*pair.host.engine, "a network match's draw"));
}

TEST_CASE("a player's quit over a network tells its peers, then ends once it has gone", "[network]") {
    Pair pair;

    for (int frame = 0; frame < 5; ++frame) {
        pair.frame();
    }

    static_cast<void>(pair.client.engine->take_recorded());
    REQUIRE(pair.client.engine->open_menu());
    pair.client.engine->confirm_menu();
    REQUIRE(pair.client.engine->quit_round());
    CHECK(pair.client.engine->menu() == EngineMenu::CLOSED);
    CHECK(pair.client.engine->phase() == EnginePhase::LEAVING);
    CHECK(pair.client.engine->results().end_state == sim::EndState::QUIT);
    CHECK(pair.client.waits().peers[0].backlog_countdown == 1000);
    CHECK(pair.client.waits().peers[0].step_countdown == 1000);
    // The menu is shut to a round that is ending.
    CHECK_FALSE(pair.client.engine->open_menu());

    // What it sent has gone: the frame takes no step, and the screen fades.
    const std::uint32_t frames = pair.client.frames();
    CHECK(pair.client.frame().outcome == FrameOutcome::HELD);
    CHECK(pair.client.frames() == frames);
    CHECK(pair.client.engine->phase() == EnginePhase::FADING);
    CHECK(pair.client.waits().round_end_countdown == 499);
    int fading = 0;
    while (pair.client.frame().outcome != FrameOutcome::ENDED && fading < 100) {
        ++fading;
    }

    CHECK(pair.client.engine->phase() == EnginePhase::STOPPED);
    CHECK(pair.client.engine->results().end_state == sim::EndState::QUIT);
    // The report is not recorded on the machine that quits.
    CHECK_FALSE(recorded(pair.client.engine->take_recorded(), sim::MessageId::TEAM_STATUS).has_value());

    // The host takes the report as the client's player's leaving, and
    // records it.
    pair.client.session->service();
    pair.host.session->service();
    static_cast<void>(pair.host.engine->take_recorded());
    pair.host.frame();
    CHECK(pair.host.engine->match().transient.presence.left_reason[1] == sim::LeaveReason::OUT_OF_STEP);
    const sim::Command report = recorded(pair.host.engine->take_recorded(), sim::MessageId::TEAM_STATUS).value();
    CHECK(report.payload == std::vector<std::int32_t>{1, 1});
}

TEST_CASE("a quit over a network waits while the session still holds what it sends", "[network]") {
    Scripted scripted;
    scripted.agree();
    scripted.client.frame();
    scripted.wire.client_end.backlog = 100;
    REQUIRE(scripted.client.engine->quit_round());
    scripted.client.frame();
    scripted.client.frame();
    CHECK(scripted.client.engine->phase() == EnginePhase::LEAVING);
    scripted.wire.client_end.backlog = 0;
    scripted.client.frame();
    CHECK(scripted.client.engine->phase() == EnginePhase::FADING);
}

TEST_CASE("a quit over a network waits 500 frames at most for what it sends", "[network]") {
    Scripted scripted;
    scripted.agree();
    scripted.client.frame();
    scripted.wire.client_end.backlog = 100;
    REQUIRE(scripted.client.engine->quit_round());
    int leaving = 0;
    while (leaving < 1000) {
        scripted.client.frame();

        if (scripted.client.engine->phase() != EnginePhase::LEAVING) {
            break;
        }

        ++leaving;
    }

    CHECK(leaving == 499);
    CHECK(scripted.client.engine->phase() == EnginePhase::FADING);
}

TEST_CASE("a match over a network that does not record keeps nothing", "[network]") {
    EngineOptions options;
    options.module_report = {6, 1, 2};
    Scripted scripted({}, std::move(options));
    scripted.send({{.id = sim::MessageId::START_CHECKSUM, .payload = {scripted.checksum() + 1}, .size = 4}});
    scripted.client.frame();
    CHECK(scripted.client.waits().peers[0].start == StartCheck::REFUSED);
    CHECK(scripted.client.engine->take_recorded().empty());
}

TEST_CASE("with three machines a client waits on the host alone", "[network]") {
    // Team 1 is the third machine's player's, team 2 the host's.
    Scripted scripted(
        [](sim::MatchState& state) {
            state.settings.lag_wait_seconds = 1;
            state.settings.start_wait_seconds = 1;
            state.settings.roster[0].player = 2;
            state.data.teams.teams[0].player = 2;
            state.settings.roster[1].player = 0;
            state.data.teams.teams[1].player = 0;
        },
        recorded_options(), 3);
    scripted.agree();

    // The third machine's checksum is not given up on.
    for (int frame = 0; frame < 60; ++frame) {
        CHECK(scripted.client.frame().outcome == FrameOutcome::HELD);
    }

    CHECK(scripted.client.session->playing(2));
    CHECK(scripted.client.waits().peers[2].start_countdown == 50);
    // Its checksum, relayed by the host.
    std::deque<protocol::commands::Command> start{
        wire_command({.id = sim::MessageId::START_CHECKSUM, .payload = {scripted.checksum()}, .size = 4})};
    const std::vector<std::uint8_t> body = session::serialize_frame(
        start, session::FRAME_CAPACITY, scripted.client.engine->match().settings.logic_version);
    scripted.inject(body, true, 0, 2);

    for (int frame = 0; frame < 5000 && scripted.client.engine->match().transient.active_teams.remote == 0; ++frame) {
        scripted.client.frame();
    }

    REQUIRE(scripted.client.engine->match().transient.active_teams.last_player == 2);

    // A client does not give up another client whose step is late.
    for (int frame = 0; frame < 60; ++frame) {
        CHECK(scripted.client.frame().outcome == FrameOutcome::HELD);
    }

    CHECK(scripted.client.session->playing(2));
    CHECK(scripted.client.waits().peers[2].lagging);
}

TEST_CASE("a network engine's frame takes the keys it is given, or none", "[network]") {
    Wire wire;
    sim::MatchState state = online_start(0);
    const std::int32_t version = state.settings.logic_version;
    auto host = session_on(0, {&wire.host_end}, version);
    Engine engine(std::move(state), 0, {}, NetworkSource{.session = host.get()});
    CHECK(engine.frame().outcome == FrameOutcome::HELD);
    NoInput keys;
    CHECK(engine.frame(keys) == 0);
    CHECK(std::get<NetworkSource>(engine.source()).input == &keys);
    CHECK(engine.replay_fade() == 0x10000);

    // A local player past the engine's peers has no start checksum to agree.
    sim::MatchState far = online_start(0);
    far.settings.local_player = 13;
    const Engine odd(std::move(far), 0, {}, NetworkSource{.session = host.get()});
    CHECK(odd.network_waits().peers[0].start == StartCheck::WAITING);
}

TEST_CASE("a network source with no session ends at once", "[network]") {
    Engine engine(online_start(0), 0, {}, NetworkSource{});
    const auto start_frame = engine.match().data.frame.frame;
    const EngineFrame done = engine.frame();
    CHECK(done.outcome == FrameOutcome::ENDED);
    CHECK(done.steps == 0);
    NoInput keys;
    CHECK(engine.frame(keys) == 0);
    CHECK(engine.match().data.frame.frame == start_frame);
}

// Under the realtime rule (network.hh's RealtimeLink): turn-change's two
// machines race, each machine's worm walking on its own keys.

// The engine holds its match once and the matches its steps taken ahead go
// back to on the heap: the tests keep engines on the stack, and MSVC's is
// 1 MB.
static_assert(sizeof(Engine) < 2 * sizeof(sim::MatchState));

namespace {

// Holds a walking key for each of this machine's teams the rule has in
// play, as wh-input's MatchInput writes one (the team its one word).
class Walker final : public LiveInput {
public:
    explicit Walker(sim::MessageId walk) : walk_(walk) {}

    // A click's probe each step besides, of no worm.
    bool probes_too = false;
    // The frames the key is held at; every frame when none.
    std::function<bool(std::uint32_t)> holds_at{};
    // Each step's keys in place of the walk, when set.
    std::function<std::vector<sim::Command>(const sim::MatchState&)> instead{};

    std::vector<sim::Command> produce(const sim::MatchState& match) override {
        if (instead) {
            return instead(match);
        }

        std::vector<sim::Command> commands;
        if (holds_at && !holds_at(match.data.frame.frame)) {
            return commands;
        }

        for (std::int32_t team = 1; team <= 2; ++team) {
            if (sim::realtime_plays(match, static_cast<std::uint32_t>(team)) &&
                match.data.teams.teams.at(static_cast<std::size_t>(team - 1)).player == match.settings.local_player) {
                commands.push_back(sim::Command{.id = walk_, .payload = {team}, .size = 4});
            }
        }

        return commands;
    }

    sim::LocalInput keys(const sim::MatchState& /*match*/) override { return {}; }

    std::vector<sim::PlacementProbe> probes() override {
        return probes_too ? std::vector<sim::PlacementProbe>{sim::PlacementProbe{}}
                          : std::vector<sim::PlacementProbe>{};
    }

private:
    sim::MessageId walk_;
};

// The race's rule on each machine, before the start's checksum.
void race(sim::MatchState& state) {
    sim::enable_realtime(state, sim::RealtimeRule{.mode = sim::RealtimeMode::ROLLBACK_RACE, .finish = {}});
}

using Tune = std::function<void(EngineOptions&)>;

// One machine of the race: its session, its engine, each frame's checksum
// and its steps.
class Racer {
public:
    Racer(std::int8_t local, session::Link& link, sim::MessageId walk, const Adjust& adjust, const Tune& tune)
        : keys(walk) {
        sim::MatchState state = online_start(local);
        race(state);

        if (adjust) {
            adjust(state);
        }

        session = session_on(static_cast<std::size_t>(local), {&link}, state.settings.logic_version);
        const std::uint32_t checksum = sim::match_checksum(state);
        engine = std::make_unique<Engine>(std::move(state), checksum, options_of(tune),
                                          NetworkSource{.session = session.get(), .input = &keys});
    }

    // A machine rejoining the race from the host's `point` (Engine::rejoin):
    // its start set up as at first, its session from the point's.
    Racer(std::int8_t local, session::Link& link, sim::MessageId walk, const Adjust& adjust, const Tune& tune,
          const RejoinPoint& point)
        : keys(walk) {
        sim::MatchState state = online_start(local);
        race(state);

        if (adjust) {
            adjust(state);
        }

        const std::int32_t version = state.settings.logic_version;
        auto setup = session::Setup::make({.peers = 2,
                                           .local = static_cast<std::size_t>(local),
                                           .logic_version = version,
                                           .peer_versions = std::vector<std::int32_t>(2, version),
                                           .rejoining = point.session},
                                          {&link});
        REQUIRE(setup.has_value());
        session = std::make_unique<session::Session>(std::move(setup).value());
        engine = Engine::rejoin(std::move(state), point, options_of(tune), *session, keys);
    }

    // Each step's checksum and commands kept, then `tune`.
    EngineOptions options_of(const Tune& tune) {
        EngineOptions options;
        options.clock = [this] { return now; };
        options.after_step = [this](const sim::MatchState& match, const TakenStep& taken) {
            checksums[match.data.frame.frame] = sim::match_checksum(match);
            steps.emplace_back(taken.commands.begin(), taken.commands.end());
        };

        if (tune) {
            tune(options);
        }

        return options;
    }

    EngineFrame frame() {
        ++now;
        return engine->frame();
    }

    [[nodiscard]] std::uint32_t frames() const { return engine->match().data.frame.frame; }

    // Team `team`'s worm in play.
    [[nodiscard]] const sim::Worm& worm_of(std::uint32_t team) const {
        const sim::MatchState& match = engine->match();
        const std::uint32_t slot = match.data.teams.teams.at(team - 1).active_worm;

        for (const auto& node : match.objects) {
            const auto* const worm = std::get_if<sim::Worm>(&node.kind);
            if (worm != nullptr && !node.removed && worm->block.team == team && worm->block.slot == slot) {
                return *worm;
            }
        }

        FAIL("team " << team << " has no worm in play");
        throw;
    }

    [[nodiscard]] std::int32_t x_of(std::uint32_t team) const { return worm_of(team).entity.block.x.whole(); }

    // The steps that held a command `id` of team `team`.
    [[nodiscard]] std::size_t steps_with(sim::MessageId id, std::int32_t team) const {
        return static_cast<std::size_t>(std::ranges::count_if(steps, [&](const std::vector<sim::Command>& step) {
            return std::ranges::any_of(step, [&](const sim::Command& command) {
                return command.id == id && !command.payload.empty() && command.payload.front() == team;
            });
        }));
    }

    std::uint64_t now = 5000;
    Walker keys;
    std::unique_ptr<session::Session> session;
    std::map<std::uint32_t, std::uint32_t> checksums;
    std::vector<std::vector<sim::Command>> steps;
    std::unique_ptr<Engine> engine;
};

// Two machines racing over one wire: the host's worm walks left, the
// client's right. The client's engine is tuned as the host's unless it has
// a tune of its own.
struct Race {
    explicit Race(const Adjust& adjust = {}, const Tune& tune = {}, const Tune& client_tune = {})
        : host(0, wire.host_end, sim::MessageId::WALK_LEFT, adjust, tune)
        , client(1, wire.client_end, sim::MessageId::WALK_RIGHT, adjust, client_tune ? client_tune : tune) {}

    void frame() {
        ++wire.host_end.clock;
        ++wire.client_end.clock;
        host.frame();
        client.frame();
        host.session->service();
        client.session->service();
    }

    // Frames until both machines' first realtime turn has started.
    void until_racing() {
        for (int frame = 0;
             frame < 1000 && !(sim::realtime_turn(host.engine->match()) && sim::realtime_turn(client.engine->match()));
             ++frame) {
            this->frame();
        }

        REQUIRE(sim::realtime_turn(host.engine->match()));
        REQUIRE(sim::realtime_turn(client.engine->match()));
    }

    // Each frame both machines reached, compared.
    [[nodiscard]] std::size_t compared() const {
        std::size_t count = 0;

        for (const auto& [frame, checksum] : host.checksums) {
            if (const auto other = client.checksums.find(frame); other != client.checksums.end()) {
                CHECK(other->second == checksum);
                ++count;
            }
        }

        return count;
    }

    Wire wire;
    Racer host;
    Racer client;
};

}  // namespace

TEST_CASE("under the realtime rule both machines' worms walk in the same steps, and the machines agree",
          "[network][realtime]") {
    Race race;
    // The client's clicks ask their placements of its match too.
    race.client.keys.probes_too = true;
    race.until_racing();
    const std::uint32_t start = race.host.frames();
    const std::int32_t host_x = race.host.x_of(1);
    const std::int32_t client_x = race.host.x_of(2);

    for (int frame = 0; frame < 300; ++frame) {
        race.frame();
    }

    // Neither machine waited for the other: each part went out two frames
    // ahead of its step, and the first step guessed the peer's first part
    // (empty) right.
    CHECK(race.host.frames() == start + 300);
    CHECK(race.client.frames() == start + 300);
    CHECK(race.host.engine->network_waits().held_frames == 0);
    CHECK(race.compared() >= 299);
    CHECK(race.host.x_of(1) != host_x);
    CHECK(race.host.x_of(2) != client_x);
    CHECK(race.client.x_of(1) == race.host.x_of(1));
    CHECK(race.client.x_of(2) == race.host.x_of(2));

    // Each step holds both teams' keys, the first two of the race neither's.
    CHECK(race.host.steps_with(sim::MessageId::WALK_LEFT, 1) >= 296);
    CHECK(race.host.steps_with(sim::MessageId::WALK_RIGHT, 2) >= 296);
    const std::vector<sim::Command>& both = race.host.steps.back();
    const auto left = std::ranges::find(both, sim::MessageId::WALK_LEFT, &sim::Command::id);
    const auto right = std::ranges::find(both, sim::MessageId::WALK_RIGHT, &sim::Command::id);
    CHECK(left < right);
    CHECK(race.host.engine->unported().empty());
    CHECK(race.client.engine->unported().empty());

    // The checks went out each 50 frames from both machines, and agreed;
    // nothing was taken ahead.
    const std::uint32_t check_frame = start / 50 * 50 + 50;
    const RealtimeCheck& check = race.host.engine->realtime_link().checks.at(check_frame / 50 % REALTIME_CHECKS_KEPT);
    CHECK(check.frame == check_frame);
    CHECK(check == race.client.engine->realtime_link().checks.at(check_frame / 50 % REALTIME_CHECKS_KEPT));
    CHECK(race.host.engine->realtime_link().rollbacks == 0);
    CHECK(race.host.steps_with(sim::MessageId::SYNC_CHECKSUM, static_cast<std::int32_t>(check_frame)) == 0);
    CHECK(race.host.session->playing(1));
    CHECK(race.client.session->playing(0));

    // Each machine measured how far ahead it runs of the other, and neither
    // ran ahead.
    for (const Racer* racer : {&race.host, &race.client}) {
        const RealtimeLink& link = racer->engine->realtime_link();
        const std::size_t peer = racer == &race.host ? std::size_t{1} : std::size_t{0};
        CHECK(link.lead.at(peer).has_value());
        CHECK(link.their_lead.at(peer).has_value());
        CHECK(link.sync_holds == 0);
    }
}

TEST_CASE("under the realtime rule a machine whose check differs is reported and dropped, and its team surrenders",
          "[network][realtime]") {
    Race race;
    race.until_racing();
    // The client's match goes its own way.
    race.client.engine->match().data.random.match_random ^= 1;

    for (int frame = 0; frame < 120 && race.host.session->playing(1); ++frame) {
        race.frame();
    }

    CHECK_FALSE(race.host.session->playing(1));
    const std::uint32_t dropped = race.host.frames();

    for (int frame = 0; frame < 10; ++frame) {
        race.host.frame();
        race.host.session->service();
    }

    // The host races on alone; the client's team surrendered once.
    CHECK(race.host.frames() == dropped + 10);
    CHECK(race.host.steps_with(sim::MessageId::SURRENDER, 2) == 1);
}

TEST_CASE("under the realtime rule a machine waits for a lagging peer's part, then gives the peer up",
          "[network][realtime]") {
    // Every step waits for every part.
    Race race([](sim::MatchState& state) { state.settings.lag_wait_seconds = 1; },
              [](EngineOptions& options) { options.realtime_window = 0; });
    race.until_racing();
    race.frame();
    race.frame();
    const std::uint32_t start = race.host.frames();

    // The client stops: the host takes the parts it sent ahead, then waits.
    for (int frame = 0; frame < 10; ++frame) {
        race.host.frame();
        race.host.session->service();
    }

    CHECK(race.host.frames() == start + 2);
    CHECK(race.host.engine->network_waits().held_frames == 8);
    CHECK(race.host.engine->network_waits().peers[1].lagging);

    // A second's wait, then the client is given up and its team surrenders.
    for (int frame = 0; frame < 50; ++frame) {
        race.host.frame();
        race.host.session->service();
    }

    CHECK_FALSE(race.host.session->playing(1));
    CHECK(race.host.frames() > start + 2);
    CHECK(race.host.steps_with(sim::MessageId::SURRENDER, 2) == 1);
}

TEST_CASE("under the realtime rule a machine with no team in play sends nothing and steps with the others",
          "[network][realtime]") {
    // Both teams are the host's.
    Race race([](sim::MatchState& state) {
        state.data.teams.teams.at(1).player = 0;
        state.settings.roster.at(1).player = 0;
    });
    race.until_racing();
    const std::uint32_t start = race.host.frames();

    for (int frame = 0; frame < 100; ++frame) {
        race.frame();
    }

    CHECK(race.host.frames() == start + 100);
    CHECK(race.client.frames() >= start + 99);
    CHECK(race.compared() >= 99);
    CHECK(race.host.steps_with(sim::MessageId::WALK_LEFT, 2) >= 96);
    CHECK(race.host.steps_with(sim::MessageId::WALK_RIGHT, 2) == 0);
}

TEST_CASE("under the realtime rule a team in play of no player of the session waits for no one",
          "[network][realtime]") {
    Race race([](sim::MatchState& state) { state.data.teams.teams.at(1).player = -1; });
    race.until_racing();
    const std::uint32_t start = race.host.frames();

    for (int frame = 0; frame < 20; ++frame) {
        race.host.frame();
        race.host.session->service();
    }

    CHECK(race.host.frames() == start + 20);
}

TEST_CASE("under the realtime rule the race's finish ends the turns, and the parts sent ahead are passed over",
          "[network][realtime]") {
    Race race;
    race.until_racing();
    race.frame();
    race.frame();
    // The finish just right of the client's worm, which walks right into it,
    // set on both machines at the same frame.
    const sim::EntityBlock& client_worm = race.host.worm_of(2).entity.block;
    const sim::FinishZone finish{.left = client_worm.x.whole() + 2,
                                 .top = client_worm.y.whole() - 200,
                                 .right = client_worm.x.whole() + 40,
                                 .bottom = client_worm.y.whole() + 200};
    race.host.engine->match().realtime.value().rule.finish = finish;
    race.client.engine->match().realtime.value().rule.finish = finish;
    // The host one frame ahead of the client, so the client's last part sent
    // ahead comes after the host's turn has ended.
    race.host.frame();
    race.host.session->service();
    REQUIRE(race.host.frames() == race.client.frames() + 1);

    for (int frame = 0; frame < 2000 && race.host.engine->phase() != EnginePhase::STOPPED; ++frame) {
        race.frame();
    }

    CHECK(race.host.engine->phase() == EnginePhase::STOPPED);
    CHECK(race.client.engine->phase() == EnginePhase::STOPPED);
    CHECK(race.host.engine->match().realtime.value().winner == 2u);
    CHECK(race.compared() > 0);
}

// The race over a slow wire, each machine taking its steps ahead of its
// peer's parts.
namespace {

// The host's worm walks in 20-frame spells, the client's in 30-frame ones,
// so each machine's guesses of the other's keys go wrong at each change.
void pace(Race& race) {
    race.host.keys.holds_at = [](std::uint32_t frame) { return frame / 20 % 2 == 0; };
    race.client.keys.holds_at = [](std::uint32_t frame) { return frame / 30 % 2 == 0; };
}

void slow(Race& race, std::uint64_t latency) {
    race.wire.host_end.latency = latency;
    race.wire.client_end.latency = latency;
}

// A step told final: the frame after it and its events.
struct FinalStep {
    std::uint32_t frame = 0;
    std::vector<sim::MatchEvent> events;
};

// The check frames both machines kept, compared.
std::size_t checks_compared(const Engine& one, const Engine& other) {
    std::size_t count = 0;

    for (const RealtimeCheck& check : one.realtime_link().checks) {
        for (const RealtimeCheck& theirs : other.realtime_link().checks) {
            if (check.frame != 0 && check.frame == theirs.frame) {
                CHECK(check.checksum == theirs.checksum);
                ++count;
            }
        }
    }

    return count;
}

}  // namespace

TEST_CASE("under the realtime rule over a slow wire each machine takes its steps ahead, guessing, and they agree",
          "[network][realtime]") {
    std::int32_t told = 0;
    std::size_t told_ahead = 0;
    Race race({}, [&](EngineOptions& options) {
        options.records = true;
        // Every step now ahead, the last one's match the match's.
        options.after_rollback = [&](const sim::MatchState& match, const std::deque<AheadStep>& ahead) {
            ++told;
            told_ahead += ahead.size();
            if (!ahead.empty()) {
                CHECK(ahead.back().after.data.frame.frame == match.data.frame.frame);
                CHECK(ahead.front().after.data.frame.frame + ahead.size() - 1 == match.data.frame.frame);
            }
        };
    });
    pace(race);
    race.until_racing();
    slow(race, 4);
    const std::uint32_t start = race.host.frames();

    for (int frame = 0; frame < 300; ++frame) {
        race.frame();
    }

    // Neither machine waited; each went back for the other's changes of
    // keys, and their checks agreed.
    CHECK(race.host.frames() == start + 300);
    CHECK(race.client.frames() == start + 300);
    const RealtimeLink& host = race.host.engine->realtime_link();
    const RealtimeLink& client = race.client.engine->realtime_link();
    CHECK(host.rollbacks > 0);
    CHECK(client.rollbacks > 0);
    CHECK(told == host.rollbacks + client.rollbacks);
    CHECK(told_ahead > 0);
    CHECK_FALSE(host.ahead.empty());
    CHECK(race.host.session->playing(1));
    CHECK(race.client.session->playing(0));
    CHECK(checks_compared(*race.host.engine, *race.client.engine) >= 5);

    // The confirmed view is the match before the steps taken ahead.
    const Engine& host_engine = *race.host.engine;
    CHECK(&host_engine.confirmed_match() != &host_engine.match());
    CHECK(host_engine.confirmed_match().data.frame.frame + host.ahead.size() == race.host.frames());

    // The wire is fast again: every step taken ahead is the match's.
    slow(race, 0);

    for (int frame = 0; frame < 10; ++frame) {
        race.frame();
    }

    CHECK(host.ahead.empty());
    CHECK(client.ahead.empty());
    CHECK(&host_engine.confirmed_match() == &host_engine.match());
    REQUIRE(race.host.frames() == race.client.frames());
    CHECK(sim::match_checksum(race.host.engine->match()) == sim::match_checksum(race.client.engine->match()));
    CHECK(race.host.x_of(2) == race.client.x_of(2));
    CHECK_FALSE(race.host.engine->take_recorded().empty());
}

TEST_CASE("under the realtime rule machines whose players set different delays take the same steps, and agree",
          "[network][realtime]") {
    // A machine's own delay, and the window both have.
    const auto tuned = [](std::int32_t delay, std::int32_t window) {
        return [delay, window](EngineOptions& options) {
            options.realtime_delay = delay;
            options.realtime_window = window;
        };
    };

    SECTION("waiting for every part") {
        Race race({}, tuned(0, 0), tuned(2, 0));
        race.until_racing();

        for (int frame = 0; frame < 300; ++frame) {
            race.frame();
        }

        // Each machine's parts went out as far ahead as its player set: the
        // host's keys are in every step of the race, the client's from the
        // third.
        CHECK(race.compared() >= 290);
        CHECK(race.host.steps_with(sim::MessageId::WALK_LEFT, 1) >= 290);
        CHECK(race.host.steps_with(sim::MessageId::WALK_LEFT, 1) ==
              race.host.steps_with(sim::MessageId::WALK_RIGHT, 2) + 2);
        CHECK(race.client.steps_with(sim::MessageId::WALK_LEFT, 1) ==
              race.client.steps_with(sim::MessageId::WALK_RIGHT, 2) + 2);
    }

    SECTION("guessing over a slow wire") {
        Race race({}, tuned(0, 8), tuned(2, 8));
        pace(race);
        race.until_racing();
        slow(race, 4);

        for (int frame = 0; frame < 300; ++frame) {
            race.frame();
        }

        // The wire is fast again: every step taken ahead is the match's.
        slow(race, 0);

        for (int frame = 0; frame < 10; ++frame) {
            race.frame();
        }

        CHECK(race.host.engine->realtime_link().rollbacks > 0);
        CHECK(checks_compared(*race.host.engine, *race.client.engine) >= 5);
        REQUIRE(race.host.frames() == race.client.frames());
        CHECK(sim::match_checksum(race.host.engine->match()) == sim::match_checksum(race.client.engine->match()));
        CHECK(race.host.x_of(1) == race.client.x_of(1));
        CHECK(race.host.x_of(2) == race.client.x_of(2));
    }
}

TEST_CASE("under the realtime rule a machine that runs ahead of its peer gives steps' slots up until neither does",
          "[network][realtime]") {
    // A window wide enough that the host never waits at it.
    Race race({}, [](EngineOptions& options) { options.realtime_window = 20; });
    race.until_racing();
    slow(race, 3);

    // The host runs six frames on its own, guessing the client's parts.
    for (int frame = 0; frame < 6; ++frame) {
        ++race.wire.host_end.clock;
        ++race.wire.client_end.clock;
        race.host.frame();
        race.host.session->service();
        race.client.session->service();
    }

    REQUIRE(race.host.frames() == race.client.frames() + 6);

    for (int frame = 0; frame < 600; ++frame) {
        race.frame();
    }

    // The host gave a slot up now and then until the two ran together, less
    // than a frame apart; the client never did, and the machines agreed
    // throughout.
    const RealtimeLink& host = race.host.engine->realtime_link();
    const RealtimeLink& client = race.client.engine->realtime_link();
    CHECK(host.sync_holds >= 5);
    CHECK(host.sync_holds <= 6);
    CHECK(client.sync_holds == 0);
    CHECK(race.host.frames() <= race.client.frames() + 1);
    CHECK(race.client.frames() <= race.host.frames() + 1);
    CHECK(checks_compared(*race.host.engine, *race.client.engine) >= 5);

    slow(race, 0);

    for (int frame = 0; frame < 10; ++frame) {
        race.frame();
    }

    CHECK(sim::match_checksum(race.host.engine->match()) == sim::match_checksum(race.client.engine->match()));
}

TEST_CASE("under the realtime rule the steps taken ahead and taken again are those taken waiting for every part",
          "[network][realtime]") {
    // Each machine's steps told final, the host's first.
    std::array<std::vector<FinalStep>, 4> finals{};
    std::size_t made = 0;
    const auto records = [&](EngineOptions& options) {
        options.records = true;
        options.step_final = [into = &finals.at(made++)](const sim::MatchState& after,
                                                         std::span<const sim::MatchEvent> events) {
            into->push_back({.frame = after.data.frame.frame, .events = {events.begin(), events.end()}});
        };
    };
    Race waiting({}, [&](EngineOptions& options) {
        records(options);
        options.realtime_window = 0;
    });
    Race guessing({}, records);
    pace(waiting);
    pace(guessing);
    waiting.until_racing();
    guessing.until_racing();
    REQUIRE(waiting.host.frames() == guessing.host.frames());
    static_cast<void>(waiting.host.engine->take_recorded());
    static_cast<void>(guessing.host.engine->take_recorded());
    slow(guessing, 5);

    for (int frame = 0; frame < 300; ++frame) {
        waiting.frame();
        guessing.frame();
    }

    slow(guessing, 0);

    for (int frame = 0; frame < 10; ++frame) {
        waiting.frame();
        guessing.frame();
    }

    // The machines waiting waited for the first parts.
    while (waiting.host.frames() < guessing.host.frames()) {
        waiting.frame();
    }

    CHECK(guessing.host.engine->realtime_link().rollbacks > 0);
    CHECK(waiting.host.engine->realtime_link().rollbacks == 0);
    CHECK(checks_compared(*waiting.host.engine, *guessing.host.engine) >= 6);
    REQUIRE(waiting.host.frames() == guessing.host.frames());
    CHECK(sim::match_checksum(waiting.host.engine->match()) == sim::match_checksum(guessing.host.engine->match()));
    CHECK(waiting.host.engine->take_recorded() == guessing.host.engine->take_recorded());

    // The steps final, each once and in order, with the events the step
    // raised as the machine waiting took it: the steps taken again keep
    // theirs, not those of the guess.
    for (std::size_t machine = 0; machine < 2; ++machine) {
        const std::vector<FinalStep>& waited = finals.at(machine);
        const std::vector<FinalStep>& guessed = finals.at(2 + machine);
        const std::size_t both = std::min(waited.size(), guessed.size());
        CHECK(both >= 300);

        for (std::size_t index = 0; index < both; ++index) {
            CHECK(guessed[index].frame == waited[index].frame);
            CHECK(guessed[index].events == waited[index].events);
        }

        CHECK(std::ranges::is_sorted(guessed, {}, &FinalStep::frame));
    }
}

TEST_CASE("under the realtime rule a machine takes no more steps ahead than its window, then waits",
          "[network][realtime]") {
    Race race;
    race.until_racing();
    slow(race, 20);
    const std::uint32_t start = race.host.frames();

    for (int frame = 0; frame < 15; ++frame) {
        race.frame();
    }

    // The parts that came, then eight steps guessed, then it waits.
    const auto stepped = static_cast<std::int32_t>(race.host.frames() - start);
    CHECK(stepped >= 8);
    CHECK(race.host.engine->realtime_link().ahead.size() == 8);
    CHECK(race.host.engine->network_waits().held_frames == 15 - stepped);
    CHECK(race.host.engine->network_waits().peers[1].lagging);

    slow(race, 0);

    for (int frame = 0; frame < 40; ++frame) {
        race.frame();
    }

    CHECK(race.host.engine->realtime_link().ahead.empty());
    CHECK_FALSE(race.host.engine->network_waits().peers[1].lagging);
    CHECK(race.host.frames() == race.client.frames());
    CHECK(sim::match_checksum(race.host.engine->match()) == sim::match_checksum(race.client.engine->match()));
}

TEST_CASE("under the realtime rule a peer given up has its guessed steps taken again with its team's surrender",
          "[network][realtime]") {
    Race race([](sim::MatchState& state) { state.settings.lag_wait_seconds = 1; });
    race.until_racing();
    race.frame();
    const std::uint32_t start = race.host.frames();

    // The client stops: the host takes its parts sent ahead, guesses eight
    // steps, waits a second, then gives the client up.
    for (int frame = 0; frame < 70; ++frame) {
        race.host.frame();
        race.host.session->service();
    }

    CHECK_FALSE(race.host.session->playing(1));
    CHECK(race.host.frames() > start + 10);
    CHECK(race.host.engine->realtime_link().rollbacks == 1);
    CHECK(race.host.engine->realtime_link().ahead.empty());
    CHECK(race.host.engine->match().data.teams.teams.at(1).eliminated == 1);
}

TEST_CASE("under the realtime rule over a slow wire a finish sooner than guessed gives back the steps past it",
          "[network][realtime]") {
    // A window long enough to guess past the finish.
    Race race({}, [](EngineOptions& options) { options.realtime_window = 40; });
    // The client's worm stands, then walks into the finish just right of it.
    race.client.keys.holds_at = [](std::uint32_t frame) { return frame >= 30; };
    race.until_racing();
    const sim::EntityBlock& client_worm = race.host.worm_of(2).entity.block;
    const sim::FinishZone finish{.left = client_worm.x.whole() + 1,
                                 .top = client_worm.y.whole() - 200,
                                 .right = client_worm.x.whole() + 40,
                                 .bottom = client_worm.y.whole() + 200};
    race.host.engine->match().realtime.value().rule.finish = finish;
    race.client.engine->match().realtime.value().rule.finish = finish;
    slow(race, 30);

    for (int frame = 0; frame < 2000 && race.host.engine->phase() != EnginePhase::STOPPED; ++frame) {
        race.frame();
    }

    CHECK(race.host.engine->phase() == EnginePhase::STOPPED);
    CHECK(race.client.engine->phase() == EnginePhase::STOPPED);
    CHECK(race.host.engine->match().realtime.value().winner == 2u);
    CHECK(race.client.engine->match().realtime.value().winner == 2u);
    CHECK(race.host.engine->realtime_link().rollbacks > 0);
    CHECK(race.host.engine->realtime_link().ahead.empty());
    CHECK(race.host.frames() == race.client.frames());
    CHECK(sim::match_checksum(race.host.engine->match()) == sim::match_checksum(race.client.engine->match()));
}

TEST_CASE("under the realtime rule a surrender sooner than guessed gives back the steps past it",
          "[network][realtime]") {
    Race race({}, [](EngineOptions& options) { options.realtime_window = 40; });
    race.until_racing();
    const std::uint32_t start = race.client.frames();
    race.host.keys.holds_at = [](std::uint32_t) { return false; };
    race.client.keys.instead = [start](const sim::MatchState& match) {
        if (match.data.frame.frame < start + 5) {
            return std::vector<sim::Command>{};
        }

        return std::vector<sim::Command>{sim::Command{.id = sim::MessageId::SURRENDER, .payload = {1}, .size = 4}};
    };
    slow(race, 30);

    for (int frame = 0; frame < 2000 && (race.host.engine->phase() != EnginePhase::STOPPED ||
                                         race.client.engine->phase() != EnginePhase::STOPPED);
         ++frame) {
        race.frame();
    }

    CHECK(race.host.engine->phase() == EnginePhase::STOPPED);
    CHECK(race.client.engine->phase() == EnginePhase::STOPPED);
    CHECK(race.host.engine->realtime_link().rollbacks > 0);
    CHECK(race.host.engine->realtime_link().ahead.empty());
    CHECK(race.host.engine->match().data.teams.teams.at(0).eliminated == 1);
}

// The rule's hidden move over the wire (HiddenMove): each machine plays its
// own copy of the match through the move, then takes every machine's script.
namespace {

// The hidden move on each machine, in a two-second turn.
void hide(sim::MatchState& state) {
    sim::enable_realtime(state, sim::RealtimeRule{.mode = sim::RealtimeMode::HIDDEN_MOVE, .finish = {}});
    state.settings.turn_seconds = 2;
}

// Where team `team`'s worm in slot `slot` stands, in the machine's match:
// the move's worms, which keep their place once its turn has ended.
std::int32_t x_at(const Racer& racer, std::uint32_t team, std::uint32_t slot) {
    for (const auto& node : racer.engine->match().objects) {
        const auto* const worm = std::get_if<sim::Worm>(&node.kind);
        if (worm != nullptr && !node.removed && worm->block.team == team && worm->block.slot == slot) {
            return worm->entity.block.x.whole();
        }
    }

    FAIL("team " << team << " has no worm in slot " << slot);
    return 0;
}

// The slot of team `team`'s worm in play.
std::uint32_t slot_of(const Racer& racer, std::uint32_t team) {
    return racer.engine->match().data.teams.teams.at(team - 1).active_worm;
}

// The machine's copy has played the move through.
bool moved(const Racer& racer) {
    const std::optional<HiddenMove>& move = racer.engine->hidden_move();
    return move.has_value() && move->over;
}

// Each machine's steps told final, by its player: each frame's checksum.
using Finals = std::array<std::map<std::uint32_t, std::uint32_t>, 2>;

void keep_finals(EngineOptions& options, Finals& finals) {
    options.step_final = [&finals](const sim::MatchState& after, std::span<const sim::MatchEvent> /*events*/) {
        finals.at(static_cast<std::size_t>(after.settings.local_player))[after.data.frame.frame] =
            sim::match_checksum(after);
    };
}

// The frames both machines told final from `from` on, compared.
std::size_t finals_compared(const Finals& finals, std::uint32_t from) {
    std::size_t count = 0;

    for (const auto& [frame, checksum] : finals[0]) {
        if (const auto other = finals[1].find(frame); frame >= from && other != finals[1].end()) {
            CHECK(other->second == checksum);
            ++count;
        }
    }

    return count;
}

}  // namespace

TEST_CASE("in a hidden move each machine plays its own copy alone, then both take the scripts the host's verdict takes",
          "[network][realtime]") {
    Finals finals;
    std::int32_t reveals = 0;
    std::int32_t rewinds = 0;
    const Tune tune = [&](EngineOptions& options) {
        keep_finals(options, finals);
        options.hidden_replay_started = [&](const sim::MatchState& /*base*/) { ++rewinds; };
        options.after_rollback = [&](const sim::MatchState& /*match*/, const std::deque<AheadStep>& ahead) {
            CHECK(ahead.empty());
            ++reveals;
        };
    };
    // The host has no random bits, and commits with a salt of zeros; the
    // client draws its salt from its own.
    Race race(hide, tune, [&](EngineOptions& options) {
        tune(options);
        options.random = [bits = 0U]() mutable { return ++bits; };
    });
    race.until_racing();
    const std::array<std::uint32_t, 2> slots{slot_of(race.host, 1), slot_of(race.host, 2)};
    const std::uint32_t start = race.host.frames();
    const std::uint32_t start_checksum = sim::match_checksum(race.host.engine->match());
    const std::int32_t host_x = x_at(race.host, 1, slots.at(0));
    const std::int32_t client_x = x_at(race.host, 2, slots.at(1));
    REQUIRE(race.client.frames() == start);

    for (int frame = 0; frame < 1000 && !(moved(race.host) && moved(race.client)); ++frame) {
        race.frame();
    }

    REQUIRE(moved(race.host));
    REQUIRE(moved(race.client));

    // Each copy took the move's steps with nothing of the other machine's:
    // its own worm walked, the other's stood. Nothing was told final, and the
    // shared match waits at the move's start. Each machine has committed,
    // and shows nothing yet.
    const HiddenMove& host_move = race.host.engine->hidden_move().value();
    const HiddenMove& client_move = race.client.engine->hidden_move().value();
    const HiddenScript host_script = host_move.own;
    const HiddenScript client_script = client_move.own;
    CHECK(host_move.turn == start);
    CHECK(client_move.turn == start);
    CHECK(host_move.players == 0b11u);
    CHECK(host_move.scripts.at(0) == host_script);
    CHECK_FALSE(host_move.scripts.at(1).has_value());
    CHECK(host_move.commits.at(0).has_value());
    CHECK(client_move.commits.at(1).has_value());
    CHECK(host_move.revealed == 0);
    CHECK_FALSE(host_move.verdict.has_value());
    REQUIRE(host_script.size() == client_script.size());
    const std::uint32_t over = start + static_cast<std::uint32_t>(host_script.size());
    CHECK(race.host.frames() == over);
    CHECK(race.client.frames() == over);
    CHECK(x_at(race.host, 1, slots.at(0)) < host_x);
    CHECK(x_at(race.host, 2, slots.at(1)) == client_x);
    CHECK(x_at(race.client, 1, slots.at(0)) == host_x);
    CHECK(x_at(race.client, 2, slots.at(1)) > client_x);
    CHECK(race.host.steps_with(sim::MessageId::WALK_LEFT, 1) == host_script.size());
    CHECK(race.host.steps_with(sim::MessageId::WALK_RIGHT, 2) == 0);
    CHECK(race.client.steps_with(sim::MessageId::WALK_LEFT, 1) == 0);
    CHECK(sim::match_checksum(race.host.engine->confirmed_match()) == start_checksum);
    CHECK(finals[0].upper_bound(start) == finals[0].end());
    // A copy of the engine (a replay player's checkpoint) holds the move as
    // it stands, with a shared match of its own.
    const std::unique_ptr<Engine> kept = race.host.engine->checkpoint();
    REQUIRE(kept->hidden_move().has_value());
    const HiddenMove& kept_move = kept->hidden_move().value();
    CHECK(&*kept_move.base != &*host_move.base);
    CHECK(sim::match_checksum(*kept_move.base) == start_checksum);
    CHECK(kept_move.own == host_script);
    CHECK(kept_move.commits == host_move.commits);
    CHECK(sim::match_checksum(kept->confirmed_match()) == start_checksum);
    const std::int32_t host_walked = x_at(race.host, 1, slots.at(0));
    const std::int32_t client_walked = x_at(race.client, 2, slots.at(1));

    // The commits cross, then the reveals, then the host's verdict: each
    // plays the merged steps one an engine frame, the client a frame after
    // the host as the verdict reaches it, each worm where its own machine's
    // copy left it, and they agree.
    std::size_t playing_frames = 0;

    for (int frame = 0;
         frame < 1000 && (race.host.engine->hidden_move().has_value() || race.host.engine->hidden_playback() ||
                          race.client.engine->hidden_move().has_value() || race.client.engine->hidden_playback());
         ++frame) {
        race.frame();

        if (race.host.engine->hidden_playback() || race.client.engine->hidden_playback()) {
            ++playing_frames;
        }
    }

    CHECK(playing_frames >= host_script.size() - 2);
    CHECK_FALSE(race.host.engine->hidden_move().has_value());
    CHECK_FALSE(race.client.engine->hidden_move().has_value());
    CHECK_FALSE(race.host.engine->hidden_playback());
    CHECK_FALSE(race.client.engine->hidden_playback());
    CHECK(reveals == 2);
    CHECK(rewinds == 2);
    CHECK(race.host.engine->network_waits().held_frames == 0);
    CHECK(race.host.frames() >= over);
    CHECK(race.client.frames() == over);
    REQUIRE(finals[0].contains(over));
    CHECK(finals[0][over] == finals[1][over]);
    CHECK(x_at(race.host, 1, slots.at(0)) == host_walked);
    CHECK(x_at(race.host, 2, slots.at(1)) == client_walked);
    CHECK(x_at(race.client, 1, slots.at(0)) == host_walked);
    CHECK(x_at(race.client, 2, slots.at(1)) == client_walked);
    CHECK(finals_compared(finals, start + 1) == host_script.size());

    // Put back at that copy, a copy taken now is in the move again.
    const std::unique_ptr<Engine> later = race.host.engine->checkpoint();
    later->restore(*kept);
    REQUIRE(later->hidden_move().has_value());
    CHECK(later->hidden_move().value().own == host_script);
    CHECK(later->hidden_move().value().commits == kept_move.commits);
    CHECK(sim::match_checksum(*later->hidden_move().value().base) == start_checksum);
    CHECK(sim::match_checksum(later->match()) == sim::match_checksum(kept->match()));

    // They play on together, and every step told final agrees.
    for (int frame = 0; frame < 30; ++frame) {
        race.frame();
    }

    CHECK(finals_compared(finals, 0) > start + host_script.size());
    CHECK(race.host.engine->unported().empty());
    CHECK(race.client.engine->unported().empty());
}

TEST_CASE("in a hidden move a machine with no team in it takes the scripts the host's verdict takes",
          "[network][realtime]") {
    // Both teams are the host's.
    Finals finals;
    Race race(
        [](sim::MatchState& state) {
            hide(state);
            state.data.teams.teams.at(1).player = 0;
            state.settings.roster.at(1).player = 0;
        },
        [&](EngineOptions& options) { keep_finals(options, finals); });
    race.until_racing();
    const std::array<std::uint32_t, 2> slots{slot_of(race.host, 1), slot_of(race.host, 2)};
    const std::uint32_t start = race.host.frames();
    const std::int32_t first_x = x_at(race.host, 1, slots.at(0));
    const std::int32_t second_x = x_at(race.host, 2, slots.at(1));
    HiddenScript host_script;

    for (int frame = 0; frame < 1000 && !moved(race.client); ++frame) {
        race.frame();

        if (moved(race.host)) {
            host_script = race.host.engine->hidden_move().value().own;
        }
    }

    REQUIRE(moved(race.client));
    REQUIRE_FALSE(host_script.empty());

    // In the client's copy nothing moved: it has no script, and nothing to
    // commit to or show.
    const HiddenMove& watched = race.client.engine->hidden_move().value();
    CHECK(watched.players == 0b01u);
    CHECK_FALSE(watched.scripts.at(1).has_value());
    CHECK_FALSE(watched.commits.at(1).has_value());
    CHECK(watched.reveal.empty());
    CHECK(std::ranges::all_of(watched.own, &std::vector<sim::Command>::empty));
    CHECK(x_at(race.client, 1, slots.at(0)) == first_x);
    CHECK(x_at(race.client, 2, slots.at(1)) == second_x);

    // The host's script alone is in the move: its verdict takes it, and the
    // client's merged steps agree with the host's.
    for (int frame = 0;
         frame < 1000 && (race.host.engine->hidden_move().has_value() || race.host.engine->hidden_playback() ||
                          race.client.engine->hidden_move().has_value() || race.client.engine->hidden_playback());
         ++frame) {
        race.frame();
    }

    CHECK_FALSE(race.host.engine->hidden_move().has_value());
    CHECK_FALSE(race.client.engine->hidden_move().has_value());
    CHECK_FALSE(race.host.engine->hidden_playback());
    CHECK_FALSE(race.client.engine->hidden_playback());
    CHECK(race.client.frames() == start + host_script.size());
    CHECK(x_at(race.client, 1, slots.at(0)) < first_x);
    CHECK(x_at(race.client, 2, slots.at(1)) < second_x);
    CHECK(finals_compared(finals, start + 1) == host_script.size());
}

TEST_CASE("in a hidden move the host gives its verdict without a script that is not in by the deadline",
          "[network][realtime]") {
    Finals finals;
    Race race(hide, [&](EngineOptions& options) { keep_finals(options, finals); });
    race.until_racing();
    const std::array<std::uint32_t, 2> slots{slot_of(race.host, 1), slot_of(race.host, 2)};
    const std::uint32_t start = race.host.frames();
    const std::int32_t host_x = x_at(race.host, 1, slots.at(0));
    const std::int32_t client_x = x_at(race.host, 2, slots.at(1));
    // What the client sends from now on comes late.
    race.wire.client_end.latency = 2000;
    std::size_t moves = 0;
    std::int32_t held = 0;

    for (int frame = 0; frame < 1000 && (moves == 0 || race.host.engine->hidden_move().has_value() ||
                                         race.host.engine->hidden_playback());
         ++frame) {
        race.frame();

        if (moved(race.host)) {
            moves = race.host.engine->hidden_move().value().own.size();
        }

        held = std::max(held, race.host.engine->network_waits().held_frames);
    }

    // The host waited out the deadline, then took its own script alone: the
    // client's worm stands where it stood, and its team plays on.
    REQUIRE_FALSE(race.host.engine->hidden_move().has_value());
    REQUIRE(moves > 0);
    CHECK(held > HIDDEN_DEADLINE);
    CHECK(x_at(race.host, 1, slots.at(0)) < host_x);
    CHECK(x_at(race.host, 2, slots.at(1)) == client_x);
    CHECK(race.host.engine->match().data.teams.teams.at(1).eliminated == 0);

    // The client, its own move late, takes the verdict's scripts too, and
    // agrees.
    for (int frame = 0;
         frame < 1000 && (race.client.engine->hidden_move().has_value() || race.client.engine->hidden_playback());
         ++frame) {
        race.frame();
    }

    REQUIRE_FALSE(race.client.engine->hidden_move().has_value());
    CHECK(x_at(race.client, 1, slots.at(0)) < host_x);
    CHECK(x_at(race.client, 2, slots.at(1)) == client_x);
    CHECK(finals_compared(finals, start + 1) >= moves);
}

TEST_CASE("in a hidden move a player gone from the session moves no more, its team waiting two minutes for it",
          "[network][realtime][rejoin]") {
    Race race(hide);
    race.until_racing();
    race.frame();
    REQUIRE(race.host.engine->hidden_move().has_value());
    const std::array<std::uint32_t, 2> slots{slot_of(race.host, 1), slot_of(race.host, 2)};
    const std::int32_t client_x = x_at(race.host, 2, slots.at(1));

    // The client's connection is lost in the move: once its copy's move is
    // over, the host takes its merged steps without waiting. The client's
    // worm stands, and its team is in play.
    race.wire.host_end.state = 0;
    race.host.session->service();
    REQUIRE_FALSE(race.host.session->playing(1));

    for (int frame = 0; frame < 1000 && race.host.engine->hidden_move().has_value(); ++frame) {
        race.host.frame();
        race.host.session->service();
    }

    CHECK_FALSE(race.host.engine->hidden_move().has_value());
    CHECK(race.host.engine->network_waits().held_frames == 0);
    CHECK(x_at(race.host, 2, slots.at(1)) == client_x);
    CHECK(race.host.engine->match().data.teams.teams.at(1).eliminated == 0);

    // Two minutes on, the next move's verdict has the client gone: its team
    // surrenders.
    std::int32_t frames = 0;

    for (; frames < REJOIN_GRACE + 1000 && race.host.engine->match().data.teams.teams.at(1).eliminated == 0; ++frames) {
        race.host.frame();
        race.host.session->service();
    }

    CHECK(race.host.engine->match().data.teams.teams.at(1).eliminated == 1);
    CHECK(frames > REJOIN_GRACE - 1000);
}

namespace {

// Commands sent by hand from the client's session, as they reach the host.
void send_by_hand(Race& race, std::span<const sim::Command> commands) {
    std::deque<protocol::commands::Command> queue;
    for (const sim::Command& command : commands) {
        queue.push_back(wire_command(command));
    }

    REQUIRE(race.client.session->flush(queue));
    race.client.session->drain_now();
    race.client.session->service();
    race.host.session->service();
}

void append_word(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (std::size_t index = 0; index < 4; ++index) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * index)));
    }
}

// Command 112 from the client holding `bytes`.
sim::Command client_bytes(std::span<const std::uint8_t> bytes) {
    const auto count = static_cast<std::int32_t>(bytes.size());
    sim::Command blob{.id = sim::MessageId::BLOB, .payload = {1, count}, .size = count + 8};
    blob.payload.resize(static_cast<std::size_t>(blob.size + 3) / 4);
    std::memcpy(std::next(blob.payload.data(), 2), bytes.data(), bytes.size());
    return blob;
}

// Command 112 from the client: `first` its first byte, then the turn's
// frame and no check, as a part's header.
sim::Command client_blob(std::uint8_t first, std::uint32_t turn) {
    std::vector<std::uint8_t> bytes{first};
    append_word(bytes, turn);
    bytes.resize(13);
    return client_bytes(bytes);
}

// Racing with every step waiting for every part, the client stopped: the
// host has taken the parts it sent ahead, and waits.
void client_stopped(Race& race) {
    race.until_racing();

    for (int frame = 0; frame < 5; ++frame) {
        race.frame();
    }

    for (int frame = 0; frame < 4; ++frame) {
        race.host.frame();
        race.host.session->service();
    }
}

}  // namespace

TEST_CASE("under the realtime rule a part that comes in two packets is taken once it is whole", "[network][realtime]") {
    Race race({}, [](EngineOptions& options) { options.realtime_window = 0; });
    client_stopped(race);
    const std::uint32_t held = race.host.frames();

    // The client's next part by hand: its header and a key...
    const sim::Command header = client_blob(REALTIME_PART, race.host.engine->realtime_link().turn);
    send_by_hand(race,
                 std::vector<sim::Command>{header, {.id = sim::MessageId::WALK_RIGHT, .payload = {2}, .size = 4}});
    race.host.frame();
    CHECK(race.host.frames() == held);

    // ...then its frame.
    send_by_hand(race, std::vector<sim::Command>{{.id = sim::MessageId::FRAME}});
    race.host.frame();
    CHECK(race.host.frames() == held + 1);
    CHECK(race.host.steps_with(sim::MessageId::WALK_RIGHT, 2) == race.host.steps_with(sim::MessageId::WALK_LEFT, 1));
}

TEST_CASE("under the realtime rule a peer's queue that starts with no part of the turn under way keeps it waiting",
          "[network][realtime]") {
    Race race({}, [](EngineOptions& options) { options.realtime_window = 0; });
    client_stopped(race);
    const std::uint32_t held = race.host.frames();
    const std::uint32_t turn = race.host.engine->realtime_link().turn;
    // A key with no header, or a part of a turn to come.
    const bool keys_alone = GENERATE(true, false);
    const sim::Command first = keys_alone ? sim::Command{.id = sim::MessageId::WALK_RIGHT, .payload = {2}, .size = 4}
                                          : client_blob(REALTIME_PART, turn + 100);
    send_by_hand(race, std::vector<sim::Command>{first, {.id = sim::MessageId::FRAME}});

    for (int frame = 0; frame < 5; ++frame) {
        race.host.frame();
        race.host.session->service();
    }

    CHECK(race.host.frames() == held);
    CHECK(race.host.engine->network_waits().peers[1].lagging);
    CHECK_FALSE(race.host.session->inbound(1).empty());
}

TEST_CASE("under the realtime rule a peer's report is taken as in any match", "[network][realtime]") {
    Race race({}, [](EngineOptions& options) {
        options.realtime_window = 0;
        options.records = true;
    });
    client_stopped(race);
    static_cast<void>(race.host.engine->take_recorded());
    // Command 112 of another kind than a part's header.
    const sim::Command report = client_blob(std::uint8_t{2}, 0);
    send_by_hand(race, std::vector<sim::Command>{report});
    race.host.frame();

    const std::vector<sim::Command> recorded = race.host.engine->take_recorded();
    CHECK(std::ranges::any_of(recorded, [&report](const sim::Command& command) {
        return command.id == sim::MessageId::BLOB && command.payload.size() > 2 &&
               command.payload.at(2) == report.payload.at(2);
    }));
    CHECK(race.host.session->inbound(1).empty());
}

namespace {

// The hidden move on the host alone, the client's engine stopped at the
// move's start (Race::until_racing): the host's copy plays the move through
// and commits.
const HiddenMove& host_alone(Race& race) {
    for (int frame = 0; frame < 1000 && !moved(race.host); ++frame) {
        race.host.frame();
        race.host.session->service();
    }

    REQUIRE(moved(race.host));
    return race.host.engine->hidden_move().value();
}

// Up to `count` frames of the host's alone, both sessions serviced, until
// its hidden move is over.
void host_frames(Race& race, int count) {
    for (int frame = 0; frame < count && race.host.engine->hidden_move().has_value(); ++frame) {
        race.host.frame();
        race.host.session->service();
        race.client.session->service();
    }
}

// Each command sent by hand alone, a frame of its own: a reveal's piece
// takes most of a frame's 1017 bytes.
void send_each(Race& race, std::span<const sim::Command> commands) {
    for (const sim::Command& command : commands) {
        send_by_hand(race, std::span(&command, 1));
    }
}

// A hidden move's blob from the client: its kind, the move's frame, then
// `rest`.
sim::Command client_hidden(std::uint8_t kind, std::uint32_t turn, std::span<const std::uint8_t> rest) {
    std::vector<std::uint8_t> bytes{kind};
    append_word(bytes, turn);
    bytes.insert(bytes.end(), rest.begin(), rest.end());
    return client_bytes(bytes);
}

std::vector<std::uint8_t> commit_rest(std::uint32_t check, const protocol::Sha256& digest) {
    std::vector<std::uint8_t> bytes;
    append_word(bytes, check);
    bytes.insert(bytes.end(), digest.begin(), digest.end());
    return bytes;
}

std::vector<std::uint8_t> reveal_rest(std::uint32_t offset, std::size_t total, std::span<const std::uint8_t> piece) {
    std::vector<std::uint8_t> bytes;
    append_word(bytes, offset);
    append_word(bytes, static_cast<std::uint32_t>(total));
    bytes.insert(bytes.end(), piece.begin(), piece.end());
    return bytes;
}

std::vector<std::uint8_t> verdict_rest(std::uint32_t taken, std::uint32_t gone) {
    std::vector<std::uint8_t> bytes;
    append_word(bytes, taken);
    append_word(bytes, gone);
    return bytes;
}

std::uint32_t word_at(std::span<const std::uint8_t> bytes, std::size_t at) {
    std::uint32_t value = 0;

    for (std::size_t index = 0; index < 4; ++index) {
        value |= static_cast<std::uint32_t>(bytes[at + index]) << (8 * index);
    }

    return value;
}

// The host's verdict as it reached the client: in its inbound block, the
// command's id (4 bytes), its player and byte count (8), then the blob.
std::optional<HiddenVerdict> verdict_heard(const Race& race) {
    constexpr std::size_t KIND_AT = 12;
    const session::BlockQueue& queue = race.client.session->inbound(0);

    for (std::size_t index = 0; index < queue.count(); ++index) {
        const std::span<const std::uint8_t> block = queue.block(index);
        if (block.size() >= KIND_AT + 13 && block[0] == std::to_underlying(sim::MessageId::BLOB) &&
            block[KIND_AT] == HIDDEN_VERDICT) {
            return HiddenVerdict{.taken = word_at(block, KIND_AT + 5), .gone = word_at(block, KIND_AT + 9)};
        }
    }

    return std::nullopt;
}

// A script of team 2's walk right, 50 steps long.
std::vector<std::uint8_t> walk_right() {
    return script_bytes(
        HiddenScript(50, std::vector<sim::Command>{{.id = sim::MessageId::WALK_RIGHT, .payload = {2}, .size = 4}}));
}

// The salt and the script, as a reveal shows them.
std::vector<std::uint8_t> shown(const HiddenSalt& salt, std::span<const std::uint8_t> script) {
    std::vector<std::uint8_t> bytes(salt.begin(), salt.end());
    bytes.insert(bytes.end(), script.begin(), script.end());
    return bytes;
}

}  // namespace

TEST_CASE("in a hidden move the host takes a reveal of the script committed to, and refuses any other",
          "[network][realtime]") {
    Race race(hide);
    race.until_racing();
    const std::uint32_t slot = slot_of(race.host, 2);
    const std::int32_t client_x = x_at(race.host, 2, slot);
    const HiddenMove& move = host_alone(race);
    const std::uint32_t turn = move.turn;
    const std::uint32_t check = move.commits.at(0).value().check;
    const HiddenSalt salt{4, 5, 6};
    const std::vector<std::uint8_t> walk = walk_right();
    const std::vector<std::uint8_t> junk{1, 2, 3};
    // 0: bytes that hold no script, of the digest committed to; 1: a script
    // of another digest; 2: fewer bytes than a salt; 3: a piece out of its
    // place; 4: the script committed to.
    const int sent = GENERATE(0, 1, 2, 3, 4);
    CAPTURE(sent);
    const std::vector<std::uint8_t>& script = sent == 0 ? junk : walk;
    const protocol::Sha256 digest = script_digest(turn, 1, salt, sent == 1 ? junk : script);
    std::vector<std::uint8_t> reveal = shown(salt, script);
    if (sent == 2) {
        reveal.resize(HIDDEN_SALT_BYTES - 1);
    }

    // The reveal in one piece, then again: once taken or refused, a reveal
    // is heard no more.
    const std::uint32_t offset = sent == 3 ? 1 : 0;
    send_each(race, std::array{client_hidden(HIDDEN_COMMIT, turn, commit_rest(check, digest)),
                               client_hidden(HIDDEN_REVEAL, turn, reveal_rest(offset, reveal.size(), reveal)),
                               client_hidden(HIDDEN_REVEAL, turn, reveal_rest(0, reveal.size(), reveal))});
    host_frames(race, 20);

    for (int frame = 0; frame < 1000 && race.host.engine->hidden_playback(); ++frame) {
        race.host.frame();
        race.host.session->service();
        race.client.session->service();
    }

    REQUIRE_FALSE(race.host.engine->hidden_move().has_value());
    CHECK_FALSE(race.host.engine->hidden_playback());
    CHECK(race.host.engine->network_waits().held_frames == 0);
    const bool taken = sent == 4;
    CHECK(verdict_heard(race) == HiddenVerdict{.taken = taken ? 0b11U : 0b01U, .gone = 0});
    CHECK((x_at(race.host, 2, slot) > client_x) == taken);
    CHECK(race.host.session->inbound(1).empty());

    // A blob of the move that comes once it is over is passed over.
    send_each(race, std::array{client_hidden(HIDDEN_REVEAL, turn, reveal_rest(0, reveal.size(), reveal))});
    race.host.frame();
    CHECK(race.host.session->inbound(1).empty());
}

TEST_CASE("in a hidden move the host passes over blobs not of the move or out of their place", "[network][realtime]") {
    Race race(hide);
    race.until_racing();
    const HiddenMove& move = host_alone(race);
    const std::uint32_t turn = move.turn;
    const std::uint32_t check = move.commits.at(0).value().check;
    const HiddenSalt salt{7};
    const std::vector<std::uint8_t> walk = walk_right();
    const std::vector<std::uint8_t> reveal = shown(salt, walk);
    const std::vector<std::uint8_t> commit = commit_rest(check, script_digest(turn, 1, salt, walk));
    const std::vector<std::uint8_t> other = commit_rest(check, protocol::Sha256{});
    const std::vector<std::uint8_t> kind_after{std::uint8_t{HIDDEN_SIT + 1}, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    std::vector<std::uint8_t> client_sit;
    append_word(client_sit, 0b10);
    send_each(race,
              std::array{// A commit of a move before it.
                         client_hidden(HIDDEN_COMMIT, turn - 1, other),
                         // A client's verdict and word that it sits the move
                         // out, and a reveal before its commit.
                         client_hidden(HIDDEN_VERDICT, turn, verdict_rest(0, 0b11)),
                         client_hidden(HIDDEN_SIT, turn, client_sit),
                         client_hidden(HIDDEN_REVEAL, turn, reveal_rest(0, reveal.size(), reveal)),
                         // A commit too short, and a blob of a kind past the
                         // move's: reports.
                         client_hidden(HIDDEN_COMMIT, turn, std::span(commit).first(4)), client_bytes(kind_after),
                         // The commit, then a second, and the reveal.
                         client_hidden(HIDDEN_COMMIT, turn, commit), client_hidden(HIDDEN_COMMIT, turn, other),
                         client_hidden(HIDDEN_REVEAL, turn, reveal_rest(0, reveal.size(), reveal)),
                         // A move's to come waits.
                         client_hidden(HIDDEN_COMMIT, turn + 100, other)});
    host_frames(race, 20);

    REQUIRE_FALSE(race.host.engine->hidden_move().has_value());
    CHECK(verdict_heard(race) == HiddenVerdict{.taken = 0b11, .gone = 0});
    CHECK(race.host.session->inbound(1).count() == 1);
}

TEST_CASE("in a hidden move the host hears no commit of a player with no team in it", "[network][realtime]") {
    // Both teams are the host's.
    Race race([](sim::MatchState& state) {
        hide(state);
        state.data.teams.teams.at(1).player = 0;
        state.settings.roster.at(1).player = 0;
    });
    race.until_racing();
    const HiddenMove& move = host_alone(race);
    const std::uint32_t turn = move.turn;
    const std::uint32_t check = move.commits.at(0).value().check;
    const std::vector<std::uint8_t> walk = walk_right();
    const std::vector<std::uint8_t> reveal = shown(HiddenSalt{}, walk);
    send_each(race, std::array{client_hidden(HIDDEN_COMMIT, turn, commit_rest(check, script_digest(turn, 1, {}, walk))),
                               client_hidden(HIDDEN_REVEAL, turn, reveal_rest(0, reveal.size(), reveal))});
    host_frames(race, 20);

    REQUIRE_FALSE(race.host.engine->hidden_move().has_value());
    CHECK(verdict_heard(race) == HiddenVerdict{.taken = 0b01, .gone = 0});
}

TEST_CASE("in a hidden move a commit whose checksum is not the host's is reported, and its player dropped",
          "[network][realtime]") {
    Race race(hide);
    race.until_racing();
    const HiddenMove& move = host_alone(race);
    const std::uint32_t turn = move.turn;
    const std::uint32_t check = move.commits.at(0).value().check;
    send_each(race, std::array{client_hidden(HIDDEN_COMMIT, turn, commit_rest(check ^ 1, protocol::Sha256{}))});
    host_frames(race, 20);

    // The verdict takes no script of the client's: its team waits for it,
    // its worm standing.
    REQUIRE_FALSE(race.host.engine->hidden_move().has_value());
    CHECK_FALSE(race.host.session->playing(1));
    CHECK(race.host.engine->match().data.teams.teams.at(1).eliminated == 0);
}

TEST_CASE("in a hidden move a key at the front of a peer's queue holds its commit back until the deadline",
          "[network][realtime]") {
    Race race(hide);
    race.until_racing();
    const HiddenMove& move = host_alone(race);
    const std::uint32_t turn = move.turn;
    const std::uint32_t check = move.commits.at(0).value().check;
    const std::vector<std::uint8_t> walk = walk_right();
    const std::vector<std::uint8_t> reveal = shown(HiddenSalt{}, walk);
    send_each(race, std::array{sim::Command{.id = sim::MessageId::WALK_RIGHT, .payload = {2}, .size = 4},
                               client_hidden(HIDDEN_COMMIT, turn, commit_rest(check, script_digest(turn, 1, {}, walk))),
                               client_hidden(HIDDEN_REVEAL, turn, reveal_rest(0, reveal.size(), reveal))});
    host_frames(race, HIDDEN_DEADLINE - 1);
    REQUIRE(race.host.engine->hidden_move().has_value());
    CHECK_FALSE(verdict_heard(race).has_value());

    host_frames(race, 20);
    REQUIRE_FALSE(race.host.engine->hidden_move().has_value());
    CHECK(verdict_heard(race) == HiddenVerdict{.taken = 0b01, .gone = 0});
    CHECK(race.host.session->inbound(1).count() == 3);
}

namespace {

// The frames of the move gone by.
std::uint32_t aim_frame(const sim::MatchState& match) {
    const std::int32_t left = match.objects.get<sim::Manager>(match.objects.root()).turn.turn_time_left_ms;
    return static_cast<std::uint32_t>((1000 * match.settings.turn_seconds) - left) / sim::FRAME_MS;
}

}  // namespace

namespace {

// The move and shoot mode on each machine, its move two seconds, and
// bazookas for every alliance.
void kind_b(sim::MatchState& state) {
    sim::enable_realtime(state, sim::RealtimeRule{.mode = sim::RealtimeMode::MOVE_AND_SHOOT, .finish = {}});
    state.settings.turn_seconds = 2;

    for (sim::AllianceInventory& inventory : state.data.teams.inventories) {
        inventory.counts.at(static_cast<std::size_t>(std::to_underlying(wh::ids::Weapon::BAZOOKA))) = 10;
    }
}

// Team `team`'s keys in the move: the bazooka, the aim raised, the fire key
// pressed and let go on the move's frames given, and the walk after.
std::function<std::vector<sim::Command>(const sim::MatchState&)> shooter(std::int32_t team, sim::MessageId walk,
                                                                         std::uint32_t press, std::uint32_t release) {
    return [=](const sim::MatchState& match) -> std::vector<sim::Command> {
        if (!sim::realtime_plays(match, static_cast<std::uint32_t>(team))) {
            return {};
        }

        const auto key = [&](sim::MessageId id) { return sim::Command{.id = id, .payload = {team}, .size = 4}; };
        const std::uint32_t frame = aim_frame(match);
        if (frame == 0) {
            constexpr std::int32_t BAZOOKA = std::to_underlying(wh::ids::Weapon::BAZOOKA);
            const auto worm =
                static_cast<std::int32_t>(match.data.teams.teams.at(static_cast<std::size_t>(team - 1)).active_worm);
            return {sim::Command{.id = sim::MessageId::SELECT_WEAPON, .payload = {team, worm, BAZOOKA, 1}, .size = 16}};
        }

        if (frame == press) {
            return {key(sim::MessageId::FIRE)};
        }

        if (frame == release) {
            return {key(sim::MessageId::FIRE_RELEASED)};
        }

        return {key(frame < press ? sim::MessageId::AIM_UP : walk)};
    };
}

// The bazookas left to every alliance in the match.
std::int32_t bazookas(const sim::MatchState& match) {
    std::int32_t count = 0;

    for (const sim::AllianceInventory& inventory : match.data.teams.inventories) {
        count += inventory.counts.at(static_cast<std::size_t>(std::to_underlying(wh::ids::Weapon::BAZOOKA)));
    }

    return count;
}

}  // namespace

TEST_CASE(
    "in kind B's turn over a slow wire each machine moves and shoots alone, and the merged run fires every shot, "
    "and the machines agree",
    "[network][realtime]") {
    Finals finals;
    // The most teams with a shot under way at once in a step told final.
    std::array<std::size_t, 2> most_busy{};
    Race race(kind_b, [&](EngineOptions& options) {
        keep_finals(options, finals);
        options.step_final = [&, kept = options.step_final](const sim::MatchState& after,
                                                            std::span<const sim::MatchEvent> events) {
            kept(after, events);
            std::size_t busy = 0;

            for (const auto& node : after.objects) {
                const auto* const team = std::get_if<sim::Team>(&node.kind);
                busy += team != nullptr && team->block.busy != 0 ? 1 : 0;
            }

            std::size_t& most = most_busy.at(static_cast<std::size_t>(after.settings.local_player));
            most = std::max(most, busy);
        };
    });
    race.host.keys.instead = shooter(1, sim::MessageId::WALK_LEFT, 20, 35);
    race.client.keys.instead = shooter(2, sim::MessageId::WALK_RIGHT, 25, 35);
    race.until_racing();
    slow(race, 12);
    const std::uint32_t start = race.host.frames();
    const std::int32_t stock = bazookas(race.host.engine->confirmed_match());

    // Each copy moves and shoots alone: one bazooka is used, its own team's,
    // whose retreat begins; the other team's does not.
    std::array<std::array<bool, 2>, 2> retreated{};
    const auto note_retreats = [&](const Racer& racer, std::size_t player) {
        const sim::MatchState& copy = racer.engine->match();
        if (!sim::realtime_turn(copy)) {
            return;
        }

        for (std::size_t team = 0; team < 2; ++team) {
            const bool begun = copy.realtime.value().retreats.at(team).stage != sim::RetreatStage::NONE;
            retreated.at(player).at(team) = retreated.at(player).at(team) || begun;
        }
    };

    for (int frame = 0; frame < 1000 && !(moved(race.host) && moved(race.client)); ++frame) {
        race.frame();
        note_retreats(race.host, 0);
        note_retreats(race.client, 1);
    }

    REQUIRE(moved(race.host));
    REQUIRE(moved(race.client));
    const sim::MatchState& host_copy = race.host.engine->match();
    const sim::MatchState& client_copy = race.client.engine->match();
    CHECK(bazookas(host_copy) == stock - 1);
    CHECK(bazookas(client_copy) == stock - 1);
    CHECK(retreated == std::array<std::array<bool, 2>, 2>{{{true, false}, {false, true}}});
    CHECK(most_busy == std::array<std::size_t, 2>{});

    // With the verdict both take the merged run: both shots fly at once.
    // The turn ends on both, and every step told final agrees.
    for (int frame = 0;
         frame < 3000 && !(race.host.engine->confirmed_match().data.frame.turn_team == 0 &&
                           race.client.engine->confirmed_match().data.frame.turn_team == 0 && most_busy.at(0) > 0);
         ++frame) {
        race.frame();
    }

    CHECK(most_busy.at(0) == 2);
    CHECK(most_busy.at(1) == 2);
    CHECK(bazookas(race.host.engine->confirmed_match()) == stock - 2);
    CHECK(bazookas(race.client.engine->confirmed_match()) == stock - 2);
    CHECK(race.host.engine->confirmed_match().data.frame.turn_team == 0);
    CHECK(race.client.engine->confirmed_match().data.frame.turn_team == 0);
    CHECK(finals_compared(finals, start) > 100);
    CHECK(race.host.engine->unported().empty());
    CHECK(race.client.engine->unported().empty());
}

TEST_CASE("in kind B's turn a machine with no team in it watches the host's shot, and agrees", "[network][realtime]") {
    // Both teams are the host's; its first team shoots.
    Finals finals;
    Race race(
        [](sim::MatchState& state) {
            kind_b(state);
            state.data.teams.teams.at(1).player = 0;
            state.settings.roster.at(1).player = 0;
        },
        [&](EngineOptions& options) { keep_finals(options, finals); });
    race.host.keys.instead = shooter(1, sim::MessageId::WALK_LEFT, 20, 35);
    race.client.keys.instead = [](const sim::MatchState& /*match*/) { return std::vector<sim::Command>{}; };
    race.until_racing();
    slow(race, 12);
    const std::uint32_t start = race.host.frames();
    const std::int32_t stock = bazookas(race.host.engine->confirmed_match());

    // In every hidden part of the turn the client's copy plays no one: it
    // has no script, and nothing to commit to or show.
    std::size_t watched = 0;
    const auto turn_over = [&](const Racer& racer) {
        const sim::MatchState& match = racer.engine->confirmed_match();
        return bazookas(match) < stock && match.data.frame.turn_team == 0;
    };

    for (int frame = 0; frame < 6000 && !(turn_over(race.host) && turn_over(race.client)); ++frame) {
        race.frame();

        if (const std::optional<HiddenMove>& move = race.client.engine->hidden_move(); move.has_value()) {
            CHECK(move->players == 0b01U);
            CHECK_FALSE(move->commits.at(1).has_value());
            CHECK(move->reveal.empty());
            ++watched;
        }
    }

    // The host's shot is in the merged run on both, and every step told
    // final agrees.
    CHECK(watched > 0);
    CHECK(bazookas(race.host.engine->confirmed_match()) == stock - 1);
    CHECK(bazookas(race.client.engine->confirmed_match()) == stock - 1);
    CHECK(race.client.engine->confirmed_match().data.frame.turn_team == 0);
    CHECK(finals_compared(finals, start) > 100);
    CHECK(race.host.engine->unported().empty());
    CHECK(race.client.engine->unported().empty());
}

namespace {

// The host keeps its steps for a player who rejoins.
void keeps_steps(EngineOptions& options) { options.keeps_steps = true; }

// Frames of the host's alone, its session serviced, until `done`.
void host_until(Race& race, const std::function<bool()>& done) {
    for (int frame = 0; frame < 3000 && !done(); ++frame) {
        race.host.frame();
        race.host.session->service();
    }

    REQUIRE(done());
}

// The host is at the start of a turn's move, before its verdict, with the
// client gone.
bool client_gone_at_move(const Race& race) {
    const std::optional<HiddenMove>& move = race.host.engine->hidden_move();
    return race.host.session->status(1) == session::PeerStatus::GONE && move.has_value() && !move->verdict;
}

}  // namespace

TEST_CASE("a player gone comes back at a turn's move, watches it, and plays on, every machine agreeing",
          "[network][realtime][rejoin]") {
    Finals finals;
    const Tune host_tune = [&](EngineOptions& options) {
        keep_finals(options, finals);
        keeps_steps(options);
    };
    const Tune client_tune = [&](EngineOptions& options) { keep_finals(options, finals); };
    // The new connection outlives the host's session, which comes to hold it.
    Wire again;
    Race race(hide, host_tune, client_tune);
    race.until_racing();

    // Both play the first turn's move through.
    for (int frame = 0; frame < 1000 && !race.client.engine->hidden_move().has_value(); ++frame) {
        race.frame();
    }

    REQUIRE(race.client.engine->hidden_move().has_value());
    const std::uint32_t first = race.client.engine->hidden_move().value().turn;

    for (int frame = 0; frame < 1000 && race.client.engine->hidden_move().has_value(); ++frame) {
        race.frame();
    }

    REQUIRE_FALSE(race.client.engine->hidden_move().has_value());

    // The client's connection is lost; the host plays on alone into the
    // next turn's move.
    race.wire.host_end.state = 0;
    host_until(race, [&] { return client_gone_at_move(race); });
    const std::uint32_t turn = race.host.engine->hidden_move().value().turn;
    const std::uint32_t start = (*race.host.engine->hidden_move().value().base).data.frame.frame;
    CHECK(turn > first);
    const std::array<std::uint32_t, 2> slots{slot_of(race.host, 1), slot_of(race.host, 2)};
    CHECK(race.host.engine->match().data.teams.teams.at(1).eliminated == 0);

    // It comes back on a new connection: the host takes it back, and every
    // machine hears it sits the move out.
    const std::optional<RejoinPoint> point = race.host.engine->take_back(1, again.host_end);
    REQUIRE(point.has_value());
    CHECK(race.host.session->playing(1));
    CHECK(race.host.engine->hidden_move().value().sitting == 0b10U);
    CHECK(point.value().move.turn == turn);
    CHECK(point.value().steps == race.host.engine->kept_steps());
    CHECK_FALSE(race.host.engine->take_back(1, again.host_end).has_value());

    // Its new machine takes the host's steps again, as the point's bytes
    // carry them: its match is the host's shared match at the move's start,
    // and every step it took agrees.
    const std::optional<RejoinPoint> carried = rejoin_point_of(rejoin_point_bytes(point.value()));
    REQUIRE(carried.has_value());
    CHECK(carried.value().steps == point.value().steps);
    const Tune back_tune = [&](EngineOptions& options) {
        client_tune(options);
        options.records = true;
    };
    Racer back(1, again.client_end, sim::MessageId::WALK_RIGHT, hide, back_tune, carried.value());
    CHECK(back.frames() == start);
    CHECK(sim::match_checksum(back.engine->match()) == sim::match_checksum(race.host.engine->confirmed_match()));
    REQUIRE(back.engine->hidden_move().has_value());
    CHECK(back.engine->hidden_move().value().over);
    CHECK(back.engine->hidden_move().value().sitting == 0b10U);
    CHECK(back.engine->kept_steps().empty());
    // It records the match from its start, every command the steps taken
    // again delivered.
    const std::size_t delivered =
        std::accumulate(point.value().steps.begin(), point.value().steps.end(), std::size_t{0},
                        [](std::size_t sum, const KeptStep& step) { return sum + step.commands.size(); });
    CHECK(back.engine->take_recorded().size() == delivered);
    const std::int32_t client_x = x_at(back, 2, slots.at(1));

    // Both play on: the move, in which the client's worm stands, then the
    // next turn's, in which it walks again.
    const auto frame = [&] {
        ++again.host_end.clock;
        ++again.client_end.clock;
        race.host.frame();
        back.frame();
        race.host.session->service();
        back.session->service();
    };

    for (int step = 0; step < 1000 && (back.engine->hidden_move().has_value() || back.engine->hidden_playback());
         ++step) {
        frame();
    }

    REQUIRE_FALSE(back.engine->hidden_move().has_value());
    CHECK(x_at(back, 2, slots.at(1)) == client_x);
    CHECK(x_at(race.host, 2, slots.at(1)) == client_x);

    for (int step = 0; step < 3000 && !back.engine->hidden_move().has_value(); ++step) {
        frame();
    }

    REQUIRE(back.engine->hidden_move().has_value());
    const std::uint32_t next_slot = slot_of(back, 2);
    const std::int32_t next_x = x_at(back, 2, next_slot);

    for (int step = 0; step < 1000 && (back.engine->hidden_move().has_value() || back.engine->hidden_playback());
         ++step) {
        frame();
    }

    REQUIRE_FALSE(back.engine->hidden_move().has_value());
    CHECK_FALSE(back.engine->hidden_playback());
    CHECK(x_at(back, 2, next_slot) > next_x);
    CHECK(x_at(race.host, 2, next_slot) == x_at(back, 2, next_slot));
    CHECK(race.host.engine->match().data.teams.teams.at(1).eliminated == 0);
    CHECK(finals_compared(finals, 0) > 200);
    CHECK(race.host.engine->unported().empty());
    CHECK(back.engine->unported().empty());
}

TEST_CASE("a player is taken back only by a host keeping its steps, gone, at a turn's move before its verdict",
          "[network][realtime][rejoin]") {
    Wire again;

    SECTION("an engine with no session") {
        sim::MatchState state = online_start(0);
        const std::uint32_t checksum = sim::match_checksum(state);
        Engine offline(std::move(state), checksum);
        CHECK_FALSE(offline.take_back(1, again.host_end).has_value());
    }

    SECTION("a host keeping no steps") {
        Race race(hide);
        race.until_racing();
        race.wire.host_end.state = 0;
        host_until(race, [&] { return client_gone_at_move(race); });
        CHECK_FALSE(race.host.engine->take_back(1, again.host_end).has_value());
    }

    SECTION("a client, and a player not gone") {
        Race race(hide, keeps_steps);
        race.until_racing();
        race.frame();
        REQUIRE(race.host.engine->hidden_move().has_value());
        CHECK_FALSE(race.client.engine->take_back(0, again.host_end).has_value());
        CHECK_FALSE(race.host.engine->take_back(1, again.host_end).has_value());
        CHECK_FALSE(race.host.engine->take_back(2, again.host_end).has_value());
    }

    SECTION("outside a move, and after its verdict") {
        Race race(hide, keeps_steps);
        race.until_racing();
        race.wire.host_end.state = 0;
        host_until(race, [&] { return race.host.session->status(1) == session::PeerStatus::GONE; });
        host_until(race, [&] {
            const std::optional<HiddenMove>& move = race.host.engine->hidden_move();
            return move.has_value() && move->verdict.has_value();
        });
        CHECK_FALSE(race.host.engine->take_back(1, again.host_end).has_value());
        host_until(race, [&] { return !race.host.engine->hidden_move().has_value(); });
        CHECK_FALSE(race.host.engine->take_back(1, again.host_end).has_value());
    }
}

TEST_CASE("in a hidden move a player who reported its quit is gone at once, its team surrendering",
          "[network][realtime][rejoin]") {
    Race race(hide);
    race.until_racing();
    race.frame();
    REQUIRE(race.host.engine->hidden_move().has_value());
    // A report of another kind first.
    send_by_hand(race, std::array{sim::Command{.id = sim::MessageId::TEAM_STATUS, .payload = {1, 2}, .size = 8},
                                  sim::Command{.id = sim::MessageId::TEAM_STATUS, .payload = {1, 1}, .size = 8}});
    race.wire.host_end.state = 0;
    host_until(race, [&] { return !race.host.engine->hidden_move().has_value(); });
    CHECK(race.host.engine->match().data.teams.teams.at(1).eliminated == 1);
}

TEST_CASE("a machine rejoining takes the kept steps as they come, one with no frame too, recording none",
          "[network][realtime][rejoin]") {
    sim::MatchState start = online_start(1);
    race(start);
    hide(start);
    const std::int32_t version = start.settings.logic_version;
    Wire wire;
    auto setup = session::Setup::make(
        {.peers = 2,
         .local = 1,
         .logic_version = version,
         .peer_versions = std::vector<std::int32_t>(2, version),
         .rejoining = session::Rejoining{.expected = {1, 1},
                                         .statuses = {session::PeerStatus::PLAYING, session::PeerStatus::PLAYING}}},
        {&wire.client_end});
    REQUIRE(setup.has_value());
    session::Session session(std::move(setup).value());
    NoInput keys;
    sim::LocalInput no_frame;
    no_frame.ends_after = 0U;
    RejoinPoint point;
    point.steps = {KeptStep{.commands = {{.id = sim::MessageId::FRAME}}, .input = {}},
                   KeptStep{.commands = {{.id = sim::MessageId::FRAME}}, .input = no_frame}};
    const std::uint32_t frame = start.data.frame.frame;
    EngineOptions options;
    options.records = false;
    const std::unique_ptr<Engine> engine = Engine::rejoin(std::move(start), point, std::move(options), session, keys);
    CHECK(engine->match().data.frame.frame == frame + 1);
    CHECK(engine->take_recorded().empty());
    REQUIRE(engine->hidden_move().has_value());
    CHECK(engine->hidden_move().value().over);
    CHECK(engine->hidden_move().value().inputs.size() == 1);
}

TEST_CASE("in a hidden move with no script taken the host plays the empty turn through", "[network][realtime]") {
    // Both teams belong to the client; the host has no team to commit.
    Race race(
        [](sim::MatchState& state) {
            hide(state);
            state.data.teams.teams.at(0).player = 1;
            state.settings.roster.at(0).player = 1;
        },
        [](EngineOptions& options) { options.tick_messages = false; });
    race.until_racing();
    const std::uint32_t start = race.host.frames();

    bool started = false;

    for (int frame = 0; frame < 1000; ++frame) {
        race.host.frame();
        race.host.session->service();
        started = started || race.host.engine->hidden_move().has_value();

        if (started && !race.host.engine->hidden_move().has_value() && !race.host.engine->hidden_playback()) {
            break;
        }
    }

    REQUIRE(started);
    REQUIRE_FALSE(race.host.engine->hidden_move().has_value());
    CHECK_FALSE(race.host.engine->hidden_playback());
    CHECK(race.host.frames() >= start + 90U);
    CHECK(race.host.engine->match().data.frame.turn_team == 0);
    CHECK(race.host.engine->unported().empty());
}

TEST_CASE("in a move and shoot turn a machine commits once its team retires and the merged turn ends before the clock",
          "[network][realtime]") {
    Finals finals;
    Race race(
        [](sim::MatchState& state) {
            kind_b(state);
            state.settings.turn_seconds = 10;
        },
        [&](EngineOptions& options) { keep_finals(options, finals); });
    race.host.keys.instead = shooter(1, sim::MessageId::WALK_LEFT, 20, 35);
    race.client.keys.instead = shooter(2, sim::MessageId::WALK_RIGHT, 25, 35);
    race.until_racing();
    const std::uint32_t start = race.host.frames();
    const std::int32_t stock = bazookas(race.host.engine->confirmed_match());

    for (int frame = 0; frame < 1000 && !(moved(race.host) && moved(race.client)); ++frame) {
        race.frame();
    }

    REQUIRE(moved(race.host));
    REQUIRE(moved(race.client));
    const HiddenMove& host_move = race.host.engine->hidden_move().value();
    const HiddenMove& client_move = race.client.engine->hidden_move().value();
    CHECK(host_move.turn == client_move.turn);
    CHECK(host_move.commits.at(0).has_value());
    CHECK(client_move.commits.at(1).has_value());
    CHECK(host_move.own.size() < 400U);
    CHECK(client_move.own.size() < 400U);

    for (int frame = 0;
         frame < 2000 && (race.host.engine->hidden_move().has_value() || race.host.engine->hidden_playback() ||
                          race.client.engine->hidden_move().has_value() || race.client.engine->hidden_playback());
         ++frame) {
        race.frame();
    }

    CHECK_FALSE(race.host.engine->hidden_playback());
    CHECK_FALSE(race.client.engine->hidden_playback());
    CHECK(race.host.engine->confirmed_match().data.frame.turn_team == 0);
    CHECK(race.client.engine->confirmed_match().data.frame.turn_team == 0);
    CHECK(race.host.frames() < start + 500U);
    CHECK(race.client.frames() < start + 500U);
    CHECK(bazookas(race.host.engine->confirmed_match()) == stock - 2);
    CHECK(bazookas(race.client.engine->confirmed_match()) == stock - 2);
    CHECK(finals_compared(finals, start) > 100U);
}

TEST_CASE("in a race turn both machines walk hidden, merged playback plays each step and the clock ends the turn",
          "[network][realtime]") {
    Finals finals;
    Race race(
        [](sim::MatchState& state) {
            sim::enable_realtime(state, sim::RealtimeRule{.mode = sim::RealtimeMode::RACE, .finish = {}});
            state.settings.turn_seconds = 2;
        },
        [&](EngineOptions& options) { keep_finals(options, finals); });
    race.until_racing();
    const std::uint32_t start = race.host.frames();
    const std::uint32_t host_slot = slot_of(race.host, 1);
    const std::uint32_t client_slot = slot_of(race.host, 2);
    const std::int32_t host_x = x_at(race.host, 1, host_slot);
    const std::int32_t client_x = x_at(race.host, 2, client_slot);

    for (int frame = 0; frame < 1000 && !(moved(race.host) && moved(race.client)); ++frame) {
        race.frame();
    }

    REQUIRE(moved(race.host));
    REQUIRE(moved(race.client));
    const std::size_t script_size = race.host.engine->hidden_move().value().own.size();
    CHECK(script_size >= 90U);
    CHECK(script_size <= 110U);
    CHECK(x_at(race.host, 1, host_slot) < host_x);
    CHECK(x_at(race.client, 2, client_slot) > client_x);

    std::size_t playing_frames = 0;

    for (int frame = 0;
         frame < 1000 && (race.host.engine->hidden_move().has_value() || race.host.engine->hidden_playback() ||
                          race.client.engine->hidden_move().has_value() || race.client.engine->hidden_playback());
         ++frame) {
        race.frame();

        if (race.host.engine->hidden_playback() || race.client.engine->hidden_playback()) {
            ++playing_frames;
        }
    }

    CHECK(playing_frames >= script_size - 2U);
    CHECK_FALSE(race.host.engine->hidden_playback());
    CHECK_FALSE(race.client.engine->hidden_playback());
    CHECK(race.host.engine->confirmed_match().data.frame.turn_team == 0);
    CHECK(race.client.engine->confirmed_match().data.frame.turn_team == 0);
    CHECK(x_at(race.host, 1, host_slot) < host_x);
    CHECK(x_at(race.host, 2, client_slot) > client_x);
    CHECK(finals_compared(finals, start) >= script_size - 2U);
}

TEST_CASE("the host waits for a late hidden script when the shared turn clock has not ended", "[network][realtime]") {
    Finals finals;
    Race race(
        [](sim::MatchState& state) {
            kind_b(state);
            state.settings.turn_seconds = 20;
        },
        [&](EngineOptions& options) { keep_finals(options, finals); });
    race.host.keys.instead = shooter(1, sim::MessageId::WALK_LEFT, 20, 35);
    race.client.keys.instead = [](const sim::MatchState& match) -> std::vector<sim::Command> {
        if (!sim::realtime_plays(match, 2)) {
            return {};
        }

        const std::uint32_t frame = aim_frame(match);
        if (frame < 900U) {
            return {};
        }

        const auto key = [](sim::MessageId id) { return sim::Command{.id = id, .payload = {2}, .size = 4}; };
        const std::uint32_t at = frame - 900U;
        if (at == 0U) {
            constexpr std::int32_t BAZOOKA = std::to_underlying(wh::ids::Weapon::BAZOOKA);
            return {sim::Command{.id = sim::MessageId::SELECT_WEAPON, .payload = {2, 1, BAZOOKA, 1}, .size = 16}};
        }

        if (at == 20U) {
            return {key(sim::MessageId::FIRE)};
        }

        if (at == 35U) {
            return {key(sim::MessageId::FIRE_RELEASED)};
        }

        return {key(at < 20U ? sim::MessageId::AIM_UP : sim::MessageId::WALK_RIGHT)};
    };
    race.until_racing();
    const std::uint32_t start = race.host.frames();
    const std::int32_t stock = bazookas(race.host.engine->confirmed_match());

    for (int frame = 0; frame < 2000 && !(moved(race.host) && moved(race.client)); ++frame) {
        race.frame();
    }

    REQUIRE(moved(race.host));
    REQUIRE(moved(race.client));
    const std::size_t host_own = race.host.engine->hidden_move().value().own.size();
    const std::size_t client_own = race.client.engine->hidden_move().value().own.size();
    CHECK(host_own < 500U);
    CHECK(client_own >= 900U);

    for (int frame = 0;
         frame < 4000 && (race.host.engine->hidden_move().has_value() || race.host.engine->hidden_playback() ||
                          race.client.engine->hidden_move().has_value() || race.client.engine->hidden_playback());
         ++frame) {
        race.frame();
    }

    CHECK_FALSE(race.host.engine->hidden_playback());
    CHECK_FALSE(race.client.engine->hidden_playback());
    CHECK(bazookas(race.host.engine->confirmed_match()) == stock - 2);
    CHECK(bazookas(race.client.engine->confirmed_match()) == stock - 2);
    CHECK(race.host.engine->confirmed_match().data.frame.turn_team == 0);
    CHECK(race.client.engine->confirmed_match().data.frame.turn_team == 0);
    CHECK(finals_compared(finals, start) > 500U);
}

TEST_CASE("a hidden merged replay keeps captured display ticks and drops held ticks", "[network][realtime]") {
    std::array<std::map<std::uint32_t, std::uint32_t>, 2> ticks;
    Race race(hide, [&](EngineOptions& options) {
        options.after_step = [&](const sim::MatchState& match, const TakenStep& step) {
            ticks[static_cast<std::size_t>(match.settings.local_player)][match.data.frame.frame] =
                static_cast<std::uint32_t>(std::max(step.input.display_ticks, 0));
        };
    });
    race.until_racing();
    // The start's frames came before any display ticks; only the move's frames count.
    ticks = {};
    const auto tick_twice = [&] {
        for (int tick = 0; tick < 2; ++tick) {
            race.host.engine->display_tick();
            race.client.engine->display_tick();
        }
    };
    bool started = false;

    for (int frame = 0; frame < 2000; ++frame) {
        tick_twice();
        race.frame();
        started =
            started || race.host.engine->hidden_move().has_value() || race.client.engine->hidden_move().has_value();

        if (started && !race.host.engine->hidden_move().has_value() && !race.host.engine->hidden_playback() &&
            !race.client.engine->hidden_move().has_value() && !race.client.engine->hidden_playback()) {
            break;
        }
    }

    for (int frame = 0; frame < 10; ++frame) {
        tick_twice();
        race.frame();
    }

    REQUIRE(started);
    std::uint32_t most = 0;
    std::uint32_t least = 2U;

    for (const auto& per_player : ticks) {
        for (const auto& [frame, value] : per_player) {
            CAPTURE(frame, value);
            most = std::max(most, value);
            least = std::min(least, value);
        }
    }

    CHECK(most == 2U);
    CHECK(least == 2U);
}

TEST_CASE("the host waits through a Double Time extension for a late hidden script", "[network][realtime]") {
    Finals finals;
    Race race(
        [](sim::MatchState& state) {
            kind_b(state);
            state.settings.turn_seconds = 12;

            for (sim::AllianceInventory& inventory : state.data.teams.inventories) {
                inventory.counts.at(static_cast<std::size_t>(std::to_underlying(wh::ids::Weapon::DOUBLE_TIME))) = 1;
            }
        },
        [&](EngineOptions& options) { keep_finals(options, finals); });
    const auto timed_shooter = [](std::int32_t team, sim::MessageId walk, std::uint32_t wait) {
        return [=, first = std::optional<std::uint32_t>{}](
                   const sim::MatchState& match) mutable -> std::vector<sim::Command> {
            if (!sim::realtime_plays(match, static_cast<std::uint32_t>(team))) {
                return {};
            }

            if (!first) {
                first = match.data.frame.frame;
            }

            const std::uint32_t elapsed = match.data.frame.frame - *first;
            if (elapsed < wait) {
                return {};
            }

            const auto key = [team](sim::MessageId id) { return sim::Command{.id = id, .payload = {team}, .size = 4}; };
            const std::uint32_t at = elapsed - wait;
            if (at == 0U) {
                constexpr std::int32_t BAZOOKA = std::to_underlying(wh::ids::Weapon::BAZOOKA);
                return {
                    sim::Command{.id = sim::MessageId::SELECT_WEAPON, .payload = {team, 1, BAZOOKA, 1}, .size = 16}};
            }

            if (at == 20U) {
                return {key(sim::MessageId::FIRE)};
            }

            if (at == 35U) {
                return {key(sim::MessageId::FIRE_RELEASED)};
            }

            return {key(at < 20U ? sim::MessageId::AIM_UP : walk)};
        };
    };
    race.host.keys.instead = timed_shooter(1, sim::MessageId::WALK_LEFT, 0);
    race.client.keys.instead = timed_shooter(2, sim::MessageId::WALK_RIGHT, 1000);
    race.until_racing();
    const std::uint32_t start = race.host.frames();
    const std::int32_t stock = bazookas(race.host.engine->confirmed_match());

    for (int frame = 0; frame < 3000 && !(moved(race.host) && moved(race.client)); ++frame) {
        race.frame();
    }

    REQUIRE(moved(race.host));
    REQUIRE(moved(race.client));
    const std::size_t host_own = race.host.engine->hidden_move().value().own.size();
    const std::size_t client_own = race.client.engine->hidden_move().value().own.size();
    CHECK(host_own < 500U);
    CHECK(client_own >= 1000U);
    CHECK(client_own > 600U + static_cast<std::size_t>(HIDDEN_DEADLINE));

    for (int frame = 0;
         frame < 5000 && (race.host.engine->hidden_move().has_value() || race.host.engine->hidden_playback() ||
                          race.client.engine->hidden_move().has_value() || race.client.engine->hidden_playback());
         ++frame) {
        race.frame();
    }

    CHECK_FALSE(race.host.engine->hidden_playback());
    CHECK_FALSE(race.client.engine->hidden_playback());
    CHECK(bazookas(race.host.engine->confirmed_match()) == stock - 2);
    CHECK(bazookas(race.client.engine->confirmed_match()) == stock - 2);
    CHECK(race.host.engine->confirmed_match().data.frame.turn_team == 0);
    CHECK(race.client.engine->confirmed_match().data.frame.turn_team == 0);
    CHECK(finals_compared(finals, start) > 500U);
}

TEST_CASE("in a race turn with a finish both copies run hidden until the merged finish ends the turn",
          "[network][realtime]") {
    Race race([](sim::MatchState& state) {
        sim::FinishZone zone{};

        for (const auto& node : state.objects) {
            const auto* worm = std::get_if<sim::Worm>(&node.kind);
            if (worm != nullptr && !node.removed && worm->block.team == 1 && worm->block.slot == 1) {
                const std::int32_t x = worm->entity.block.x.whole();
                const std::int32_t y = worm->entity.block.y.whole();
                zone = sim::FinishZone{.left = x - 100, .top = y - 100, .right = x - 1, .bottom = y + 100};
                break;
            }
        }

        sim::enable_realtime(state, sim::RealtimeRule{.mode = sim::RealtimeMode::RACE, .finish = zone});
        state.settings.turn_seconds = 2;
    });
    race.until_racing();
    const std::uint32_t start = race.host.frames();

    for (int frame = 0; frame < 1000 && !(moved(race.host) && moved(race.client)); ++frame) {
        race.frame();
    }

    REQUIRE(moved(race.host));
    REQUIRE(moved(race.client));
    const std::size_t host_own = race.host.engine->hidden_move().value().own.size();
    const std::size_t client_own = race.client.engine->hidden_move().value().own.size();
    CHECK(host_own >= 90U);
    CHECK(client_own >= 90U);

    for (int frame = 0;
         frame < 1000 && (race.host.engine->hidden_move().has_value() || race.host.engine->hidden_playback() ||
                          race.client.engine->hidden_move().has_value() || race.client.engine->hidden_playback());
         ++frame) {
        race.frame();
    }

    CHECK_FALSE(race.host.engine->hidden_playback());
    CHECK_FALSE(race.client.engine->hidden_playback());
    CHECK(race.host.engine->confirmed_match().realtime.value().winner == 1u);
    CHECK(race.client.engine->confirmed_match().realtime.value().winner == 1u);
    CHECK(race.host.engine->confirmed_match().data.teams.teams[1].eliminated == 1);
    CHECK(race.client.engine->confirmed_match().data.teams.teams[1].eliminated == 1);
    CHECK(race.host.frames() < start + 100U);
}
