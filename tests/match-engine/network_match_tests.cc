// SPDX-License-Identifier: GPL-3.0-or-later
// The engine over a network (network.hh) on the start of a match the test
// sets up from a game folder it writes, made an online round of two
// machines: team 1 is the host's player's, team 2 the client's. Two engines
// joined by sessions over an in-memory wire play the same match; a host
// session the test drives gives one engine the commands WA.exe's host would
// send.
#include <wh/ids/weapon.hh>
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/playback.hh>
#include <wh/match_engine/recording.hh>
#include <wh/protocol/lzss.hh>
#include <wh/protocol/session/packet.hh>
#include <wh/protocol/session/session.hh>
#include <wh/protocol/wagame.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/sync_command.hh>
#include <wh/sim/state/manager.hh>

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
            peer->inbox.emplace_back(body.begin(), body.end());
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

// The match after one of its steps.
struct Seen {
    std::uint32_t frame = 0;
    std::uint32_t checksum = 0;
    std::array<bool, 2> standing{};  // the teams still in
    bool round_over = false;

    friend bool operator==(const Seen&, const Seen&) = default;
};

constexpr std::array<bool, 2> NO_TEAM{};

Seen seen(const sim::MatchState& match) {
    const auto& teams = match.data.teams.teams;
    const auto* const root = match.objects.find(match.objects.root());
    REQUIRE(root != nullptr);
    return {.frame = match.data.frame.frame,
            .checksum = sim::match_checksum(match),
            .standing = {teams.at(0).eliminated == 0, teams.at(1).eliminated == 0},
            .round_over = std::get<sim::Manager>(root->kind).turn.round_over != 0};
}

