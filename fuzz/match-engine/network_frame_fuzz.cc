// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for the engine over a network (network.hh): a client engine
// on a small match of two players, joined by a session to a host the input
// drives. The input's first bytes pick the logic version, whether the match
// records and its module report's length (up to past a blob's 1024 bytes). The
// rest is a run of actions, an opcode byte and its operands: the host sends a
// frame of commands (the ids a network frame takes, with any words and sizes),
// the client runs engine frames, a raw packet body reaches the client's
// session, the host sends the client's own start checksum, the client sends a
// chat line or ticks its display, or its manager sees the round over (as the
// round's end tests set it), which the end then waits on the host for.
// Invariants: the phase is one of the round end's phases; the round end's fade
// stops one step past black and the replay's fade stays between clear and
// black; once the engine has stopped every frame is ENDED with no step; the
// recording encodes, refused only for a payload the protocol cannot write.
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/instant_replay.hh>
#include <wh/match_engine/recording.hh>
#include <wh/protocol/commands.hh>
#include <wh/protocol/lzss.hh>
#include <wh/protocol/session/packet.hh>
#include <wh/protocol/session/session.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/state/manager.hh>

#include <support/session_links.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace {

namespace sim = wh::sim;
namespace protocol = wh::protocol;
namespace session = wh::protocol::session;
using namespace wh::match_engine;

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    std::uint8_t byte() { return at_ < bytes_.size() ? bytes_[at_++] : 0; }

    std::int32_t word() {
        std::uint32_t value = 0;

        for (int index = 0; index < 4; ++index) {
            value = (value << 8U) | byte();
        }

        return static_cast<std::int32_t>(value);
    }

    [[nodiscard]] bool done() const { return at_ >= bytes_.size(); }

private:
    std::span<const std::uint8_t> bytes_;
    std::size_t at_ = 0;
};

// No keys: no team's commands, no presses.
class NoKeys final : public LiveInput {
public:
    std::vector<sim::Command> produce(const sim::MatchState& /*match*/) override { return {}; }

    sim::LocalInput keys(const sim::MatchState& /*match*/) override { return {}; }
};

// Logic versions around the network frame's own: chat lines for the
// reports below 121, command 112 from it.
constexpr std::array<std::int32_t, 4> VERSIONS{120, 121, 400, 500};

// The ids a network frame takes from a peer, and the frame itself more often.
constexpr std::array<std::uint8_t, 18> IDS{2, 2, 2, 6, 8, 9, 10, 12, 13, 15, 22, 43, 103, 107, 110, 111, 112, 119};

constexpr std::size_t PLAYERS = 2;
constexpr std::size_t HOST = 0;
constexpr std::size_t CLIENT = 1;
constexpr std::size_t MOST_ACTIONS = 400;
constexpr std::size_t MOST_FRAMES = 16;
constexpr std::size_t MOST_COMMANDS = 4;
constexpr std::size_t MOST_WORDS = 8;
constexpr std::size_t MOST_BODY = 64;
constexpr std::size_t MOST_REPORT = 1100;
constexpr std::int32_t CHAT_BYTES = 296;
constexpr std::int32_t ROUND_END_STEP = 1310;

// A match of two players over a network, this machine the client's: the
// manager alone, which the steps tell.
sim::MatchState client_match(std::int32_t logic_version) {
    sim::MatchState state;
    state.settings.logic_version = logic_version;
    state.settings.start_wait_seconds = 1;
    state.settings.lag_wait_seconds = 1;
    static_cast<void>(state.objects.add_root(sim::Manager{}));
    state.setup.network = true;
    state.setup.local_player = static_cast<std::int32_t>(CLIENT);
    sim::Settings& settings = state.settings;
    settings.participant_count = static_cast<std::uint8_t>(PLAYERS);
    settings.local_player = static_cast<std::int8_t>(CLIENT);
    settings.local_participant = static_cast<std::int8_t>(CLIENT);
    settings.team_count = static_cast<std::uint8_t>(PLAYERS);

    for (std::size_t player = 0; player < PLAYERS; ++player) {
        settings.roster.at(player).player = static_cast<std::int8_t>(player);
        state.data.teams.teams.at(player).player = static_cast<std::int32_t>(player);
    }

    sim::PlayerPresence& presence = state.transient.presence;
    presence.host = static_cast<std::int8_t>(HOST);

    for (std::size_t player = 0; player < PLAYERS; ++player) {
        presence.in_match.at(player) = 1;
        presence.connected.at(player) = 1;
        presence.host_marks.at(player) = sim::HostMark::GONE;
    }

    presence.host_marks.at(HOST) = sim::HostMark::HOSTS;
    return state;
}

std::unique_ptr<session::Session> session_on(std::size_t local, session::Link& link, std::int32_t version) {
    auto setup = session::Setup::make(
        {.peers = PLAYERS, .local = local, .logic_version = version, .peer_versions = {version, version}}, {&link});
    require(setup.has_value());
    return std::make_unique<session::Session>(std::move(setup).value());
}

bool known_phase(EnginePhase phase) {
    return phase == EnginePhase::PLAYING || phase == EnginePhase::WAITING || phase == EnginePhase::LEAVING ||
           phase == EnginePhase::FADING || phase == EnginePhase::STOPPED;
}

void check(const Engine& engine) {
    require(known_phase(engine.phase()));
    require(engine.round_end_fade() >= 0 && engine.round_end_fade() <= WHOLE_FADE + ROUND_END_STEP);
    require(engine.replay_fade() >= 0 && engine.replay_fade() <= WHOLE_FADE);
}

void send(session::Session& host, session::Session& client, std::deque<protocol::commands::Command> queue) {
    static_cast<void>(host.flush(queue));
    host.drain_now();
    client.service();
}

// The host's frame: up to four commands, each with any words and a size up
// to three bytes short of them; a chat line keeps its text's room.
std::deque<protocol::commands::Command> host_frame(Reader& in) {
    std::deque<protocol::commands::Command> queue;
    const std::size_t count = 1 + (in.byte() % MOST_COMMANDS);

    for (std::size_t index = 0; index < count; ++index) {
        sim::Command command{.id = static_cast<sim::MessageId>(IDS.at(in.byte() % IDS.size()))};
        const std::size_t words = in.byte() % (MOST_WORDS + 1);

        for (std::size_t word = 0; word < words; ++word) {
            command.payload.push_back(in.word());
        }

        const auto bytes = static_cast<std::int32_t>(words * 4);
        command.size = std::max(bytes - static_cast<std::int32_t>(in.byte() % 4), 0);

        if (command.id == sim::MessageId::CHAT) {
            command.payload.resize(static_cast<std::size_t>(CHAT_BYTES) / 4);
            command.size = CHAT_BYTES;
        }

        queue.push_back(wire_command(command));
    }

    return queue;
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    Reader in({data, size});
    const std::int32_t version = VERSIONS.at(in.byte() % VERSIONS.size());
    const sim::MatchState start = client_match(version);
    protocol::test::Wire wire;
    auto host = session_on(HOST, wire.host_end, version);
    auto client = session_on(CLIENT, wire.client_end, version);
    NoKeys keys;
    std::uint64_t now = 5000;
    EngineOptions options;
    options.records = (in.byte() & 1U) != 0;
    options.clock = [&now] { return now; };
    options.module_report.resize(in.byte() % 2 != 0 ? MOST_REPORT : in.byte() % MOST_BODY);
    Engine engine(sim::MatchState(start), sim::match_checksum(start), std::move(options),
                  NetworkSource{.session = client.get(), .input = &keys});
    bool stopped = false;

    for (std::size_t action = 0; action < MOST_ACTIONS && !in.done(); ++action) {
        switch (in.byte() % 8) {
        case 0:
            send(*host, *client, host_frame(in));
            break;
        case 1:
        case 2: {
            ++now;
            const std::size_t frames = 1 + (in.byte() % MOST_FRAMES);

            for (std::size_t frame = 0; frame < frames; ++frame) {
                const EngineFrame done = engine.frame();
                require(!stopped || (done.outcome == FrameOutcome::ENDED && done.steps == 0));
                stopped = stopped || engine.phase() == EnginePhase::STOPPED;
                require(stopped == (engine.phase() == EnginePhase::STOPPED));
                check(engine);
                client->service();
                host->service();
            }

            break;
        }
        case 3: {
            // A packet of any body in the client's next sequence, maybe
            // compressed.
            std::vector<std::uint8_t> body(in.byte() % MOST_BODY);
            for (std::uint8_t& byte : body) {
                byte = in.byte();
            }

            const bool compressed = (in.byte() & 1U) != 0;
            const session::PacketHeader header{
                .slot = 0, .type = session::PacketType::DATA, .value = client->expected_sequence(0)};
            wire.client_end.inbox.emplace_back(
                session::packet(header, compressed ? protocol::lzss::compress(body) : body));
            client->service();
            break;
        }
        case 4: {
            std::deque<protocol::commands::Command> queue;
            queue.push_back(wire_command({.id = sim::MessageId::START_CHECKSUM,
                                          .payload = {static_cast<std::int32_t>(sim::match_checksum(start))},
                                          .size = 4}));
            send(*host, *client, std::move(queue));
            break;
        }
        case 5: {
            // A chat line from this machine's player, to anyone.
            sim::Command line{.id = sim::MessageId::CHAT,
                              .payload = std::vector<std::int32_t>(static_cast<std::size_t>(CHAT_BYTES) / 4),
                              .size = CHAT_BYTES};
            line.payload.at(0) = static_cast<std::int32_t>(CLIENT);
            line.payload.at(1) = in.word();
            engine.chat(std::vector{line});
            break;
        }
        case 6:
            engine.match().objects.get<sim::Manager>(engine.match().objects.root()).turn.round_over = 1;
            break;
        default:
            engine.display_tick();
            engine.display_frame(static_cast<std::int32_t>(in.byte()));
            break;
        }
    }

    engine.finish();
    const std::vector<sim::Command> recorded = engine.take_recorded();
    // Only a payload the protocol cannot write (a line's text with no end)
    // refuses the body.
    const auto body = encode_recording(recorded, recording_stream(version));
    require(body.has_value() || (body.error().error == protocol::commands::EncodeError::INVALID_PAYLOAD &&
                                 body.error().index < recorded.size()));
    return 0;
}