// Every step's, in their order. A step that a report ends early keeps the
// frame's number, so the number alone would not tell two steps apart.
using History = std::vector<Seen>;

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

            if (keeps_history) {
                history.push_back(seen(match));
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
    // Every step, from when a test asks for it.
    bool keeps_history = false;
    History history;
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

    // `commands` as one frame of another client's, relayed by the host.
    void relay(std::uint8_t slot, const std::vector<sim::Command>& commands) {
        std::deque<protocol::commands::Command> queue;

        for (const sim::Command& command : commands) {
            queue.push_back(wire_command(command));
        }

        inject(session::serialize_frame(queue, session::FRAME_CAPACITY, client.engine->match().settings.logic_version),
               true, 0, slot);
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

// The engine's checksum of the last sync point as command 8.
sim::Command sync_of(const Engine& engine) {
    return {.id = sim::MessageId::SYNC_CHECKSUM,
            .payload = {static_cast<std::int32_t>(engine.match().data.frame.frame),
                        static_cast<std::int32_t>(engine.sync_checksum())},
            .size = 8};
}

// The report of `player`'s missing checksum, as `local`'s machine makes it at
// the sync point: {local, 10 bytes: 4, the player, the machine's own frame and
// checksum}, filled up to whole words.
sim::Command missing_report(const Engine& engine, std::int32_t local, std::uint32_t player) {
    const std::uint32_t frame = engine.match().data.frame.frame;
    const std::uint32_t checksum = engine.sync_checksum();
    return {.id = sim::MessageId::BLOB,
            .payload = {local, 10, static_cast<std::int32_t>(4U | (player << 8U) | (frame << 16U)),
                        static_cast<std::int32_t>((frame >> 16U) | (checksum << 16U)),
                        static_cast<std::int32_t>(checksum >> 16U)},
            .size = 18};
}

std::vector<sim::MessageId> ids_of(std::span<const sim::Command> commands) {
    std::vector<sim::MessageId> ids;
    std::ranges::transform(commands, std::back_inserter(ids), &sim::Command::id);
    return ids;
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

sim::Command timing_report() { return {.id = sim::TimingReport::ID, .payload = {0x02020202, 30}, .size = 8}; }

sim::Command surrender(std::int32_t team) { return {.id = sim::MessageId::SURRENDER, .payload = {team}, .size = 4}; }

// `machine`'s frames with no more word from any other, until its round is
// over and its screen has faded.
void play_alone(Machine& machine) {
    constexpr int FRAMES_AT_MOST = 5000;

    for (int frame = 0; frame < FRAMES_AT_MOST && machine.engine->phase() != EnginePhase::STOPPED; ++frame) {
        machine.frame();
        machine.session->service();
    }

    REQUIRE(machine.engine->phase() == EnginePhase::STOPPED);
}

// The surrenders in a recording, each with its step's place among the steps.
std::vector<std::pair<std::ptrdiff_t, std::int32_t>> surrenders(std::span<const sim::Command> kept) {
    std::vector<std::pair<std::ptrdiff_t, std::int32_t>> found;
    std::ptrdiff_t step = 0;

    for (const sim::Command& command : kept) {
        if (command.id == sim::MessageId::FRAME) {
            ++step;
        } else if (command.id == sim::MessageId::SURRENDER) {
            found.emplace_back(step, command.payload.at(0));
        }
    }

    return found;
}

// `kept` played back as the recording `local`'s machine made of the match.
struct Replayed {
    Replayed(std::span<const sim::Command> kept, std::int8_t local, const Adjust& adjust = {}) {
        sim::MatchState state = online_start(local);

        if (adjust) {
            adjust(state);
        }

        state.setup.network = false;
        state.settings.plays_recording = true;
        state.settings.container_format = protocol::wagame::NEWEST_FORMAT;
        const std::uint32_t start = sim::match_checksum(state);
        std::vector<protocol::wagame::RecordedCommand> body;
        for (const sim::Command& command : kept) {
            body.push_back({.command = wire_command(command)});
        }

        result = play_back(state, body, start,
                           {.after_step = [this](const sim::MatchState& match) { history.push_back(seen(match)); }});
    }

    PlaybackResult result;
    History history;
};

// The first `steps` steps are the same in both.
void check_alike(const History& live, const History& replayed, std::size_t steps) {
    REQUIRE(live.size() >= steps);
    REQUIRE(replayed.size() >= steps);

    for (std::size_t step = 0; step < steps; ++step) {
        CAPTURE(step);
        CHECK(replayed[step] == live[step]);
    }
}

// A match still going on and its playback: the same steps, and as many.
void check_same(const History& live, const Replayed& replayed) {
    REQUIRE(replayed.result.finished);
    REQUIRE_FALSE(live.empty());
    CHECK_FALSE(live.back().round_over);
    CHECK(replayed.history.size() == live.size());
    check_alike(live, replayed.history, live.size());
}

// The step that finds the round over. From there each step is a frame of its
// own, the round stays over and the teams stay as they are.
std::size_t round_over_at(const History& history) {
    const auto over = std::ranges::find(history, true, &Seen::round_over);
    REQUIRE(over != history.end());

    for (auto step = std::next(over); step != history.end(); ++step) {
        CAPTURE(step->frame);
        CHECK(step->frame == std::prev(step)->frame + 1);
        CHECK(step->round_over);
        CHECK(step->standing == over->standing);
    }

    return static_cast<std::size_t>(std::distance(history.begin(), over));
}

// Both rounds reached their end and faded out. On the frame that finds the
// round over a match over a network waits for its peers, where a playback fades
// already: the match has one step more from there.
void check_ends(const History& live, const Replayed& replayed) {
    REQUIRE(replayed.result.finished);
    const std::size_t live_steps = live.size() - round_over_at(live);
    const std::size_t replayed_steps = replayed.history.size() - round_over_at(replayed.history);
    CHECK(live_steps == replayed_steps + 1);
}

// A match played to its end and its playback: the same steps, but for the
// match's last.
void check_same_to_the_end(const History& live, const Replayed& replayed) {
    check_ends(live, replayed);
    CHECK(live.size() == replayed.history.size() + 1);
    check_alike(live, replayed.history, replayed.history.size());
}

// With one team or none left, the next step lets the winners celebrate, or
// calls the draw. Either takes three seconds, and then the round is over.
constexpr std::size_t ROUND_END_STEPS = 1 + 3 * sim::FRAMES_A_SECOND;

// A surrender is shown before that: its line, faded in, held for a second and
// faded out, and then the team's bar falling out of the standings.
constexpr std::size_t SURRENDER_LINE_STEPS = 60;
constexpr std::size_t BAR_FALL_STEPS = 91;

// `live`, of a client that lost its host, and its playback are the same until
// only `team` stands. There the team surrenders, which isn't recorded: the match
// goes on with no team to a draw, and in the playback this one wins.
void check_parted(const History& live, const Replayed& replayed, std::size_t team) {
    check_ends(live, replayed);
    const auto surrendered = std::ranges::find(live, NO_TEAM, &Seen::standing);
    REQUIRE(surrendered != live.end());
    const auto parted = static_cast<std::size_t>(std::distance(live.begin(), surrendered));
    REQUIRE(parted > 0);
    check_alike(live, replayed.history, parted);

    std::array<bool, 2> alone{};
    alone.at(team) = true;
    CHECK(live[parted - 1].standing == alone);

    CHECK(round_over_at(replayed.history) == parted + ROUND_END_STEPS);
    CHECK(round_over_at(live) == parted + SURRENDER_LINE_STEPS + BAR_FALL_STEPS + ROUND_END_STEPS);

    for (std::size_t step = parted; step < live.size(); ++step) {
        CAPTURE(step);
        CHECK(live[step].frame == live[step - 1].frame + 1);
        CHECK(live[step].standing == NO_TEAM);
    }

    for (std::size_t step = parted; step < replayed.history.size(); ++step) {
        CAPTURE(step);
        CHECK(replayed.history[step].frame == replayed.history[step - 1].frame + 1);
        CHECK(replayed.history[step].standing == alone);
        CHECK(replayed.history[step].checksum != live.at(step).checksum);
    }
}

}  // namespace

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
        // This machine's own is recorded, where the host's came.
        CHECK(ids_of(client.take_recorded()) ==
              std::vector{sim::TimingReport::ID, sim::MessageId::SYNC_CHECKSUM, sim::MessageId::FRAME});
    }

    SECTION("another, behind commands of the step: the recording has them first") {
        const sim::Command own = sync_of(client);
        scripted.send({timing_report(),
                       {.id = sim::MessageId::SYNC_CHECKSUM, .payload = {own.payload[0], 77}, .size = 8},
                       timing_report(),
                       frame_end()});
        scripted.client.frame();
        const std::vector<sim::Command> kept = client.take_recorded();
        REQUIRE(kept.size() == 3);
        CHECK(kept[0] == timing_report());
        CHECK(kept[1] == own);
        CHECK(kept[2].id == sim::MessageId::BLOB);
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

TEST_CASE("the host's step that lacks the sync checksum due is reported, and the host dropped", "[network]") {
    Scripted scripted;
    scripted.until_host_turn();
    Engine& client = *scripted.client.engine;
    client.match().transient.sync.ready = 1;
    scripted.send({frame_end()});
    scripted.client.frame();
    REQUIRE(client.sync_pending());
    static_cast<void>(client.take_recorded());
    const std::uint32_t at = scripted.client.frames();
    const sim::Command own = sync_of(client);
    const sim::Command report = missing_report(client, 1, 0);
    const sim::Command walk_right{.id = sim::MessageId::WALK_RIGHT, .payload = {1}, .size = 4};

    SECTION("at the first command that may not come before it: the rest is dropped, a late checksum too") {
        // The commands that may come before it, and those from the first that
        // may not.
        const auto [before_it, from_it] =
            GENERATE_COPY(std::pair{std::vector<sim::Command>{}, std::vector{frame_end()}},
                          std::pair{std::vector{timing_report()}, std::vector{frame_end()}},
                          std::pair{std::vector{timing_report()}, std::vector{walk_right, own, frame_end()}},
                          // Another team's surrender leaves the host's in play.
                          std::pair{std::vector{surrender(2)}, std::vector{frame_end()}},
                          std::pair{std::vector{timing_report(), surrender(2), timing_report()},
                                    std::vector{walk_right, frame_end()}});
        std::vector<sim::Command> step = before_it;
        step.insert(step.end(), from_it.begin(), from_it.end());
        scripted.send(step);
        scripted.client.frame();
        CHECK(scripted.client.frames() == at);
        CHECK_FALSE(client.sync_pending());
        CHECK_FALSE(scripted.client.session->playing(0));
        // The step's commands up to there are recorded as they were taken,
        // then this machine's own checksum and the report.
        std::vector<sim::Command> expected = before_it;
        expected.push_back(own);
        expected.push_back(report);
        CHECK(client.take_recorded() == expected);
        // The host's team quits next, as its leaving is recorded.
        const std::size_t before = scripted.client.steps.size();
        scripted.client.frame();
        REQUIRE(scripted.client.steps.size() > before);
        CHECK(scripted.client.steps[before].front().id == sim::MessageId::SURRENDER);
        CHECK(client.match().data.teams.teams[0].active_worm == 0U);
    }

    SECTION("the recording, as the original game's") {
        scripted.send({frame_end(), frame_end()});
        scripted.client.frame();
        scripted.client.frame();
        const std::vector<sim::Command> kept = client.take_recorded();
        REQUIRE(kept.size() >= 6);
        CHECK(kept[0] == own);
        CHECK(kept[1] == report);
        CHECK(ids_of(std::span(kept).subspan(2, 4)) == std::vector{sim::MessageId::PLAYER_LEFT,
                                                                   sim::MessageId::PLAYER_LEFT,
                                                                   sim::MessageId::SURRENDER, sim::MessageId::FRAME});
    }

    SECTION("a host whose connection is lost, its last step still queued") {
        scripted.send({frame_end()});
        scripted.wire.client_end.state = 0;
        scripted.client.session->service();
        REQUIRE_FALSE(scripted.client.session->playing(0));
        scripted.client.frame();
        CHECK(scripted.client.frames() == at);
        const std::vector<sim::Command> kept = client.take_recorded();
        CHECK(recorded(kept, sim::MessageId::SYNC_CHECKSUM) == own);
        CHECK(recorded(kept, sim::MessageId::BLOB) == report);
    }

    SECTION("not when the connection is lost before the host's next step: its team quits") {
        scripted.wire.client_end.state = 0;
        scripted.client.session->service();
        scripted.client.frame();
        CHECK(scripted.client.frames() > at);
        // This machine's checksum is recorded with its next step.
        scripted.client.frame();
        const std::vector<sim::Command> kept = client.take_recorded();
        CHECK(recorded(kept, sim::MessageId::SYNC_CHECKSUM) == own);
        CHECK_FALSE(recorded(kept, sim::MessageId::BLOB).has_value());
    }

    SECTION("not when the host's own team surrenders first: no turn of the host's is left") {
        // A checksum after it is recorded as it came, and compared with
        // nothing.
        const sim::Command other{.id = sim::MessageId::SYNC_CHECKSUM, .payload = {1, 2}, .size = 8};
        const std::vector<sim::Command> step =
            GENERATE_COPY(std::vector{surrender(1), frame_end()}, std::vector{surrender(1), own, frame_end()},
                          std::vector{surrender(1), other, frame_end()});
        scripted.send(step);
        scripted.client.frame();
        CHECK(scripted.client.frames() == at + 1);
        CHECK(client.match().transient.active_teams.remote == 0);
        CHECK(scripted.client.session->playing(0));
        CHECK(client.take_recorded() == step);
        // This machine's own is recorded with its next step.
        CHECK(client.sync_pending());
        scripted.client.frame();
        CHECK(client.take_recorded().front() == own);
    }

    SECTION("not while the host's step has not come, however late its checksum is") {
        for (int frame = 0; frame < 100; ++frame) {
            CHECK(scripted.client.frame().outcome == FrameOutcome::HELD);
        }

        CHECK(client.sync_pending());
        CHECK(scripted.client.session->playing(0));
        scripted.send({own, frame_end()});
        scripted.client.frame();
        CHECK(scripted.client.frames() == at + 1);
        CHECK_FALSE(client.sync_pending());
        CHECK(scripted.client.session->playing(0));
        CHECK_FALSE(recorded(client.take_recorded(), sim::MessageId::BLOB).has_value());
    }

    SECTION("below logic version 121 the original game sends a chat line") {
        client.match().settings.logic_version = 120;
        scripted.send({frame_end()});
        scripted.client.frame();
        CHECK_FALSE(scripted.client.session->playing(0));
        CHECK(noted(client, "a sync report sent as a chat line, below logic version 121"));
    }
}

TEST_CASE("two machines at a sync point: a client's late checksum is waited for, and one left out drops it",
          "[network]") {
    Pair pair;
    const auto client_plays = [&pair] {
        return pair.host.engine->match().transient.active_teams.remote > 0 &&
               pair.client.engine->match().transient.active_teams.local > 0 &&
               pair.host.frames() == pair.client.frames();
    };

    for (int frame = 0; frame < 20000 && !client_plays(); ++frame) {
        pair.frame();
    }

    REQUIRE(client_plays());

    // Both take a sync point as the client's next step ends.
    for (Machine* machine : {&pair.host, &pair.client}) {
        machine->engine->match().transient.sync.ready = 1;
    }

    pair.client.frame();
    pair.client.session->drain_now();
    pair.host.session->service();
    pair.host.frame();
    REQUIRE(pair.host.frames() == pair.client.frames());
    REQUIRE(pair.host.engine->sync_pending());
    REQUIRE(pair.client.engine->sync_pending());
    REQUIRE(pair.host.engine->sync_checksum() == pair.client.engine->sync_checksum());
    static_cast<void>(pair.host.engine->take_recorded());
    const std::uint32_t at = pair.host.frames();

    for (int frame = 0; frame < 50; ++frame) {
        CHECK(pair.host.frame().outcome == FrameOutcome::HELD);
        pair.host.session->service();
    }

    CHECK(pair.host.session->playing(1));

    SECTION("late: the match goes on") {
        pair.client.frame();
        pair.client.session->drain_now();
        pair.host.session->service();
        pair.host.frame();
        CHECK(pair.host.frames() == at + 1);
        CHECK_FALSE(pair.host.engine->sync_pending());
        CHECK(pair.host.session->playing(1));
        CHECK(sim::match_checksum(pair.host.engine->match()) == sim::match_checksum(pair.client.engine->match()));
    }

    SECTION("left out: the host reports it and lets the client go") {
        const sim::Command report = missing_report(*pair.host.engine, 0, 1);
        std::deque<protocol::commands::Command> step{wire_command(frame_end())};
        REQUIRE(pair.client.session->flush(step));
        pair.client.session->drain_now();
        pair.host.session->service();
        pair.host.frame();
        CHECK(pair.host.frames() == at);
        CHECK_FALSE(pair.host.session->playing(1));
        CHECK_FALSE(pair.wire.host_end.connected());
        CHECK(recorded(pair.host.engine->take_recorded(), sim::MessageId::BLOB) == report);
    }
}

TEST_CASE("a missing checksum or a surrender plays back alike until a client that lost its host gives up its own team",
          "[network]") {
    const bool host_records = GENERATE(true, false);
    CAPTURE(host_records);
    Pair pair;
    Machine& recorder = host_records ? pair.host : pair.client;
    Machine& peer = host_records ? pair.client : pair.host;
    const std::int8_t local = host_records ? 0 : 1;
    const std::int8_t player = host_records ? 1 : 0;
    const std::int32_t team = player + 1;
    recorder.keeps_history = true;
    const auto record_frame = [&] {
        recorder.frame();
        recorder.session->service();
    };
    const auto send = [&](const std::vector<sim::Command>& commands) {
        std::deque<protocol::commands::Command> queue;
        for (const sim::Command& command : commands) {
            queue.push_back(wire_command(command));
        }

        REQUIRE(peer.session->flush(queue));
        peer.session->drain_now();
        recorder.session->service();
    };
    const auto in_play = [&] { return recorder.engine->match().transient.active_teams.remote > 0; };

    for (int frame = 0; frame < 20000 && !in_play(); ++frame) {
        peer.frame();
        peer.session->service();
        record_frame();
    }

    REQUIRE(in_play());
    // From here the test sends the peer's steps. Its worm's shot takes a sync
    // point.
    for (int frame = 0; frame < 200 && in_play() && !recorder.engine->sync_pending(); ++frame) {
        send({{.id = sim::MessageId::SELECT_WEAPON,
               .payload = {team, 1, std::to_underlying(sim::Weapon::DYNAMITE), 1},
               .size = 16},
              {.id = sim::MessageId::FIRE, .payload = {team}, .size = 4},
              frame_end()});
        record_frame();
    }

    REQUIRE(in_play());
    REQUIRE(recorder.engine->sync_pending());
    const sim::Command own = sync_of(*recorder.engine);
    const auto [step, dropped] = GENERATE_COPY(std::pair{std::vector{frame_end()}, true},
                                               std::pair{std::vector{timing_report(), frame_end()}, true},
                                               std::pair{std::vector{surrender(local + 1), frame_end()}, true},
                                               std::pair{std::vector{surrender(team), own, frame_end()}, false});
    send(step);
    const std::uint32_t at = recorder.frames();
    record_frame();
    CHECK(recorder.session->playing(static_cast<std::size_t>(player)) != dropped);
    CHECK(recorder.frames() == (dropped ? at : at + 1));

    if (dropped) {
        play_alone(recorder);
    } else {
        CHECK_FALSE(recorder.history.back().standing.at(static_cast<std::size_t>(player)));
    }

    const Replayed replayed(recorder.engine->take_recorded(), local);
    CHECK_FALSE(replayed.result.divergence.has_value());
    CHECK(replayed.result.sync_checks == 1);
    CHECK(replayed.result.missing_checks == 0);

    // A client that drops the host loses its own team too, unless the step had
    // already taken it.
    if (dropped && !host_records && step.front() != surrender(local + 1)) {
        check_parted(recorder.history, replayed, 1);
    } else if (dropped) {
        check_same_to_the_end(recorder.history, replayed);
    } else {
        check_same(recorder.history, replayed);
    }
}

TEST_CASE("a client whose turn comes after its host is lost surrenders every team, and its recording holds it",
          "[network]") {
    Pair pair;
    pair.client.keeps_history = true;
    const auto& active = pair.client.engine->match().transient.active_teams;

    // Until the host's turn is over, and the client's is next.
    for (int frame = 0; frame < 20000 && (pair.client.remote_steps == 0 || active.remote > 0); ++frame) {
        pair.frame();
    }

    REQUIRE(pair.client.remote_steps > 0);
    REQUIRE(active.remote == 0);
    REQUIRE(active.local == 0);
    pair.wire.client_end.state = 0;
    play_alone(pair.client);

    const std::vector<sim::Command> kept = pair.client.engine->take_recorded();
    const auto given_up = surrenders(kept);
    REQUIRE(given_up.size() == 2);
    CHECK(given_up[0].second == 1);
    CHECK(given_up[1].second == 2);
    CHECK(given_up[0].first == given_up[1].first);

    const Replayed replayed(kept, 1);
    CHECK_FALSE(replayed.result.divergence.has_value());
    CHECK(pair.client.history.back().standing == NO_TEAM);
    check_same_to_the_end(pair.client.history, replayed);
}

TEST_CASE("the two clients left by a lost host each play on alone, and part", "[network]") {
    // The host only watches: team 1 is the first client's player's, team 2 the
    // second's.
    const Adjust watched = [](sim::MatchState& state) {
        state.settings.participant_count = 3;
        state.transient.presence.in_match.at(2) = 1;
        state.transient.presence.connected.at(2) = 1;

        for (std::int8_t team = 0; team < 2; ++team) {
            const auto player = static_cast<std::int8_t>(team + 1);
            state.settings.roster.at(static_cast<std::size_t>(team)).player = player;
            state.data.teams.teams.at(static_cast<std::size_t>(team)).player = player;
        }
    };
    std::array<Wire, 2> wires;
    Machine first(1, wires[0].client_end, watched, recorded_options(), 3);
    Machine second(2, wires[1].client_end, watched, recorded_options(), 3);
    const auto host =
        session_on(0, {&wires[0].host_end, &wires[1].host_end}, first.engine->match().settings.logic_version, 3);
    std::deque<protocol::commands::Command> start{
        wire_command({.id = sim::MessageId::START_CHECKSUM,
                      .payload = {static_cast<std::int32_t>(sim::match_checksum(first.engine->match()))},
                      .size = 4})};
    REQUIRE(host->flush(start));
    host->drain_now();
    first.keeps_history = true;
    second.keeps_history = true;

    // Until the first client's turn is under way on both machines.
    for (int frame = 0; frame < 20000 && second.remote_steps == 0; ++frame) {
        first.frame();
        second.frame();
        first.session->service();
        second.session->service();
        host->service();

        for (std::size_t peer = 1; peer < 3; ++peer) {
            while (!host->inbound(peer).empty()) {
                host->pop_inbound(peer);
            }
        }
    }

    REQUIRE(second.remote_steps > 0);
    REQUIRE(first.engine->match().transient.active_teams.local > 0);

    const std::size_t together = second.history.size();
    check_alike(first.history, second.history, together);

    for (Wire& wire : wires) {
        wire.client_end.state = 0;
    }

    play_alone(first);
    play_alone(second);

    // The first, in its turn, gives up both teams in one step. The second gives
    // up the first's, whose turn it was, then its own, which it doesn't record.
    const std::vector<sim::Command> first_kept = first.engine->take_recorded();
    const std::vector<sim::Command> second_kept = second.engine->take_recorded();
    const auto first_given_up = surrenders(first_kept);
    REQUIRE(first_given_up.size() == 2);
    CHECK(first_given_up[0].second == 1);
    CHECK(first_given_up[1].second == 2);
    CHECK(first_given_up[0].first == first_given_up[1].first);
    const auto second_given_up = surrenders(second_kept);
    REQUIRE(second_given_up.size() == 1);
    CHECK(second_given_up[0].second == 1);

    check_same_to_the_end(first.history, Replayed(first_kept, 1, watched));
    check_parted(second.history, Replayed(second_kept, 2, watched), 1);

    // They part at once: the second's next step gives up a team that still
    // plays on the first's machine.
    CHECK(first.history.at(together) != second.history.at(together));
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
    scripted.relay(2, {{.id = sim::MessageId::START_CHECKSUM, .payload = {scripted.checksum()}, .size = 4}});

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

    // Of two other machines, the one whose sync checksum is missing goes, and
    // the host hears of it.
    Engine& client = *scripted.client.engine;
    client.match().transient.sync.ready = 1;
    scripted.relay(2, {frame_end()});
    scripted.client.frame();
    REQUIRE(client.sync_pending());
    const sim::Command report = missing_report(client, 1, 2);
    scripted.relay(2, {frame_end()});
    scripted.client.frame();
    CHECK_FALSE(client.sync_pending());
    CHECK_FALSE(scripted.client.session->playing(2));
    CHECK(scripted.client.session->playing(0));

    std::optional<protocol::commands::Command> heard;
    for (int frame = 0; frame < 10 && !heard; ++frame) {
        scripted.client.frame();
        scripted.host->service();

        while (!scripted.host->inbound(1).empty()) {
            const session::InboundCommand command = session::inbound_command(scripted.host->inbound(1).front());
            if (command.id == std::to_underlying(protocol::commands::Id::BLOB)) {
                heard = wire_command(report);
                CHECK(std::ranges::equal(command.payload.first(18), heard->payload.bytes().first(18)));
            }

            scripted.host->pop_inbound(1);
        }
    }

    CHECK(heard.has_value());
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
    engine.set_live_input(nullptr);
    CHECK(std::get<NetworkSource>(engine.source()).input == nullptr);
    engine.set_live_input(&keys);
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
