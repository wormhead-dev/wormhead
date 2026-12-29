// SPDX-License-Identifier: GPL-3.0-or-later
// End-to-end tests for online simultaneous Battle Royale rounds over real
// StreamLinks (full framing byte transport): RecordingStage -> RoundExchange
// (commit, host close list, chunked reveal, peer-left handling) -> RoundPlayback.
#include <resources/match_resources.hh>
#include <rounds/online_play.hh>
#include <rounds/recording_stage.hh>
#include <rounds/round_codec.hh>
#include <rounds/round_input.hh>
#include <rounds/round_playback.hh>
#include <world/match_world.hh>
#include <world_ops.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/assets/text/language.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/match_engine/engine.hh>
#include <wh/match_setup/online_request.hh>
#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/version_info.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/round_messages.hh>
#include <wh/protocol/session/stream_link.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/gpu/texture.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/random.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/worm.hh>

#include <support/builtin_schemes_program.hh>
#include <support/input_match.hh>
#include <support/installed_schemes.hh>
#include <support/match_access.hh>
#include <support/op_raster.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace {

namespace lobby = wh::protocol::lobby;
namespace session = wh::protocol::session;

using wh::assets::SchemeOption;
using wh::controls::Devices;
using wh::controls::Key;
using wh::controls::KeyEvent;
using wh::game::DrawBackend;
using wh::game::FrameClock;
using wh::game::Match;
using wh::game::OnlineRound;
using wh::game::RoundInput;
using wh::game::test::MatchAccess;
using wh::game::testing::ops_of;
using wh::game::testing::pixels_of;
using wh::match_setup::OnlineChoices;
using wh::match_setup::OnlineTeam;
using wh::match_setup::test::SyntheticGame;

constexpr std::uint32_t SEED = 0xB4771E;
constexpr std::int32_t LOGIC_VERSION = 500;
constexpr std::int32_t WIDTH = 640;
constexpr std::int32_t HEIGHT = 480;
constexpr std::uint64_t FRAME_MS = FrameClock::FRAME_MS;
// The host waits this long for a player's turn once every turn is committed.
constexpr std::uint64_t REVEAL_WAIT_MS = 30'000;
constexpr std::uint64_t LONG_STALL_MS = REVEAL_WAIT_MS + 2000;
constexpr std::string_view LIBRARY_MAP = "Arena";

OnlineTeam human_team(std::uint8_t player, std::uint8_t colour, std::string_view name) {
    constexpr std::size_t PLAYER = 0x00;
    constexpr std::size_t ALLIANCE = 0x01;
    constexpr std::size_t NAME = 0x03;
    constexpr std::size_t WORMS = 0x98;
    constexpr std::size_t TAKES_PART = 0x124;

    OnlineTeam selector{};
    selector[PLAYER] = player;
    selector[ALLIANCE] = colour;
    std::ranges::transform(name, std::next(selector.begin(), NAME),
                           [](char c) { return static_cast<std::uint8_t>(c); });
    selector[WORMS] = 2;
    selector[TAKES_PART] = 1;
    return selector;
}

OnlineChoices simultaneous_choices(
    std::size_t peer_count, std::uint8_t local_slot, std::uint8_t turn_seconds = 10,
    wh::assets::WormheadTurnEndPolicy turn_end = wh::assets::WormheadTurnEndPolicy::SETTLE, bool place_by_hand = false,
    bool allies = false) {
    constexpr std::int32_t INTERMEDIATE = 2;

    OnlineChoices choices;
    const wh::assets::SchemeBody scheme = wh::assets::test::made_builtin_schemes().load(INTERMEDIATE);
    std::ranges::copy(scheme.bytes, choices.scheme.begin());
    choices.scheme.at(std::to_underlying(SchemeOption::HOT_SEAT_DELAY)) = 0;
    choices.scheme.at(std::to_underlying(SchemeOption::RETREAT_TIME)) = 0;
    choices.scheme.at(std::to_underlying(SchemeOption::TURN_TIME)) = turn_seconds;
    if (place_by_hand) {
        choices.scheme.at(std::to_underlying(SchemeOption::MANUAL_WORM_PLACEMENT)) = 1;
    }
    choices.builtin_scheme = -1;

    const lobby::VersionBlob blob = lobby::encode_version_info({});
    for (std::size_t row = 0; row < peer_count; ++row) {
        auto& player = choices.players.at(row);
        const std::string nick = std::format("Player{}", row);
        std::ranges::transform(nick, std::next(player.begin(), lobby::row::NICK),
                               [](char c) { return static_cast<std::uint8_t>(c); });
        std::ranges::copy(blob, std::next(player.begin(), lobby::row::BLOB));
        player.at(lobby::row::PRESENT) = 1;
        choices.teams.at(row) =
            human_team(static_cast<std::uint8_t>(row), static_cast<std::uint8_t>(allies && row == 1 ? 0 : row),
                       std::format("Team{}", row));
    }

    choices.map_name = LIBRARY_MAP;
    choices.map_flag = wh::assets::named_map_cavern(LIBRARY_MAP);
    choices.seed = SEED;
    choices.logic_version = LOGIC_VERSION;
    choices.from_wormnet = true;
    choices.local_slot = local_slot;
    choices.local_name = std::format("Player{}", local_slot);
    choices.wormhead_rules = wh::assets::write_wormhead_rules(
                                 {.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS, .turn_end = turn_end})
                                 .value();
    return choices;
}

struct StreamWire {
    session::StreamLink host_end;
    session::StreamLink client_end;

    void pump() {
        const auto to_client = host_end.take_outgoing();
        if (!to_client.empty()) {
            client_end.push(to_client);
        }

        const auto to_host = client_end.take_outgoing();
        if (!to_host.empty()) {
            host_end.push(to_host);
        }
    }
};

struct SimultaneousRig {
    explicit SimultaneousRig(std::size_t peer_count, std::uint8_t turn_seconds = 10,
                             wh::assets::WormheadTurnEndPolicy turn_end = wh::assets::WormheadTurnEndPolicy::SETTLE,
                             bool place_by_hand = false, bool allies = false)
        : wires(peer_count - 1) {
        constexpr std::size_t TABLE_SIZE = 1840;
        constexpr std::uint8_t TABLE_BYTE = 18;
        std::vector<wh::match_setup::test::ArchiveRecord> sprites;
        if (place_by_hand) {
            sprites.push_back(wh::testing::placement_sprite());
        }
        wh::testing::install_match_files(game, wh::testing::Sky::PAINTED, wh::testing::WindArrows::DRAWN, sprites);
        wh::testing::install_library_map(game, LIBRARY_MAP);
        game.write(wh::assets::imgholes_path(LIBRARY_MAP), std::vector<std::uint8_t>(TABLE_SIZE, TABLE_BYTE));

        const auto builtins = wh::testing::folder_builtin_schemes(game.folder().root());
        const auto bindings = wh::controls::default_bindings();
        for (std::size_t slot = 0; slot < peer_count; ++slot) {
            std::vector<session::Link*> links;
            if (slot == 0) {
                for (StreamWire& wire : wires) {
                    links.push_back(&wire.host_end);
                }
            } else {
                links.push_back(&wires.at(slot - 1).client_end);
            }

            auto match = Match::start_online(
                OnlineRound{.choices = simultaneous_choices(peer_count, static_cast<std::uint8_t>(slot), turn_seconds,
                                                            turn_end, place_by_hand, allies),
                            .links = std::move(links),
                            .before = std::nullopt,
                            .rounds_before = 0},
                game.folder().root(), builtins, bindings);
            REQUIRE(match.has_value());
            match->set_backend(wh::game::DrawBackend::CPU);
            REQUIRE(match->show(WIDTH, HEIGHT, {}));
            REQUIRE(match->simultaneous());
            matches.push_back(std::make_unique<Match>(std::move(*match)));
        }
    }

    void advance_all(std::uint64_t& now_ms) {
        Devices idle;
        for (StreamWire& wire : wires) {
            wire.pump();
        }

        for (auto& match : matches) {
            MatchAccess::advance_frame(*match, now_ms, idle);
        }

        for (StreamWire& wire : wires) {
            wire.pump();
        }

        now_ms += FRAME_MS;
    }

    // The host waits for whoever it has not heard, then goes on without them.
    void close_without_the_others(std::uint64_t& now_ms) {
        constexpr std::uint64_t SECOND_MS = 1000;
        constexpr int MOST_SECONDS = 90;
        Devices idle;
        for (int second = 0; second < MOST_SECONDS &&
                             MatchAccess::rounds(*matches[0]).online_round_phase() == session::RoundPhase::COMMITTING;
             ++second) {
            now_ms += SECOND_MS;
            MatchAccess::advance_frame(*matches[0], now_ms, idle);
        }

        REQUIRE(MatchAccess::rounds(*matches[0]).online_round_phase() != session::RoundPhase::COMMITTING);
    }

    RoundInput record(std::size_t slot, Key key, std::uint64_t start_ms, std::size_t frames) {
        Match& match = *matches.at(slot);
        REQUIRE(MatchAccess::rounds(match).start_recording_stage().has_value());
        Devices devices;
        devices.apply(KeyEvent{.key = key, .down = true});
        MatchAccess::advance_frame(match, start_ms, devices);
        for (std::size_t step = 1; step <= frames; ++step) {
            MatchAccess::advance_frame(match, start_ms + step * FRAME_MS, devices);
        }

        devices.apply(KeyEvent{.key = key, .down = false});
        auto recorded = MatchAccess::rounds(match).finish_recording_stage();
        REQUIRE(recorded.has_value());
        return std::move(*recorded);
    }

    SyntheticGame game;
    std::vector<StreamWire> wires;
    std::vector<std::unique_ptr<Match>> matches;
};

session::RoundNonce nonce_for(std::uint8_t seed) {
    session::RoundNonce nonce{};
    for (std::size_t index = 0; index < nonce.size(); ++index) {
        nonce.at(index) = static_cast<std::uint8_t>(seed + index);
    }

    return nonce;
}

}  // namespace

TEST_CASE("round codec converts ActionLog entries canonically and checks bounds", "[game][online][simultaneous]") {
    using wh::controls::Action;
    using wh::controls::ActionFrame;
    using wh::controls::ActionLog;

    ActionFrame idle;
    idle.engine.elapsed = session::ROUND_DEFAULT_ELAPSED;
    ActionFrame active;
    active.engine.elapsed = 0;
    active.motion = {.dx = 5, .dy = -3};
    active.held.set(Action::WALK_LEFT);
    active.repeated.set(Action::WALK_LEFT);

    const RoundInput input{.team = 2, .frames = ActionLog{.frames = {idle, active, idle}}};
    const auto payload = wh::game::encode_round_input(4, input);
    REQUIRE(payload.has_value());
    CHECK(payload->teams.size() == 1);
    CHECK(payload->teams[0].frames.size() == 1);

    const std::vector<session::VerifiedRoundPeer> verified{{.peer = 1, .payload = *payload}};
    const auto decoded = wh::game::decode_round_inputs(verified);
    REQUIRE(decoded.size() == 1);
    CHECK(decoded[0].team == 2);
    CHECK(decoded[0].frames == input.frames);

    CHECK_FALSE(wh::game::encode_round_input(0, {.team = 7, .frames = {}}).has_value());
    // Spectators (0-team peers) may submit an empty round commit.
    const auto spectator = wh::game::encode_round_input(4, {.team = 0, .frames = {}});
    REQUIRE(spectator.has_value());
    CHECK(spectator->teams.empty());
    CHECK_FALSE(wh::game::encode_round_input(4, {.team = 0, .frames = ActionLog{.frames = {idle}}}).has_value());
    ActionLog too_long;
    too_long.frames.resize(session::ROUND_MAX_FRAMES + 1);
    CHECK_FALSE(wh::game::encode_round_input(0, {.team = 1, .frames = too_long}).has_value());
}

TEST_CASE("system CSPRNG produces distinct non-zero commit nonces", "[game][online][simultaneous]") {
    session::RoundNonce first{};
    session::RoundNonce second{};
    REQUIRE(wh::sdl::fill_random_bytes(first));
    REQUIRE(wh::sdl::fill_random_bytes(second));
    CHECK(first != session::RoundNonce{});
    CHECK(second != session::RoundNonce{});
    CHECK(first != second);
}

TEST_CASE("online simultaneous match stays in sync across two rounds over StreamLinks",
          "[game][online][simultaneous]") {
    SimultaneousRig rig(2);
    const std::uint32_t start_checksum = rig.matches[0]->checksum();
    CHECK(rig.matches[1]->checksum() == start_checksum);
    CHECK(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::COMMITTING);
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).start_recording_stage().has_value());
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).finish_recording_stage().has_value());

    std::uint64_t now_ms = 0;
    for (std::uint32_t round = 0; round < 2; ++round) {
        const std::uint64_t round_start_ms = now_ms;
        const RoundInput host_input = rig.record(0, round == 0 ? Key::LEFT : Key::RIGHT, round_start_ms, 6);
        const RoundInput guest_input = rig.record(1, round == 0 ? Key::RIGHT : Key::LEFT, round_start_ms, 6);
        CHECK_FALSE(host_input.frames.empty());
        CHECK_FALSE(guest_input.frames.empty());

        REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round(host_input));
        REQUIRE(MatchAccess::rounds(*rig.matches[1])
                    .submit_online_round(guest_input, nonce_for(static_cast<std::uint8_t>(20 + round))));
        CHECK_FALSE(MatchAccess::rounds(*rig.matches[0]).start_recording_stage().has_value());

        for (int tick = 0; tick < 400 && (MatchAccess::rounds(*rig.matches[0]).round_number() == round ||
                                          MatchAccess::rounds(*rig.matches[1]).round_number() == round);
             ++tick) {
            rig.advance_all(now_ms);
        }

        CHECK(MatchAccess::rounds(*rig.matches[0]).round_number() == round + 1);
        CHECK(MatchAccess::rounds(*rig.matches[1]).round_number() == round + 1);
        CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults().empty());
        CHECK(MatchAccess::rounds(*rig.matches[1]).last_round_faults().empty());
        CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
        CHECK(rig.matches[0]->checksum() != start_checksum);
    }

    CHECK(rig.matches[0]->steps() > 0);
    const auto host_saved = rig.matches[0]->save_recording();
    const auto guest_saved = rig.matches[1]->save_recording();
    REQUIRE(host_saved.has_value());
    REQUIRE(guest_saved.has_value());
    CHECK_FALSE(host_saved->has_value());
    CHECK_FALSE(guest_saved->has_value());
    CHECK(rig.matches[0]->finish_online(1).has_value());
    CHECK(rig.matches[1]->finish_online(1).has_value());
    std::size_t replays = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(rig.game.folder().root())) {
        if (entry.is_regular_file() && entry.path().extension() == ".WAgame") {
            ++replays;
        }
    }
    CHECK(replays == 0);
}

TEST_CASE("a simultaneous match shows the round's status under the board, alike on either backend",
          "[game][online][simultaneous]") {
    SimultaneousRig rig(2);
    Match& match = *rig.matches[0];
    std::uint64_t now_ms = 0;
    constexpr int FADED_IN = 30;
    for (int frame = 0; frame < FADED_IN; ++frame) {
        rig.advance_all(now_ms);
    }

    const auto pixels = [&](DrawBackend backend, const std::string& label) {
        match.set_backend(backend);
        match.show_wormhead_phase(std::string(label));
        const wh::game::MatchFrame frame = match.frame();
        wh::renderer::IndexedSurface ran(WIDTH, HEIGHT);
        if (backend == DrawBackend::SDL) {
            wh::renderer::gpu::testing::OpRaster raster;
            raster.run(ops_of(frame.drawn), ran);
        }

        const wh::renderer::IndexedSurface& surface = backend == DrawBackend::SDL ? ran : pixels_of(frame.drawn);
        std::vector<std::int32_t> indices;
        for (std::int32_t y = 0; y < HEIGHT; ++y) {
            for (std::int32_t x = 0; x < WIDTH; ++x) {
                indices.push_back(surface.at(x, y));
            }
        }

        return indices;
    };

    // The rows and columns of the picture two frames differ in.
    struct Changed {
        std::int32_t left = WIDTH;
        std::int32_t top = HEIGHT;
        std::int32_t right = -1;
        std::int32_t bottom = -1;
    };

    const auto changed = [](const std::vector<std::int32_t>& one, const std::vector<std::int32_t>& other) {
        Changed box;
        for (std::int32_t y = 0; y < HEIGHT; ++y) {
            for (std::int32_t x = 0; x < WIDTH; ++x) {
                const auto at =
                    (static_cast<std::size_t>(y) * static_cast<std::size_t>(WIDTH)) + static_cast<std::size_t>(x);
                if (one.at(at) != other.at(at)) {
                    box = {.left = std::min(box.left, x),
                           .top = std::min(box.top, y),
                           .right = std::max(box.right, x),
                           .bottom = std::max(box.bottom, y)};
                }
            }
        }

        return box;
    };

    // While the match waits, and while it shows the private recording.
    for (const bool recording : {false, true}) {
        CAPTURE(recording);
        if (recording) {
            REQUIRE(MatchAccess::rounds(match).start_recording_stage().has_value());
            rig.advance_all(now_ms);
        }

        const auto without = pixels(DrawBackend::CPU, {});
        const auto with = pixels(DrawBackend::CPU, "Recording: 5s");
        const Changed box = changed(without, with);
        REQUIRE(box.right > box.left);
        constexpr std::int32_t LABEL_TOP = 41;
        constexpr std::int32_t ROUNDED = 2;
        CHECK(box.top >= LABEL_TOP);
        CHECK(box.top <= LABEL_TOP + ROUNDED);
        CHECK(box.bottom < HEIGHT / 4);
        CHECK(std::abs(box.left + box.right - WIDTH) <= 2 * ROUNDED);
        CHECK((pixels(DrawBackend::SDL, "Recording: 5s") == with));
        CHECK((pixels(DrawBackend::CPU, {}) == without));
    }
}

TEST_CASE("late peer omitted from host close list plays empty input while staying in sync",
          "[game][online][simultaneous]") {
    using wh::assets::WormheadTurnEndPolicy;
    const auto turn_end = GENERATE(WormheadTurnEndPolicy::SETTLE, WormheadTurnEndPolicy::IMMEDIATE);
    SimultaneousRig rig(3, 10, turn_end);
    std::uint64_t now_ms = 0;

    const RoundInput host_input = rig.record(0, Key::LEFT, now_ms, 5);
    const RoundInput peer2_input = rig.record(2, Key::RIGHT, now_ms, 5);
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round(host_input, nonce_for(1)));
    REQUIRE(MatchAccess::rounds(*rig.matches[2]).submit_online_round(peer2_input, nonce_for(3)));

    // Pump commits to host, then host closes before peer 1 commits.
    for (int tick = 0; tick < 6; ++tick) {
        rig.advance_all(now_ms);
    }
    rig.close_without_the_others(now_ms);

    for (int tick = 0; tick < 400 && (MatchAccess::rounds(*rig.matches[0]).round_number() == 0 ||
                                      MatchAccess::rounds(*rig.matches[1]).round_number() == 0 ||
                                      MatchAccess::rounds(*rig.matches[2]).round_number() == 0);
         ++tick) {
        rig.advance_all(now_ms);
    }

    CHECK(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[1]).round_number() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[2]).round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
    CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
    CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults().empty());
}

TEST_CASE("peer disconnecting after close list leaves consistently on surviving machines",
          "[game][online][simultaneous]") {
    using wh::assets::WormheadTurnEndPolicy;
    const auto turn_end = GENERATE(WormheadTurnEndPolicy::SETTLE, WormheadTurnEndPolicy::IMMEDIATE);
    SimultaneousRig rig(3, 10, turn_end);
    std::uint64_t now_ms = 0;

    const RoundInput host_input = rig.record(0, Key::LEFT, now_ms, 4);
    const RoundInput peer1_input = rig.record(1, Key::LEFT, now_ms, 4);
    const RoundInput peer2_input = rig.record(2, Key::RIGHT, now_ms, 4);
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round(host_input, nonce_for(1)));
    REQUIRE(MatchAccess::rounds(*rig.matches[1]).submit_online_round(peer1_input, nonce_for(2)));
    REQUIRE(MatchAccess::rounds(*rig.matches[2]).submit_online_round(peer2_input, nonce_for(3)));

    // record() ran online->service() up to 4 * FRAME_MS; step past it so the
    // host polls both client commits without letting peer 1's reveal arrive.
    now_ms = 5 * FRAME_MS;
    Devices idle;
    MatchAccess::advance_frame(*rig.matches[1], now_ms, idle);
    MatchAccess::advance_frame(*rig.matches[2], now_ms, idle);
    rig.wires[0].pump();
    rig.wires[1].pump();
    MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    rig.wires[0].host_end.lost();
    rig.wires[0].client_end.lost();
    now_ms += FRAME_MS;

    // Pump host and peer 2 until both finish round 0 with peer 1 dropped.
    for (int tick = 0; tick < 300 && (MatchAccess::rounds(*rig.matches[0]).round_number() == 0 ||
                                      MatchAccess::rounds(*rig.matches[2]).round_number() == 0);
         ++tick) {
        rig.wires[1].pump();
        MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
        MatchAccess::advance_frame(*rig.matches[2], now_ms, idle);
        rig.wires[1].pump();
        now_ms += FRAME_MS;
    }

    CHECK(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[2]).round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
    CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}});
    CHECK(MatchAccess::rounds(*rig.matches[2]).last_round_faults() ==
          MatchAccess::rounds(*rig.matches[0]).last_round_faults());
}

TEST_CASE("online simultaneous match fades to ROUND_ENDED when last opponent disconnects",
          "[game][online][simultaneous]") {
    using wh::assets::WormheadTurnEndPolicy;
    const auto turn_end = GENERATE(WormheadTurnEndPolicy::SETTLE, WormheadTurnEndPolicy::IMMEDIATE);
    SimultaneousRig rig(2, 10, turn_end);
    std::uint64_t now_ms = 0;

    const RoundInput host_input = rig.record(0, Key::LEFT, now_ms, 4);
    const RoundInput peer1_input = rig.record(1, Key::RIGHT, now_ms, 4);
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round(host_input));
    REQUIRE(MatchAccess::rounds(*rig.matches[1]).submit_online_round(peer1_input));

    now_ms = 5 * FRAME_MS;
    Devices idle;
    MatchAccess::advance_frame(*rig.matches[1], now_ms, idle);
    rig.wires[0].pump();
    MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    rig.wires[0].host_end.lost();
    rig.wires[0].client_end.lost();
    now_ms += FRAME_MS;

    for (int tick = 0; tick < 500 && !rig.matches[0]->end(); ++tick) {
        MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
        now_ms += FRAME_MS;
    }

    REQUIRE(rig.matches[0]->end().has_value());
    CHECK(rig.matches[0]->end() == wh::game::MatchEnd::ROUND_ENDED);
    CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}});
}

TEST_CASE("peer disconnecting during COMMITTING surrenders once on surviving machines",
          "[game][online][simultaneous]") {
    using wh::assets::WormheadTurnEndPolicy;
    const auto turn_end = GENERATE(WormheadTurnEndPolicy::SETTLE, WormheadTurnEndPolicy::IMMEDIATE);
    SimultaneousRig rig(3, 10, turn_end);
    std::uint64_t now_ms = 0;

    const RoundInput host_input = rig.record(0, Key::LEFT, now_ms, 4);
    const RoundInput peer2_input = rig.record(2, Key::RIGHT, now_ms, 4);
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round(host_input, nonce_for(1)));
    REQUIRE(MatchAccess::rounds(*rig.matches[2]).submit_online_round(peer2_input, nonce_for(3)));

    // Drop peer 1 before it commits; surviving peers wait in COMMITTING while
    // Escape remains responsive, then finish round 0 with peer 1 surrendered.
    rig.wires[0].host_end.lost();
    rig.wires[0].client_end.lost();
    now_ms = 5 * FRAME_MS;
    Devices escape;
    escape.apply(KeyEvent{.key = Key::ESCAPE, .down = true});
    MatchAccess::advance_frame(*rig.matches[0], now_ms, escape);
    escape.apply(KeyEvent{.key = Key::ESCAPE, .down = false});
    MatchAccess::advance_frame(*rig.matches[0], now_ms + FRAME_MS, escape);
    // Close Escape again before playing out.
    escape.apply(KeyEvent{.key = Key::ESCAPE, .down = true});
    MatchAccess::advance_frame(*rig.matches[0], now_ms + 2 * FRAME_MS, escape);
    escape.apply(KeyEvent{.key = Key::ESCAPE, .down = false});
    now_ms += 3 * FRAME_MS;

    Devices idle;
    for (int tick = 0; tick < 300 && (MatchAccess::rounds(*rig.matches[0]).round_number() == 0 ||
                                      MatchAccess::rounds(*rig.matches[2]).round_number() == 0);
         ++tick) {
        rig.wires[1].pump();
        MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
        MatchAccess::advance_frame(*rig.matches[2], now_ms, idle);
        rig.wires[1].pump();
        now_ms += FRAME_MS;
    }

    CHECK(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[2]).round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
    CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}});
    CHECK(MatchAccess::rounds(*rig.matches[2]).last_round_faults() ==
          MatchAccess::rounds(*rig.matches[0]).last_round_faults());

    // Round 1 must not re-announce peer 1.
    const RoundInput host_input2 = rig.record(0, Key::RIGHT, now_ms, 4);
    const RoundInput peer2_input2 = rig.record(2, Key::LEFT, now_ms, 4);
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round(host_input2, nonce_for(11)));
    REQUIRE(MatchAccess::rounds(*rig.matches[2]).submit_online_round(peer2_input2, nonce_for(13)));
    for (int tick = 0; tick < 300 && (MatchAccess::rounds(*rig.matches[0]).round_number() == 1 ||
                                      MatchAccess::rounds(*rig.matches[2]).round_number() == 1);
         ++tick) {
        rig.wires[1].pump();
        MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
        MatchAccess::advance_frame(*rig.matches[2], now_ms, idle);
        rig.wires[1].pump();
        now_ms += FRAME_MS;
    }

    CHECK(MatchAccess::rounds(*rig.matches[0]).round_number() == 2);
    CHECK(MatchAccess::rounds(*rig.matches[2]).round_number() == 2);
    CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
    CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults().empty());
    CHECK(MatchAccess::rounds(*rig.matches[2]).last_round_faults().empty());
}

TEST_CASE("two allies and their opponent agree at every Immediate round opening", "[game][online][simultaneous]") {
    SimultaneousRig rig(3, 2, wh::assets::WormheadTurnEndPolicy::IMMEDIATE, false, true);
    std::uint64_t now_ms = 0;
    for (std::uint32_t round = 0; round < 3; ++round) {
        CAPTURE(round);
        for (std::size_t peer = 0; peer < rig.matches.size(); ++peer) {
            const auto input = rig.record(peer, peer == 1 ? Key::LEFT : Key::RIGHT, now_ms, 10);
            REQUIRE(
                MatchAccess::rounds(*rig.matches.at(peer))
                    .submit_online_round(input, nonce_for(static_cast<std::uint8_t>(std::size_t{3} * round + peer))));
        }
        now_ms += 10 * FRAME_MS;
        for (int tick = 0; tick < 500 && std::ranges::any_of(
                                             rig.matches,
                                             [round](const auto& match) {
                                                 return MatchAccess::rounds(*match).round_number() == round;
                                             });
             ++tick) {
            rig.advance_all(now_ms);
        }
        for (const auto& match : rig.matches) {
            REQUIRE(MatchAccess::rounds(*match).round_number() == round + 1);
            CHECK(MatchAccess::rounds(*match).last_round_faults().empty());
            CHECK(match->checksum() == rig.matches.front()->checksum());
        }
    }
}

TEST_CASE("a Settle surrender finishes recording as soon as the private match stops", "[game][online][simultaneous]") {
    constexpr std::uint8_t TURN_SECONDS = 20;
    SimultaneousRig rig(2, TURN_SECONDS);
    Match& host = *rig.matches[0];
    REQUIRE(MatchAccess::rounds(host).start_recording_stage());
    Devices keys;
    constexpr std::uint64_t TURN_MS = std::uint64_t{TURN_SECONDS} * 1000;
    for (std::uint64_t now = 0; now < TURN_MS && !MatchAccess::rounds(host).recording_done(); now += FRAME_MS) {
        // Select Surrender after Skip Go, then use it.
        keys.apply(KeyEvent{.key = Key::F12, .down = now == 6000 || now == 6100});
        keys.apply(KeyEvent{.key = Key::SPACE, .down = now == 6200});
        MatchAccess::advance_frame(host, now, keys);
    }
    REQUIRE(MatchAccess::rounds(host).recording_done());
    CHECK_FALSE(MatchAccess::rounds(host).recording_closed_early());
    CHECK(MatchAccess::rounds(host).recording_stage_frames() < MatchAccess::rounds(host).max_round_frames());
    CHECK(MatchAccess::rounds(host).finish_recording_stage().has_value());
}

TEST_CASE("offline matches reject online simultaneous round exchange operations", "[game][online][simultaneous]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::game::LocalChoices choices;
    choices.map = wh::game::seeded_map(1234);
    for (std::int8_t team = 0; team < 2; ++team) {
        wh::assets::Team saved;
        saved.name = wh::assets::make_team_name(std::format("Team {}", team));
        REQUIRE(choices.teams.add(saved, team));
    }

    auto match = Match::start(choices, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                              wh::controls::default_bindings());
    REQUIRE(match.has_value());
    CHECK_FALSE(match->simultaneous());
    CHECK(MatchAccess::rounds(*match).round_number() == 0);
    CHECK(MatchAccess::rounds(*match).online_round_phase() == session::RoundPhase::IDLE);
    CHECK_FALSE(MatchAccess::rounds(*match).submit_online_round(RoundInput{}).has_value());
    CHECK_FALSE(match->recording_left_ms().has_value());
    CHECK_FALSE(MatchAccess::rounds(*match).recording_done());
    CHECK(MatchAccess::rounds(*match).parted_peers().empty());
    CHECK(MatchAccess::rounds(*match).last_round_faults().empty());
}

TEST_CASE("RecordingStage keeps surviving online peers present across active turns", "[game][online][simultaneous]") {
    constexpr std::size_t TABLE_SIZE = 1840;
    constexpr std::uint8_t TABLE_BYTE = 18;
    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::testing::install_library_map(game, LIBRARY_MAP);
    game.write(wh::assets::imgholes_path(LIBRARY_MAP), std::vector<std::uint8_t>(TABLE_SIZE, TABLE_BYTE));

    const auto builtins = wh::testing::folder_builtin_schemes(game.folder().root());
    const OnlineRound round{
        .choices = simultaneous_choices(2, 0), .links = {}, .before = std::nullopt, .rounds_before = 0};
    auto launch = wh::game::online_launch(round, builtins);
    REQUIRE(launch.has_value());
    wh::match_setup::SetupTrace trace;
    auto set_up = wh::game::set_up_online(*launch, game.folder(), trace);
    REQUIRE(set_up.has_value());

    wh::sim::MatchState& state = set_up->built->state;
    REQUIRE(state.setup.network);
    wh::sim::SessionPeers peers;
    peers.present.at(0) = true;
    peers.present.at(1) = true;
    peers.playing.at(0) = true;
    peers.playing.at(1) = true;

    auto resources = wh::game::MatchResources::load(game.folder(), wh::assets::BASE_LANGUAGE,
                                                    std::move(set_up->land_dat), set_up->built->settings, WIDTH);
    REQUIRE(resources.has_value());
    wh::game::MatchWorld world(**resources, set_up->built->settings, state, WIDTH, HEIGHT, {},
                               wh::game::DrawBackend::CPU);
    wh::controls::MatchInput live_input(
        wh::controls::ActionReader(wh::controls::EdgeModel::WA, wh::controls::default_bindings()));

    auto stage = wh::game::RecordingStage::start(
        state, set_up->built->settings, set_up->start_checksum, live_input, **resources, world, nullptr,
        [] { return std::uint64_t{0}; }, WIDTH, HEIGHT, peers);
    REQUIRE(stage.has_value());

    Devices devices;
    devices.apply(KeyEvent{.key = Key::LEFT, .down = true});
    for (int step = 0; step < 60; ++step) {
        stage->get()->begin_frame(devices, {.elapsed = wh::math::Fixed::ONE_RAW});
        REQUIRE(stage->get()->step().steps == 1);
    }

    CHECK(stage->get()->match().data.teams.teams[0].eliminated == 0);
    CHECK(stage->get()->match().data.teams.teams[1].eliminated == 0);
}

namespace {

// Nobody plays the steps before the first round.
struct Nobody final : wh::match_engine::LiveInput {
    explicit Nobody(const wh::sim::SessionPeers& there) : present(there) {}

    std::vector<wh::sim::Command> produce(const wh::sim::MatchState& /*match*/) override { return {}; }

    wh::sim::LocalInput keys(const wh::sim::MatchState& /*match*/) override {
        wh::sim::LocalInput input;
        input.peers = present;
        return input;
    }

    [[nodiscard]] wh::sim::SessionPeers peers() const override { return present; }

    wh::sim::SessionPeers present;
};

// What a player sees of their worm at one step.
struct WormSeen {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t facing = 0;
    std::uint32_t weapon = 0;
    std::int32_t shots = 0;
    std::uint32_t has_turn = 0;

    friend bool operator==(const WormSeen&, const WormSeen&) = default;
};

std::vector<WormSeen> team_worms(const wh::sim::MatchState& match, std::uint32_t team) {
    std::vector<WormSeen> seen;
    for (const auto& node : match.objects) {
        const auto* worm = std::get_if<wh::sim::Worm>(&node.kind);
        if (!node.removed && worm != nullptr && worm->block.team == team) {
            seen.push_back({.x = worm->entity.block.x.raw(),
                            .y = worm->entity.block.y.raw(),
                            .facing = worm->block.facing,
                            .weapon = worm->block.weapon,
                            .shots = worm->block.shots,
                            .has_turn = worm->block.has_turn});
        }
    }

    return seen;
}

}  // namespace

TEST_CASE("the play-out shows an Immediate turn as its player saw it while recording it",
          "[game][online][simultaneous]") {
    constexpr std::size_t TABLE_SIZE = 1840;
    constexpr std::uint8_t TABLE_BYTE = 18;
    constexpr std::uint8_t TURN_SECONDS = 4;
    constexpr std::uint8_t RETREAT_SECONDS = 3;
    // The time is up after 200 frames.
    static constexpr int EARLY = 80;
    static constexpr int LATE = 190;

    using wh::sim::Weapon;

    struct Shot {
        Weapon weapon;
        Key group;
        int held;  // frames the fire key stays down
    };

    const Shot shot = GENERATE(Shot{Weapon::BAZOOKA, Key::F1, 30}, Shot{Weapon::GRENADE, Key::F2, 30},
                               Shot{Weapon::SHOTGUN, Key::F3, 2}, Shot{Weapon::HANDGUN, Key::F3, 2},
                               Shot{Weapon::UZI, Key::F3, 2}, Shot{Weapon::MINIGUN, Key::F3, 2},
                               Shot{Weapon::FIRE_PUNCH, Key::F4, 2}, Shot{Weapon::DYNAMITE, Key::F5, 2});
    const int fires_at = GENERATE(EARLY, LATE);
    CAPTURE(std::to_underlying(shot.weapon), fires_at);

    SyntheticGame game;
    wh::testing::install_match_files(game, wh::testing::Sky::PAINTED, wh::testing::WindArrows::DRAWN,
                                     wh::testing::animated_worm_sprites());
    wh::testing::install_library_map(game, LIBRARY_MAP);
    game.write(wh::assets::imgholes_path(LIBRARY_MAP), std::vector<std::uint8_t>(TABLE_SIZE, TABLE_BYTE));

    OnlineChoices choices = simultaneous_choices(2, 0, TURN_SECONDS, wh::assets::WormheadTurnEndPolicy::IMMEDIATE);
    choices.scheme.at(std::to_underlying(SchemeOption::RETREAT_TIME)) = RETREAT_SECONDS;
    for (std::size_t weapon = 0; weapon < wh::assets::SCHEME_WEAPON_COUNT; ++weapon) {
        constexpr std::size_t DELAY = 2;
        constexpr std::uint8_t UNLIMITED = 10;
        const std::size_t settings = wh::assets::SCHEME_WEAPONS_OFFSET + 4 * weapon;
        choices.scheme.at(settings) = UNLIMITED;
        choices.scheme.at(settings + DELAY) = 0;
    }

    const auto builtins = wh::testing::folder_builtin_schemes(game.folder().root());
    auto launch = wh::game::online_launch(
        OnlineRound{.choices = choices, .links = {}, .before = std::nullopt, .rounds_before = 0}, builtins);
    REQUIRE(launch.has_value());
    wh::match_setup::SetupTrace trace;
    auto set_up = wh::game::set_up_online(*launch, game.folder(), trace);
    REQUIRE(set_up.has_value());

    wh::sim::SessionPeers peers;
    for (const std::size_t slot : {std::size_t{0}, std::size_t{1}}) {
        peers.present.at(slot) = true;
        peers.playing.at(slot) = true;
    }

    const auto clock = [] { return std::uint64_t{0}; };
    wh::match_engine::EngineOptions options;
    options.clock = clock;
    wh::match_engine::Engine before(std::move(set_up->built->state), set_up->start_checksum, std::move(options));
    Nobody nobody(peers);
    constexpr int MOST_STEPS = 1000;
    for (int step = 0; step < MOST_STEPS && !wh::sim::round_waiting(before.match()); ++step) {
        before.frame(nobody);
    }
    before.set_live_input(nullptr);
    REQUIRE(wh::sim::round_waiting(before.match()));

    auto resources = wh::game::MatchResources::load(game.folder(), wh::assets::BASE_LANGUAGE,
                                                    std::move(set_up->land_dat), set_up->built->settings, WIDTH);
    REQUIRE(resources.has_value());
    wh::game::MatchWorld world(**resources, set_up->built->settings, before.match(), WIDTH, HEIGHT, {},
                               wh::game::DrawBackend::CPU);
    const wh::controls::MatchInput live_input(
        wh::controls::ActionReader(wh::controls::EdgeModel::WA, wh::controls::default_bindings()));
    auto stage = wh::game::RecordingStage::start(before.match(), set_up->built->settings, set_up->start_checksum,
                                                 live_input, **resources, world, nullptr, clock, WIDTH, HEIGHT, peers);
    REQUIRE(stage.has_value());

    const auto key = [](Devices& devices, Key which, bool down) {
        devices.apply(KeyEvent{.key = which, .down = down});
    };
    Devices devices;
    std::vector<std::vector<WormSeen>> recorded;
    for (int step = 0; step < MOST_STEPS && !stage->get()->over(); ++step) {
        constexpr int PICKS_AT = 10;
        constexpr int WALKS_AT = 40;
        constexpr int WALK_FRAMES = 25;
        // The weapon's key goes through its group until the weapon comes up.
        if (step >= PICKS_AT && step < WALKS_AT) {
            const auto worms = team_worms(stage->get()->match(), 1);
            const bool in_hand = std::ranges::any_of(worms, [&](const WormSeen& worm) {
                return worm.has_turn != 0 && worm.weapon == static_cast<std::uint32_t>(shot.weapon);
            });
            key(devices, shot.group, !in_hand && step % 2 == 0);
        }
        if (step == WALKS_AT || step == WALKS_AT + WALK_FRAMES) {
            key(devices, Key::LEFT, step == WALKS_AT);
        }
        if (step == fires_at || step == fires_at + shot.held) {
            key(devices, Key::SPACE, step == fires_at);
        }

        stage->get()->begin_frame(devices, {.elapsed = wh::math::Fixed::ONE_RAW});
        REQUIRE(stage->get()->step().steps == 1);
        recorded.push_back(team_worms(stage->get()->match(), 1));
    }
    REQUIRE(stage->get()->over());

    wh::game::RoundPlayback playback(before.match(), {{.team = 1, .frames = stage->get()->log()}}, 1,
                                     {.panel_line_height = resources->get()->panel_line_height()});
    playback.set_peers(peers);

    struct Listener final : wh::sim::MatchObserver {
        void on_event(const wh::sim::MatchEvent& event) noexcept override { playback->on_event(event); }

        wh::game::RoundPlayback* playback = nullptr;
    } listener;

    listener.playback = &playback;
    wh::match_engine::EngineOptions play_options;
    play_options.clock = clock;
    play_options.observer = &listener;
    wh::match_engine::Engine play_out(wh::sim::MatchState(before.match()), set_up->start_checksum,
                                      std::move(play_options));
    std::int32_t shots = 0;
    for (std::size_t step = 0; step < recorded.size(); ++step) {
        CAPTURE(step);
        REQUIRE(play_out.frame(playback) == 1);
        const auto played = team_worms(play_out.match(), 1);
        REQUIRE(played.size() == recorded[step].size());
        for (std::size_t worm = 0; worm < played.size(); ++worm) {
            CAPTURE(worm);
            REQUIRE(played[worm].x == recorded[step][worm].x);
            REQUIRE(played[worm].y == recorded[step][worm].y);
            REQUIRE((played[worm] == recorded[step][worm]));
            shots = std::max(shots, played[worm].shots);
        }
    }
    CHECK(shots > 0);
    play_out.set_live_input(nullptr);
}

TEST_CASE("RoundPlayback keeps pre-leave peers for frame 0 initial surrenders and switches after",
          "[game][online][simultaneous]") {
    using wh::controls::testing::InputMatch;
    namespace sim = wh::sim;

    InputMatch match(2);
    sim::SessionPeers before;
    before.present.at(0) = true;
    before.present.at(1) = true;
    before.playing.at(0) = true;
    before.playing.at(1) = true;

    sim::SessionPeers after = before;
    after.present.at(1) = false;
    after.playing.at(1) = false;

    wh::game::RoundPlayback playback(match.state, {}, 0);
    playback.set_initial_commands({sim::Command{.id = sim::MessageId::SURRENDER, .payload = {2}, .size = 4}});
    playback.set_peers(after, before);

    CHECK(playback.peers().playing.at(1));
    CHECK(playback.keys(match.state).peers.playing.at(1));

    const auto commands = playback.produce(match.state);
    REQUIRE(commands.size() == 1);
    CHECK(commands[0].id == sim::MessageId::SURRENDER);

    CHECK_FALSE(playback.peers().playing.at(1));
    CHECK_FALSE(playback.peers().present.at(1));
    CHECK_FALSE(playback.keys(match.state).peers.playing.at(1));
    CHECK_FALSE(playback.keys(match.state).peers.present.at(1));
}

TEST_CASE("a play-out lets go of the Fire a recording ended with", "[game][online][simultaneous]") {
    using wh::controls::Action;
    using wh::controls::ActionFrame;
    using wh::controls::testing::InputMatch;
    namespace sim = wh::sim;

    InputMatch match(2);
    match.team(1).block.weapon = sim::Weapon::BAZOOKA;
    ActionFrame held;
    held.held.set(Action::FIRE);
    RoundInput host{.team = 1, .frames = {.frames = {held}}};
    RoundInput guest{.team = 2, .frames = {.frames = {{}, {}, {}}}};

    const bool released_in_log = GENERATE(false, true);
    if (released_in_log) {
        host.frames.frames.emplace_back();
    }

    wh::game::RoundPlayback playback(match.state, {host, guest}, 1);
    const auto first = playback.produce(match.state);
    REQUIRE(std::ranges::contains(first, sim::MessageId::FIRE, &sim::Command::id));
    match.set_state(sim::WormState::CHARGING);
    match.record().turn_running = 1;
    REQUIRE_FALSE(playback.done());

    const auto second = playback.produce(match.state);
    CHECK(std::ranges::contains(second, sim::MessageId::FIRE_RELEASED, &sim::Command::id));
    CHECK_FALSE(playback.done());
    const auto third = playback.produce(match.state);
    CHECK_FALSE(std::ranges::contains(third, sim::MessageId::FIRE_RELEASED, &sim::Command::id));
    CHECK(playback.done());
}

TEST_CASE("Escape menu during simultaneous wait offers only Quit, closes on transitions and finishes Quit fade",
          "[game][online][simultaneous]") {
    SimultaneousRig rig(2);
    std::uint64_t now_ms = 0;

    auto press_escape = [&](Match& match, Devices& devices) {
        devices.apply(KeyEvent{.key = Key::ESCAPE, .down = true});
        MatchAccess::advance_frame(match, now_ms, devices);
        now_ms += FRAME_MS;
        devices.apply(KeyEvent{.key = Key::ESCAPE, .down = false});
        MatchAccess::advance_frame(match, now_ms, devices);
        now_ms += FRAME_MS;
    };

    auto click = [&](Match& match, Devices& devices, std::int32_t dy) {
        devices.apply(wh::controls::PointerMotion{.dx = 0, .dy = dy});
        devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = true});
        MatchAccess::advance_frame(match, now_ms, devices);
        now_ms += FRAME_MS;
        devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = false});
        MatchAccess::advance_frame(match, now_ms, devices);
        now_ms += FRAME_MS;
    };

    // Open Escape while waiting in COMMITTING: only Quit opens a confirmation.
    Devices host_devices;
    press_escape(*rig.matches[0], host_devices);
    REQUIRE(rig.matches[0]->escape_menu() == wh::game::EscapeMenuShown::MENU);

    click(*rig.matches[0], host_devices, -1000);
    int confirm_bands = 0;
    bool in_band = false;
    bool volume_set = false;
    for (int step = 0; step < 500 && !volume_set; ++step) {
        click(*rig.matches[0], host_devices, 2);
        if (rig.matches[0]->take_minimise()) {
            // Online Minimise closes the Escape menu; reopen to keep scanning.
            press_escape(*rig.matches[0], host_devices);
        }

        volume_set = rig.matches[0]->take_volume().has_value();
        if (rig.matches[0]->escape_menu() == wh::game::EscapeMenuShown::CONFIRMATION) {
            if (!in_band) {
                ++confirm_bands;
                in_band = true;
            }
            press_escape(*rig.matches[0], host_devices);
        } else {
            in_band = false;
        }
    }
    REQUIRE(volume_set);
    CHECK(confirm_bands == 1);

    // Starting RecordingStage closes an open Escape menu automatically.
    REQUIRE(rig.matches[0]->escape_menu() == wh::game::EscapeMenuShown::MENU);
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).start_recording_stage().has_value());
    CHECK(rig.matches[0]->escape_menu() == wh::game::EscapeMenuShown::NONE);
    auto host_input = MatchAccess::rounds(*rig.matches[0]).finish_recording_stage();
    REQUIRE(host_input.has_value());

    // Starting play-out closes an open Escape menu on the client automatically.
    const RoundInput guest_input = rig.record(1, Key::RIGHT, now_ms, 4);
    now_ms += 5 * FRAME_MS;
    Devices guest_devices;
    press_escape(*rig.matches[1], guest_devices);
    REQUIRE(rig.matches[1]->escape_menu() == wh::game::EscapeMenuShown::MENU);
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round(*host_input));
    REQUIRE(MatchAccess::rounds(*rig.matches[1]).submit_online_round(guest_input));
    for (int tick = 0; tick < 400 && (MatchAccess::rounds(*rig.matches[0]).round_number() == 0 ||
                                      MatchAccess::rounds(*rig.matches[1]).round_number() == 0);
         ++tick) {
        rig.advance_all(now_ms);
    }
    REQUIRE(MatchAccess::rounds(*rig.matches[1]).round_number() == 1);
    CHECK(rig.matches[1]->escape_menu() == wh::game::EscapeMenuShown::NONE);

    // Confirming Quit during simultaneous wait fades cleanly to ROUND_ENDED.
    press_escape(*rig.matches[0], host_devices);
    REQUIRE(rig.matches[0]->escape_menu() == wh::game::EscapeMenuShown::MENU);
    click(*rig.matches[0], host_devices, 1000);
    static_cast<void>(rig.matches[0]->take_volume());
    for (int step = 0; step < 500 && rig.matches[0]->escape_menu() == wh::game::EscapeMenuShown::MENU; ++step) {
        click(*rig.matches[0], host_devices, -2);
    }
    REQUIRE(rig.matches[0]->escape_menu() == wh::game::EscapeMenuShown::CONFIRMATION);
    click(*rig.matches[0], host_devices, 0);
    CHECK(rig.matches[0]->escape_menu() == wh::game::EscapeMenuShown::NONE);
    // What the host has still to send goes first.
    for (int tick = 0; tick < 200 && !rig.matches[0]->end(); ++tick) {
        MatchAccess::advance_frame(*rig.matches[0], now_ms, host_devices);
        rig.wires[0].pump();
        now_ms += FRAME_MS;
    }
    REQUIRE(rig.matches[0]->end().has_value());
    CHECK(rig.matches[0]->end() == wh::game::MatchEnd::ROUND_ENDED);
}

TEST_CASE("online simultaneous play-out checksums stay independent of display cadence past 500 idle frames",
          "[game][online][simultaneous]") {
    SimultaneousRig rig(3, 30);
    wh::controls::ActionLog idle_log;
    idle_log.frames.resize(520);
    for (std::size_t slot = 0; slot < 3; ++slot) {
        REQUIRE(MatchAccess::rounds(*rig.matches[slot])
                    .submit_online_round({.team = static_cast<std::int32_t>(slot + 1), .frames = idle_log},
                                         nonce_for(static_cast<std::uint8_t>(10 + slot))));
    }

    Devices idle;
    std::array<std::uint64_t, 3> clock_ms{0, 0, 0};
    // Pump commit-reveal at 50 Hz until all peers start play-out.
    for (int tick = 0; tick < 60 && (!MatchAccess::rounds(*rig.matches[0]).playing_out() ||
                                     !MatchAccess::rounds(*rig.matches[1]).playing_out() ||
                                     !MatchAccess::rounds(*rig.matches[2]).playing_out());
         ++tick) {
        for (StreamWire& wire : rig.wires) {
            wire.pump();
        }
        for (std::size_t slot = 0; slot < 3; ++slot) {
            MatchAccess::advance_frame(*rig.matches[slot], clock_ms[slot], idle);
            clock_ms[slot] += FRAME_MS;
        }
    }
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).playing_out());
    REQUIRE(MatchAccess::rounds(*rig.matches[1]).playing_out());
    REQUIRE(MatchAccess::rounds(*rig.matches[2]).playing_out());

    // Advance peer 0 at 50 Hz, peer 1 at ~144 Hz (7 ms), and peer 2 after a
    // 600 ms stall in 80 ms catch-up bursts.
    std::uint64_t peer2_delay = 600;
    for (int step = 0; step < 3000 && MatchAccess::rounds(*rig.matches[0]).round_number() == 0; ++step) {
        MatchAccess::advance_frame(*rig.matches[0], clock_ms[0], idle);
        clock_ms[0] += FRAME_MS;
    }
    for (int step = 0; step < 6000 && MatchAccess::rounds(*rig.matches[1]).round_number() == 0; ++step) {
        MatchAccess::advance_frame(*rig.matches[1], clock_ms[1], idle);
        clock_ms[1] += 7;
    }
    // Wait with unchanged/advancing display ticks before peer 2 bursts through play-out.
    MatchAccess::advance_frame(*rig.matches[2], clock_ms[2] + peer2_delay, idle);
    clock_ms[2] += peer2_delay;
    for (int step = 0; step < 1000 && MatchAccess::rounds(*rig.matches[2]).round_number() == 0; ++step) {
        clock_ms[2] += 80;
        MatchAccess::advance_frame(*rig.matches[2], clock_ms[2], idle);
    }

    REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    REQUIRE(MatchAccess::rounds(*rig.matches[1]).round_number() == 1);
    REQUIRE(MatchAccess::rounds(*rig.matches[2]).round_number() == 1);
    CHECK(rig.matches[0]->steps() == rig.matches[1]->steps());
    CHECK(rig.matches[0]->steps() == rig.matches[2]->steps());
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
    CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
}

TEST_CASE("online simultaneous reveal deadline follows 50 Hz time rather than display FPS",
          "[game][online][simultaneous]") {
    SimultaneousRig rig(2);
    std::uint64_t now_ms = 0;
    const RoundInput empty_host{.team = 1, .frames = {}};
    const RoundInput empty_peer{.team = 2, .frames = {}};
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round(empty_host, nonce_for(1)));
    REQUIRE(MatchAccess::rounds(*rig.matches[1]).submit_online_round(empty_peer, nonce_for(2)));

    Devices idle;
    MatchAccess::advance_frame(*rig.matches[1], now_ms, idle);
    rig.wires[0].pump();
    MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);

    // 600 calls at unchanged timestamp do not advance the reveal deadline.
    for (int call = 0; call < 600; ++call) {
        MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
    }
    CHECK(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);

    // ~144 Hz calls (7 ms steps) for 29 s exceed 1500 calls without timing out.
    const std::uint64_t start_ms = now_ms;
    while (now_ms - start_ms < REVEAL_WAIT_MS - 1000) {
        now_ms += 7;
        MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
    }
    CHECK(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);

    // Crossing 30 s (1500 ticks at 50 Hz) times out peer 1 cleanly.
    while (now_ms - start_ms < REVEAL_WAIT_MS + 500 &&
           MatchAccess::rounds(*rig.matches[0]).last_round_faults().empty()) {
        now_ms += 7;
        MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
    }
    CHECK(now_ms - start_ms >= REVEAL_WAIT_MS - 100);
    CHECK(now_ms - start_ms < REVEAL_WAIT_MS + 500);
    CHECK(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});

    // Also verify 30 Hz cadence (33 ms steps) fires near 30 s rather than 49.5 s.
    SimultaneousRig rig30(2);
    std::uint64_t now30 = 0;
    REQUIRE(MatchAccess::rounds(*rig30.matches[0]).submit_online_round(empty_host, nonce_for(3)));
    REQUIRE(MatchAccess::rounds(*rig30.matches[1]).submit_online_round(empty_peer, nonce_for(4)));
    MatchAccess::advance_frame(*rig30.matches[1], now30, idle);
    rig30.wires[0].pump();
    MatchAccess::advance_frame(*rig30.matches[0], now30, idle);
    REQUIRE(MatchAccess::rounds(*rig30.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    while (now30 < REVEAL_WAIT_MS + 1000 && MatchAccess::rounds(*rig30.matches[0]).last_round_faults().empty()) {
        now30 += 33;
        MatchAccess::advance_frame(*rig30.matches[0], now30, idle);
    }
    CHECK(MatchAccess::rounds(*rig30.matches[0]).online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(now30 >= REVEAL_WAIT_MS - 100);
    CHECK(now30 < REVEAL_WAIT_MS + 1000);
    CHECK(MatchAccess::rounds(*rig30.matches[0]).last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});
}

TEST_CASE("a host gives up on a peer that shows progress but keeps its recording back",
          "[game][online][simultaneous]") {
    const auto turn_end =
        GENERATE(wh::assets::WormheadTurnEndPolicy::SETTLE, wh::assets::WormheadTurnEndPolicy::IMMEDIATE);
    // A recording of several chunks, and a peer that commits to it.
    constexpr std::uint16_t FRAMES = 1500;
    session::RoundTeamInput team{.team = 2, .frame_count = FRAMES, .frames = {}};
    for (std::uint16_t index = 0; index < FRAMES; ++index) {
        session::RoundActionFrame frame;
        frame.frame_index = index;
        frame.elapsed = index + 1;
        frame.held = {std::uint64_t{index} * 0x1111ULL, std::uint64_t{1} << (index % 40)};
        team.frames.push_back(frame);
    }
    const session::RoundPayload payload{.round = 0, .teams = {std::move(team)}};
    const auto bytes = session::encode_round_payload(payload, {.expected_round = 0, .sender_slot = 1}).value();
    const auto nonce = nonce_for(99);
    const auto chunks = session::chunk_round_reveal(0, nonce, bytes).value();
    REQUIRE(chunks.size() > 4);

    SimultaneousRig rig(2, 30, turn_end);
    Match& host = *rig.matches[0];
    const auto from_peer = [&rig](std::span<const std::uint8_t> message) {
        rig.wires[0].host_end.push(wh::protocol::framing::frame(
            wh::protocol::framing::Channel::GAME,
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, message)));
    };
    Devices idle;
    std::uint64_t now_ms = 0;
    REQUIRE(MatchAccess::rounds(host).submit_online_round(RoundInput{.team = 1, .frames = {}}, nonce_for(9)));
    from_peer(session::encode_commit({.round = 0, .hash = session::round_commit_hash(0, 1, nonce, bytes)}));
    MatchAccess::advance_frame(host, now_ms, idle);
    REQUIRE(MatchAccess::rounds(host).online_round_phase() == session::RoundPhase::REVEALING);

    constexpr std::uint64_t SECOND_MS = 1000;
    constexpr std::uint64_t STEP_MS = 200;
    std::uint64_t given_up_ms = 0;
    SECTION("only its progress comes, each second") {
        given_up_ms = REVEAL_WAIT_MS;
        while (now_ms < given_up_ms + SECOND_MS && MatchAccess::rounds(host).last_round_faults().empty()) {
            if (now_ms % SECOND_MS == 0) {
                from_peer(session::encode_progress({.round = 0}));
            }

            now_ms += STEP_MS;
            MatchAccess::advance_frame(host, now_ms, idle);
        }
    }
    SECTION("a chunk of it comes every twenty seconds") {
        constexpr std::uint64_t CHUNK_EVERY_MS = 20'000;
        std::size_t sent = 0;
        given_up_ms = 2 * REVEAL_WAIT_MS;
        while (now_ms < given_up_ms + SECOND_MS && MatchAccess::rounds(host).last_round_faults().empty()) {
            if (now_ms % CHUNK_EVERY_MS == 0) {
                from_peer(chunks.at(sent));
                ++sent;
            }

            now_ms += STEP_MS;
            MatchAccess::advance_frame(host, now_ms, idle);
        }
    }
    CHECK(now_ms >= given_up_ms);
    CHECK(now_ms < given_up_ms + SECOND_MS);
    CHECK(MatchAccess::rounds(host).online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(MatchAccess::rounds(host).last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});
}

TEST_CASE("a client eventually leaves a host that never finishes loading", "[game][online][simultaneous]") {
    const auto turn_end =
        GENERATE(wh::assets::WormheadTurnEndPolicy::SETTLE, wh::assets::WormheadTurnEndPolicy::IMMEDIATE);
    SimultaneousRig rig(2, 2, turn_end);
    auto& client = *rig.matches[1];
    Devices idle;
    constexpr std::uint64_t MINUTE_MS = 60'000;
    for (std::uint64_t now = 0; now <= 2 * MINUTE_MS && !client.end(); now += FRAME_MS) {
        MatchAccess::advance_frame(client, now, idle);
        if (now == MINUTE_MS) {
            REQUIRE_FALSE(client.end());
        }
    }
    CHECK(client.end() == wh::game::MatchEnd::HOST_LOST);
}

TEST_CASE("host loss ends online simultaneous clients as HOST_LOST without counting a winner",
          "[game][online][simultaneous]") {
    SimultaneousRig rig(3);
    Devices idle;
    std::uint64_t now_ms = 0;

    // Client 1 loses host while COMMITTING.
    rig.wires[0].host_end.lost();
    rig.wires[0].client_end.lost();
    for (int tick = 0; tick < 60 && !rig.matches[1]->end(); ++tick) {
        MatchAccess::advance_frame(*rig.matches[1], now_ms, idle);
        now_ms += FRAME_MS;
    }
    REQUIRE(rig.matches[1]->end() == wh::game::MatchEnd::HOST_LOST);
    const auto ended1 = rig.matches[1]->finish_online(1);
    REQUIRE(ended1.has_value());
    CHECK(ended1.value().over.end == lobby::RoundEnd::UNFINISHED);
    CHECK_FALSE(ended1.value().over.counted);
    CHECK_FALSE(ended1.value().played.has_value());

    // Client 2 loses host while REVEALING (withhold client 2's reveal so
    // neither host nor client can finalize round 0 before disconnect).
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round({.team = 1, .frames = {}}, nonce_for(1)));
    REQUIRE(MatchAccess::rounds(*rig.matches[2]).submit_online_round({.team = 3, .frames = {}}, nonce_for(3)));
    MatchAccess::advance_frame(*rig.matches[2], now_ms, idle);
    rig.wires[1].pump();
    MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
    // Only pump host -> client 2 (CLOSE_LIST); hold client 2 -> host (reveal).
    const auto to_client2 = rig.wires[1].host_end.take_outgoing();
    if (!to_client2.empty()) {
        rig.wires[1].client_end.push(to_client2);
    }
    now_ms += FRAME_MS;
    MatchAccess::advance_frame(*rig.matches[2], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig.matches[2]).online_round_phase() == session::RoundPhase::REVEALING);
    rig.wires[1].host_end.lost();
    rig.wires[1].client_end.lost();
    for (int tick = 0; tick < 60 && !rig.matches[2]->end(); ++tick) {
        now_ms += FRAME_MS;
        MatchAccess::advance_frame(*rig.matches[2], now_ms, idle);
    }
    REQUIRE(rig.matches[2]->end() == wh::game::MatchEnd::HOST_LOST);
    const auto ended2 = rig.matches[2]->finish_online(1);
    REQUIRE(ended2.has_value());
    CHECK(ended2.value().over.end == lobby::RoundEnd::UNFINISHED);
    CHECK_FALSE(ended2.value().over.counted);
    CHECK_FALSE(ended2.value().played.has_value());
}

TEST_CASE("online simultaneous reveal deadline follows true elapsed time at 5 FPS and after long stalls",
          "[game][online][simultaneous]") {
    SimultaneousRig rig5(2);
    std::uint64_t now_ms = 0;
    const RoundInput empty_host{.team = 1, .frames = {}};
    const RoundInput empty_peer{.team = 2, .frames = {}};
    REQUIRE(MatchAccess::rounds(*rig5.matches[0]).submit_online_round(empty_host, nonce_for(1)));
    REQUIRE(MatchAccess::rounds(*rig5.matches[1]).submit_online_round(empty_peer, nonce_for(2)));
    Devices idle;
    MatchAccess::advance_frame(*rig5.matches[1], now_ms, idle);
    rig5.wires[0].pump();
    MatchAccess::advance_frame(*rig5.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig5.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);

    // At 5 FPS (200 ms steps), the 30-second deadline fires near 30 s, not 60 s.
    while (now_ms < REVEAL_WAIT_MS - 200) {
        now_ms += 200;
        MatchAccess::advance_frame(*rig5.matches[0], now_ms, idle);
    }
    CHECK(MatchAccess::rounds(*rig5.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    now_ms += 400;
    MatchAccess::advance_frame(*rig5.matches[0], now_ms, idle);
    CHECK(MatchAccess::rounds(*rig5.matches[0]).online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(MatchAccess::rounds(*rig5.matches[0]).last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});

    // After a single 32-second stall, the deadline fires immediately.
    SimultaneousRig rig_stall(2);
    now_ms = 0;
    REQUIRE(MatchAccess::rounds(*rig_stall.matches[0]).submit_online_round(empty_host, nonce_for(3)));
    REQUIRE(MatchAccess::rounds(*rig_stall.matches[1]).submit_online_round(empty_peer, nonce_for(4)));
    MatchAccess::advance_frame(*rig_stall.matches[1], now_ms, idle);
    rig_stall.wires[0].pump();
    MatchAccess::advance_frame(*rig_stall.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig_stall.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    now_ms += LONG_STALL_MS;
    MatchAccess::advance_frame(*rig_stall.matches[0], now_ms, idle);
    CHECK(MatchAccess::rounds(*rig_stall.matches[0]).online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(MatchAccess::rounds(*rig_stall.matches[0]).last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});

    // A 32-second stall while COMMITTING with the last commit ready to read
    // initializes next_tick_ at 0, catches up into REVEALING without charging
    // the stall to the new deadline, and still times out ~30 s later.
    SimultaneousRig rig_commit_stall(2);
    now_ms = 0;
    REQUIRE(MatchAccess::rounds(*rig_commit_stall.matches[0]).submit_online_round(empty_host, nonce_for(5)));
    REQUIRE(MatchAccess::rounds(*rig_commit_stall.matches[1]).submit_online_round(empty_peer, nonce_for(6)));
    MatchAccess::advance_frame(*rig_commit_stall.matches[0], now_ms, idle);
    MatchAccess::advance_frame(*rig_commit_stall.matches[1], now_ms, idle);
    rig_commit_stall.wires[0].pump();
    REQUIRE(MatchAccess::rounds(*rig_commit_stall.matches[0]).online_round_phase() == session::RoundPhase::COMMITTING);
    now_ms = LONG_STALL_MS;
    MatchAccess::advance_frame(*rig_commit_stall.matches[0], now_ms, idle);
    CHECK(MatchAccess::rounds(*rig_commit_stall.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    CHECK(MatchAccess::rounds(*rig_commit_stall.matches[0]).last_round_faults().empty());
    now_ms = LONG_STALL_MS + REVEAL_WAIT_MS - 200;
    MatchAccess::advance_frame(*rig_commit_stall.matches[0], now_ms, idle);
    CHECK(MatchAccess::rounds(*rig_commit_stall.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    now_ms = LONG_STALL_MS + REVEAL_WAIT_MS + 200;
    MatchAccess::advance_frame(*rig_commit_stall.matches[0], now_ms, idle);
    CHECK(MatchAccess::rounds(*rig_commit_stall.matches[0]).online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(MatchAccess::rounds(*rig_commit_stall.matches[0]).last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});

    // A full many-chunk reveal already buffered in the link before a 32-second
    // stall ends is drained before extra deadline ticks are charged.
    SimultaneousRig rig_buffered(2, 30);
    now_ms = 0;
    constexpr std::uint16_t LARGE_FRAMES = 1500;
    session::RoundTeamInput large_team{.team = 2, .frame_count = LARGE_FRAMES, .frames = {}};
    for (std::uint16_t index = 0; index < LARGE_FRAMES; ++index) {
        session::RoundActionFrame frame;
        frame.frame_index = index;
        frame.elapsed = index + 1;
        frame.step_state = index % 5;
        frame.pan_threshold = static_cast<std::int32_t>(index * 17U);
        frame.motion_dx = static_cast<std::int32_t>(index * 3U) + 1;
        frame.motion_dy = -static_cast<std::int32_t>(index * 2U);
        frame.held = {0x0102030405060708ULL ^ (std::uint64_t{index} * 0x1111ULL), std::uint64_t{1} << (index % 40)};
        frame.repeated = {std::uint64_t{1} << (index % 60), 0};
        large_team.frames.push_back(frame);
    }
    const session::RoundPayload large_payload{.round = 0, .teams = {std::move(large_team)}};
    const auto large_bytes =
        session::encode_round_payload(large_payload, {.expected_round = 0, .sender_slot = 1}).value();
    const auto large_nonce = nonce_for(99);
    const auto large_hash = session::round_commit_hash(0, 1, large_nonce, large_bytes);
    const auto large_chunks = session::chunk_round_reveal(0, large_nonce, large_bytes).value();
    // Far more messages than the session reads in one go.
    REQUIRE(large_chunks.size() > 40);

    REQUIRE(MatchAccess::rounds(*rig_buffered.matches[0]).submit_online_round(empty_host, nonce_for(9)));
    rig_buffered.wires[0].host_end.push(
        wh::protocol::framing::frame(wh::protocol::framing::Channel::GAME,
                                     session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                     session::encode_commit({.round = 0, .hash = large_hash}))));
    MatchAccess::advance_frame(*rig_buffered.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig_buffered.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    for (const auto& chunk : large_chunks) {
        rig_buffered.wires[0].host_end.push(wh::protocol::framing::frame(
            wh::protocol::framing::Channel::GAME,
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunk)));
    }
    now_ms = LONG_STALL_MS;
    MatchAccess::advance_frame(*rig_buffered.matches[0], now_ms, idle);
    CHECK(MatchAccess::rounds(*rig_buffered.matches[0]).last_round_faults().empty());
    CHECK(MatchAccess::rounds(*rig_buffered.matches[0]).online_round_phase() == session::RoundPhase::COMPLETE);

    // On an ordinary 20 ms service tick with one reveal tick remaining, all
    // the already-buffered chunks are still drained before the tick expires.
    SimultaneousRig rig_last_tick(2, 30);
    now_ms = 0;
    REQUIRE(MatchAccess::rounds(*rig_last_tick.matches[0]).submit_online_round(empty_host, nonce_for(10)));
    rig_last_tick.wires[0].host_end.push(
        wh::protocol::framing::frame(wh::protocol::framing::Channel::GAME,
                                     session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                     session::encode_commit({.round = 0, .hash = large_hash}))));
    MatchAccess::advance_frame(*rig_last_tick.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig_last_tick.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    now_ms = REVEAL_WAIT_MS - 20;
    MatchAccess::advance_frame(*rig_last_tick.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig_last_tick.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    for (const auto& chunk : large_chunks) {
        rig_last_tick.wires[0].host_end.push(wh::protocol::framing::frame(
            wh::protocol::framing::Channel::GAME,
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunk)));
    }
    now_ms = REVEAL_WAIT_MS;
    MatchAccess::advance_frame(*rig_last_tick.matches[0], now_ms, idle);
    CHECK(MatchAccess::rounds(*rig_last_tick.matches[0]).last_round_faults().empty());
    CHECK(MatchAccess::rounds(*rig_last_tick.matches[0]).online_round_phase() == session::RoundPhase::COMPLETE);

    // Control packets queued ahead of the many-chunk reveal on the last tick
    // still count as poll progress so the buffered reveal is not expired.
    SimultaneousRig rig_last_tick_ctrl(2, 30);
    now_ms = 0;
    REQUIRE(MatchAccess::rounds(*rig_last_tick_ctrl.matches[0]).submit_online_round(empty_host, nonce_for(11)));
    rig_last_tick_ctrl.wires[0].host_end.push(
        wh::protocol::framing::frame(wh::protocol::framing::Channel::GAME,
                                     session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                     session::encode_commit({.round = 0, .hash = large_hash}))));
    MatchAccess::advance_frame(*rig_last_tick_ctrl.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig_last_tick_ctrl.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    now_ms = REVEAL_WAIT_MS - 20;
    MatchAccess::advance_frame(*rig_last_tick_ctrl.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig_last_tick_ctrl.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    rig_last_tick_ctrl.wires[0].host_end.push(wh::protocol::framing::frame(
        wh::protocol::framing::Channel::GAME,
        session::packet({.slot = 1, .type = session::PacketType::BARRIER_ACK, .value = 0}, {})));
    rig_last_tick_ctrl.wires[0].host_end.push(wh::protocol::framing::frame(
        wh::protocol::framing::Channel::GAME,
        session::packet({.slot = 1, .type = session::PacketType::BARRIER_ACK, .value = 1}, {})));
    for (const auto& chunk : large_chunks) {
        rig_last_tick_ctrl.wires[0].host_end.push(wh::protocol::framing::frame(
            wh::protocol::framing::Channel::GAME,
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunk)));
    }
    now_ms = REVEAL_WAIT_MS;
    MatchAccess::advance_frame(*rig_last_tick_ctrl.matches[0], now_ms, idle);
    CHECK(MatchAccess::rounds(*rig_last_tick_ctrl.matches[0]).last_round_faults().empty());
    CHECK(MatchAccess::rounds(*rig_last_tick_ctrl.matches[0]).online_round_phase() == session::RoundPhase::COMPLETE);

    // More than 16 control packets ahead of a many-chunk reveal defer the final
    // deadline tick until the buffered input finishes draining.
    SimultaneousRig rig_last_tick_ctrl24(2, 30);
    now_ms = 0;
    REQUIRE(MatchAccess::rounds(*rig_last_tick_ctrl24.matches[0]).submit_online_round(empty_host, nonce_for(12)));
    rig_last_tick_ctrl24.wires[0].host_end.push(
        wh::protocol::framing::frame(wh::protocol::framing::Channel::GAME,
                                     session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                     session::encode_commit({.round = 0, .hash = large_hash}))));
    MatchAccess::advance_frame(*rig_last_tick_ctrl24.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig_last_tick_ctrl24.matches[0]).online_round_phase() ==
            session::RoundPhase::REVEALING);
    now_ms = REVEAL_WAIT_MS - 20;
    MatchAccess::advance_frame(*rig_last_tick_ctrl24.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig_last_tick_ctrl24.matches[0]).online_round_phase() ==
            session::RoundPhase::REVEALING);
    for (std::uint32_t count = 0; count < 24; ++count) {
        rig_last_tick_ctrl24.wires[0].host_end.push(wh::protocol::framing::frame(
            wh::protocol::framing::Channel::GAME,
            session::packet({.slot = 1, .type = session::PacketType::BARRIER_ACK, .value = count}, {})));
    }
    for (const auto& chunk : large_chunks) {
        rig_last_tick_ctrl24.wires[0].host_end.push(wh::protocol::framing::frame(
            wh::protocol::framing::Channel::GAME,
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunk)));
    }
    now_ms = REVEAL_WAIT_MS;
    MatchAccess::advance_frame(*rig_last_tick_ctrl24.matches[0], now_ms, idle);
    CHECK(MatchAccess::rounds(*rig_last_tick_ctrl24.matches[0]).last_round_faults().empty());
    MatchAccess::advance_frame(*rig_last_tick_ctrl24.matches[0], now_ms, idle);
    CHECK(MatchAccess::rounds(*rig_last_tick_ctrl24.matches[0]).last_round_faults().empty());
    CHECK(MatchAccess::rounds(*rig_last_tick_ctrl24.matches[0]).online_round_phase() == session::RoundPhase::COMPLETE);

    // Sustained BARRIER_ACK spam across frames cannot keep a round open or
    // prevent REVEAL_TIMEOUT from firing.
    SimultaneousRig rig_spam(2, 30);
    now_ms = 0;
    REQUIRE(MatchAccess::rounds(*rig_spam.matches[0]).submit_online_round(empty_host, nonce_for(16)));
    MatchAccess::advance_frame(*rig_spam.matches[0], now_ms, idle);
    const auto spam_control = [&](std::uint32_t count) {
        for (std::uint32_t index = 0; index < count; ++index) {
            rig_spam.wires[0].host_end.push(wh::protocol::framing::frame(
                wh::protocol::framing::Channel::GAME,
                session::packet({.slot = 1, .type = session::PacketType::BARRIER_ACK, .value = index}, {})));
        }
    };
    for (int second = 0; second < 90 && MatchAccess::rounds(*rig_spam.matches[0]).online_round_phase() ==
                                            session::RoundPhase::COMMITTING;
         ++second) {
        spam_control(200);
        now_ms += 1000;
        MatchAccess::advance_frame(*rig_spam.matches[0], now_ms, idle);
    }
    CHECK(MatchAccess::rounds(*rig_spam.matches[0]).online_round_phase() != session::RoundPhase::COMMITTING);

    SimultaneousRig rig_reveal_spam(2, 30);
    now_ms = 0;
    REQUIRE(MatchAccess::rounds(*rig_reveal_spam.matches[0]).submit_online_round(empty_host, nonce_for(17)));
    rig_reveal_spam.wires[0].host_end.push(
        wh::protocol::framing::frame(wh::protocol::framing::Channel::GAME,
                                     session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                     session::encode_commit({.round = 0, .hash = large_hash}))));
    MatchAccess::advance_frame(*rig_reveal_spam.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig_reveal_spam.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    for (int step = 0; step < 40 && MatchAccess::rounds(*rig_reveal_spam.matches[0]).online_round_phase() ==
                                        session::RoundPhase::REVEALING;
         ++step) {
        for (std::uint32_t index = 0; index < 2000; ++index) {
            rig_reveal_spam.wires[0].host_end.push(wh::protocol::framing::frame(
                wh::protocol::framing::Channel::GAME,
                session::packet({.slot = 1, .type = session::PacketType::BARRIER_ACK, .value = index}, {})));
        }
        now_ms += 1000;
        MatchAccess::advance_frame(*rig_reveal_spam.matches[0], now_ms, idle);
    }
    CHECK(MatchAccess::rounds(*rig_reveal_spam.matches[0]).online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(MatchAccess::rounds(*rig_reveal_spam.matches[0]).last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});
}

TEST_CASE("a recording too large for the wire is sent as far as it fits", "[game][online][simultaneous]") {
    constexpr std::uint8_t TURN_SECONDS = 60;
    SimultaneousRig rig(2, TURN_SECONDS, wh::assets::WormheadTurnEndPolicy::IMMEDIATE);
    // Every frame differs from the last in all a frame holds, by as much as it can.
    RoundInput busy{.team = MatchAccess::rounds(*rig.matches[0]).online_local_team(), .frames = {}};
    for (std::size_t index = 0; index < MatchAccess::rounds(*rig.matches[0]).max_round_frames(); ++index) {
        constexpr std::int32_t FAR = 0x7FFF;
        const bool odd = index % 2 != 0;
        wh::controls::ActionFrame frame;
        frame.engine.elapsed = odd ? 1 : session::ROUND_MAX_FRAME_ELAPSED;
        frame.engine.camera_rest = odd ? FAR : -FAR;
        frame.motion = odd ? wh::controls::PointerMotion{.dx = FAR, .dy = -FAR}
                           : wh::controls::PointerMotion{.dx = -FAR, .dy = FAR};
        for (std::size_t action = 0; action < wh::controls::ACTION_COUNT; ++action) {
            const auto which = static_cast<wh::controls::Action>(action);
            if (odd) {
                frame.held.set(which);
                frame.repeated.set(which);
            }
        }
        busy.frames.frames.push_back(frame);
    }

    // More than halving it until it fits would leave.
    const std::size_t sent = MatchAccess::rounds(*rig.matches[0]).submit_online_round(busy).value();
    CHECK(sent > busy.frames.size() / 2);
    CHECK(sent < busy.frames.size());
    REQUIRE(MatchAccess::rounds(*rig.matches[1]).submit_online_round({.team = 2, .frames = {}}).value() == 0);
    std::uint64_t now_ms = 0;
    constexpr int MOST_TICKS = 20'000;
    for (int tick = 0; tick < MOST_TICKS && (MatchAccess::rounds(*rig.matches[0]).round_number() == 0 ||
                                             MatchAccess::rounds(*rig.matches[1]).round_number() == 0);
         ++tick) {
        rig.advance_all(now_ms);
    }

    CHECK(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[1]).round_number() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[1]).last_round_faults().empty());
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
}

TEST_CASE("omitted client exits RecordingStage automatically when the online round completes",
          "[game][online][simultaneous]") {
    SimultaneousRig rig(2);
    std::uint64_t now_ms = 0;

    REQUIRE(MatchAccess::rounds(*rig.matches[1]).start_recording_stage().has_value());
    REQUIRE(rig.matches[1]->recording_stage());
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round({.team = 1, .frames = {}}, nonce_for(1)));
    rig.close_without_the_others(now_ms);

    for (int tick = 0; tick < 400 && (MatchAccess::rounds(*rig.matches[0]).round_number() == 0 ||
                                      MatchAccess::rounds(*rig.matches[1]).round_number() == 0);
         ++tick) {
        rig.advance_all(now_ms);
    }

    CHECK_FALSE(rig.matches[1]->recording_stage());
    CHECK(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[1]).round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
}

TEST_CASE("host drains final round messages before ROUND_ENDED and drops stalled recipients after limit",
          "[game][online][simultaneous]") {
    auto confirm_quit = [](Match& match, Devices& devices, std::uint64_t& now_ms) {
        auto press_escape = [&] {
            devices.apply(KeyEvent{.key = Key::ESCAPE, .down = true});
            MatchAccess::advance_frame(match, now_ms, devices);
            now_ms += FRAME_MS;
            devices.apply(KeyEvent{.key = Key::ESCAPE, .down = false});
            MatchAccess::advance_frame(match, now_ms, devices);
            now_ms += FRAME_MS;
        };
        auto click = [&](std::int32_t dy) {
            devices.apply(wh::controls::PointerMotion{.dx = 0, .dy = dy});
            devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = true});
            MatchAccess::advance_frame(match, now_ms, devices);
            now_ms += FRAME_MS;
            devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = false});
            MatchAccess::advance_frame(match, now_ms, devices);
            now_ms += FRAME_MS;
        };
        press_escape();
        REQUIRE(match.escape_menu() == wh::game::EscapeMenuShown::MENU);
        click(1000);
        static_cast<void>(match.take_volume());
        for (int step = 0; step < 500 && match.escape_menu() == wh::game::EscapeMenuShown::MENU; ++step) {
            click(-2);
        }
        REQUIRE(match.escape_menu() == wh::game::EscapeMenuShown::CONFIRMATION);
        click(0);
    };

    // Plays the round whose ROUND_FINAL the client never gets to read: its link
    // takes no more once the client's reveal has come.
    const auto block_final = [](SimultaneousRig& blocked, std::uint64_t& now_ms) {
        Devices idle;
        REQUIRE(MatchAccess::rounds(*blocked.matches[0]).submit_online_round({.team = 1, .frames = {}}, nonce_for(1)));
        REQUIRE(MatchAccess::rounds(*blocked.matches[1]).submit_online_round({.team = 2, .frames = {}}, nonce_for(2)));
        for (std::size_t slot : {std::size_t{1}, std::size_t{0}, std::size_t{1}}) {
            MatchAccess::advance_frame(*blocked.matches.at(slot), now_ms, idle);
            blocked.wires[0].pump();
            now_ms += FRAME_MS;
        }

        REQUIRE(MatchAccess::rounds(*blocked.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
        blocked.wires[0].host_end.set_unsent(4096);
    };

    // Case 1: throttled peer clears backlog during final drain; ROUND_FINAL arrives before ROUND_ENDED.
    SimultaneousRig rig(2);
    std::uint64_t now_ms = 0;
    Devices host_devices;
    block_final(rig, now_ms);
    for (int tick = 0; tick < 400 && MatchAccess::rounds(*rig.matches[0]).round_number() == 0; ++tick) {
        now_ms += FRAME_MS;
        MatchAccess::advance_frame(*rig.matches[0], now_ms, host_devices);
    }
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    confirm_quit(*rig.matches[0], host_devices, now_ms);
    for (int tick = 0; tick < 80; ++tick) {
        now_ms += FRAME_MS;
        MatchAccess::advance_frame(*rig.matches[0], now_ms, host_devices);
    }
    // Fade finished (50 frames), yet ROUND_ENDED waits while ROUND_FINAL is blocked.
    CHECK_FALSE(rig.matches[0]->end().has_value());
    rig.wires[0].host_end.set_unsent(0);
    for (int tick = 0; tick < 10 && !rig.matches[0]->end(); ++tick) {
        now_ms += FRAME_MS;
        MatchAccess::advance_frame(*rig.matches[0], now_ms, host_devices);
        rig.wires[0].pump();
    }
    CHECK(rig.matches[0]->end() == wh::game::MatchEnd::ROUND_ENDED);
    CHECK(rig.wires[0].host_end.connected());
    CHECK(rig.matches[0]->finish_online(1).has_value());

    // Case 2: permanently stalled peer is disconnected once the 10-second final drain expires.
    SimultaneousRig stalled(2);
    std::uint64_t now2 = 0;
    Devices host_devices2;
    block_final(stalled, now2);
    for (int tick = 0; tick < 400 && MatchAccess::rounds(*stalled.matches[0]).round_number() == 0; ++tick) {
        now2 += FRAME_MS;
        MatchAccess::advance_frame(*stalled.matches[0], now2, host_devices2);
    }
    REQUIRE(MatchAccess::rounds(*stalled.matches[0]).round_number() == 1);
    confirm_quit(*stalled.matches[0], host_devices2, now2);
    for (int tick = 0; tick < 80; ++tick) {
        now2 += FRAME_MS;
        MatchAccess::advance_frame(*stalled.matches[0], now2, host_devices2);
    }
    CHECK_FALSE(stalled.matches[0]->end().has_value());
    now2 += 12000;
    MatchAccess::advance_frame(*stalled.matches[0], now2, host_devices2);
    CHECK_FALSE(stalled.wires[0].host_end.connected());
    CHECK(stalled.matches[0]->end() == wh::game::MatchEnd::ROUND_ENDED);
    CHECK(stalled.matches[0]->finish_online(1).has_value());
}

TEST_CASE("online simultaneous rounds enforce the scheme's turn duration symmetrically",
          "[game][online][simultaneous]") {
    SimultaneousRig rig(2, 10);
    CHECK(MatchAccess::rounds(*rig.matches[0]).max_round_frames() == 500);

    wh::controls::ActionLog at_limit;
    at_limit.frames.resize(500);
    wh::controls::ActionLog over_limit;
    over_limit.frames.resize(501);
    CHECK_FALSE(
        MatchAccess::rounds(*rig.matches[0]).submit_online_round({.team = 1, .frames = over_limit}).has_value());
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round({.team = 1, .frames = at_limit}).has_value());

    // Remote peer sends a 501-frame reveal bypassing local validation; host rejects it.
    session::RoundValidation wire_rules;
    wire_rules.expected_round = 0;
    wire_rules.sender_slot = 1;
    wire_rules.max_frames = static_cast<std::uint16_t>(session::ROUND_MAX_FRAMES);
    const session::RoundPayload bad_payload{.round = 0, .teams = {{.team = 2, .frame_count = 501, .frames = {}}}};
    const auto bad_bytes = session::encode_round_payload(bad_payload, wire_rules).value();
    const session::RoundNonce bad_nonce = nonce_for(77);
    const auto bad_hash = session::round_commit_hash(0, 1, bad_nonce, bad_bytes);
    const auto bad_chunks = session::chunk_round_reveal(0, bad_nonce, bad_bytes).value();

    rig.wires[0].host_end.push(
        wh::protocol::framing::frame(wh::protocol::framing::Channel::GAME,
                                     session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                     session::encode_commit({.round = 0, .hash = bad_hash}))));
    Devices idle;
    std::uint64_t now_ms = 0;
    MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);

    for (const auto& chunk : bad_chunks) {
        rig.wires[0].host_end.push(wh::protocol::framing::frame(
            wh::protocol::framing::Channel::GAME,
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunk)));
    }
    for (int tick = 0; tick < 60 && MatchAccess::rounds(*rig.matches[0]).last_round_faults().empty(); ++tick) {
        now_ms += FRAME_MS;
        MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
    }
    CHECK(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::INVALID_REVEAL}});
}

TEST_CASE("online simultaneous Immediate stays in sync across rounds with a shot in flight",
          "[game][online][simultaneous]") {
    const auto record_bazooka = [](SimultaneousRig& rig, std::size_t slot, std::uint64_t start_ms) {
        Match& match = *rig.matches.at(slot);
        REQUIRE(MatchAccess::rounds(match).start_recording_stage().has_value());
        Devices devices;
        std::uint64_t now = start_ms;
        // Select Bazooka (F1), hold Space briefly, then release so the shot is
        // still flying when Round 1's recorded input ends.
        devices.apply(KeyEvent{.key = Key::F1, .down = true});
        MatchAccess::advance_frame(match, now, devices);
        now += FRAME_MS;
        devices.apply(KeyEvent{.key = Key::F1, .down = false});
        MatchAccess::advance_frame(match, now, devices);
        now += FRAME_MS;
        devices.apply(KeyEvent{.key = Key::SPACE, .down = true});
        for (int step = 0; step < 5; ++step) {
            MatchAccess::advance_frame(match, now, devices);
            now += FRAME_MS;
        }
        devices.apply(KeyEvent{.key = Key::SPACE, .down = false});
        for (int step = 0; step < 2; ++step) {
            MatchAccess::advance_frame(match, now, devices);
            now += FRAME_MS;
        }
        auto recorded = MatchAccess::rounds(match).finish_recording_stage();
        REQUIRE(recorded.has_value());
        return std::move(*recorded);
    };

    // SETTLE holds Round 1's play-out until the bazooka lands and settles;
    // IMMEDIATE advances into Round 2 right after Round 1's input frames.
    SimultaneousRig settle(2, 10, wh::assets::WormheadTurnEndPolicy::SETTLE);
    SimultaneousRig immediate(2, 10, wh::assets::WormheadTurnEndPolicy::IMMEDIATE);

    for (auto& match : immediate.matches) {
        // The SDL frame operations expose explosion lighting without needing a GPU.
        match->set_backend(wh::game::DrawBackend::SDL);
    }

    const auto run_round = [](SimultaneousRig& rig, std::uint64_t& now_ms, std::uint32_t expected_round,
                              const RoundInput& host_input, const RoundInput& guest_input) {
        REQUIRE(MatchAccess::rounds(*rig.matches[0])
                    .submit_online_round(host_input, nonce_for(static_cast<std::uint8_t>(10 + expected_round))));
        REQUIRE(MatchAccess::rounds(*rig.matches[1])
                    .submit_online_round(guest_input, nonce_for(static_cast<std::uint8_t>(30 + expected_round))));
        CAPTURE(expected_round, rig.matches[0]->backend());
        std::array<bool, 2> saw_blast{};
        for (int tick = 0; tick < 600 && (MatchAccess::rounds(*rig.matches[0]).round_number() == expected_round ||
                                          MatchAccess::rounds(*rig.matches[1]).round_number() == expected_round);
             ++tick) {
            rig.advance_all(now_ms);
            for (std::size_t peer = 0; peer < saw_blast.size(); ++peer) {
                if (!saw_blast.at(peer) && rig.matches.at(peer)->backend() == wh::game::DrawBackend::SDL) {
                    saw_blast.at(peer) = !rig.matches.at(peer)->frame().effects.lights.empty();
                }
            }
        }
        REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == expected_round + 1);
        REQUIRE(MatchAccess::rounds(*rig.matches[1]).round_number() == expected_round + 1);
        CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults().empty());
        CHECK(MatchAccess::rounds(*rig.matches[1]).last_round_faults().empty());
        CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
        return saw_blast;
    };

    std::uint64_t settle_ms = 0;
    const RoundInput settle_host = record_bazooka(settle, 0, settle_ms);
    const RoundInput settle_guest = settle.record(1, Key::RIGHT, settle_ms, 5);
    run_round(settle, settle_ms, 0, settle_host, settle_guest);

    std::uint64_t immediate_ms = 0;
    const RoundInput immediate_host = record_bazooka(immediate, 0, immediate_ms);
    const RoundInput immediate_guest = immediate.record(1, Key::RIGHT, immediate_ms, 5);
    CHECK(run_round(immediate, immediate_ms, 0, immediate_host, immediate_guest) == std::array<bool, 2>{false, false});

    const std::size_t round1_steps = immediate.matches[0]->steps();
    const std::uint32_t round1_checksum = immediate.matches[0]->checksum();
    // Round 1 under IMMEDIATE stops right after its recorded frames instead of
    // waiting for the flying bazooka to land and settle.
    CHECK(round1_steps < settle.matches[0]->steps());
    CHECK(immediate.matches[1]->steps() == round1_steps);

    // Round 2 resumes from the live snapshot with the projectile still flying,
    // staying bit-for-bit identical across host and client.
    const RoundInput host_r2 = immediate.record(0, Key::LEFT, immediate_ms, 80);
    const RoundInput guest_r2 = immediate.record(1, Key::RIGHT, immediate_ms, 80);
    // The second play-out contains no fire input.
    CHECK(run_round(immediate, immediate_ms, 1, host_r2, guest_r2) == std::array<bool, 2>{true, true});
    // A verified recording ends at a fresh simulation turn, even when the
    // recorded inputs were much shorter than the scheme's turn clock.
    const auto recorded = std::max(host_r2.frames.size(), guest_r2.frames.size());
    CHECK(immediate.matches[0]->steps() > round1_steps + recorded);
    CHECK(immediate.matches[1]->steps() == immediate.matches[0]->steps());
    CHECK(immediate.matches[0]->checksum() != round1_checksum);
}

TEST_CASE("online Immediate records each manual placement before opening combat", "[game][online][simultaneous]") {
    SimultaneousRig rig(2, 2, wh::assets::WormheadTurnEndPolicy::IMMEDIATE, true);
    std::uint64_t now_ms = 0;
    constexpr std::size_t PLACEMENT_FRAMES = 500;
    std::array<std::size_t, 2> placements{};
    const auto play = [&](std::uint32_t round, const std::array<RoundInput, 2>& inputs) {
        CAPTURE(round);
        const auto before = rig.matches[0]->steps();
        for (std::size_t peer = 0; peer < inputs.size(); ++peer) {
            REQUIRE(MatchAccess::rounds(*rig.matches.at(peer))
                        .submit_online_round(inputs.at(peer),
                                             nonce_for(static_cast<std::uint8_t>(std::size_t{2} * round + peer))));
        }

        for (std::size_t tick = 0;
             tick < 2 * PLACEMENT_FRAMES && (MatchAccess::rounds(*rig.matches[0]).round_number() == round ||
                                             MatchAccess::rounds(*rig.matches[1]).round_number() == round);
             ++tick) {
            rig.advance_all(now_ms);
        }

        for (const auto& peer : rig.matches) {
            CAPTURE(peer->steps(), MatchAccess::rounds(*peer).online_round_phase(),
                    MatchAccess::rounds(*peer).playing_out(), peer->end());
            REQUIRE(MatchAccess::rounds(*peer).round_number() == round + 1);
            CHECK(MatchAccess::rounds(*peer).last_round_faults().empty());
            CHECK(peer->checksum() == rig.matches[0]->checksum());
            CHECK(peer->steps() == rig.matches[0]->steps());
        }
        return rig.matches[0]->steps() - before;
    };

    for (std::uint32_t round = 0; round < 4; ++round) {
        CAPTURE(round);
        const std::array teams{MatchAccess::rounds(*rig.matches[0]).online_local_team(),
                               MatchAccess::rounds(*rig.matches[1]).online_local_team()};
        REQUIRE((teams == std::array{1, 0} || teams == std::array{0, 2}));
        const std::size_t owner = teams[0] == 1 ? 0 : 1;
        const std::size_t other = 1 - owner;
        ++placements.at(owner);
        CHECK_FALSE(MatchAccess::rounds(*rig.matches.at(other)).start_recording_stage());
        CHECK(MatchAccess::rounds(*rig.matches[0]).max_round_frames() > PLACEMENT_FRAMES);
        CHECK(MatchAccess::rounds(*rig.matches[1]).max_round_frames() ==
              MatchAccess::rounds(*rig.matches[0]).max_round_frames());
        std::array<RoundInput, 2> inputs{};
        if (round == 1) {
            Match& match = *rig.matches.at(owner);
            REQUIRE(MatchAccess::rounds(match).start_recording_stage());
            Devices devices;
            MatchAccess::advance_frame(match, now_ms, devices);
            now_ms += FRAME_MS;
            devices.apply(wh::controls::PointerMotion{.dx = -80, .dy = -150});
            MatchAccess::advance_frame(match, now_ms, devices);
            now_ms += FRAME_MS;
            devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = true});
            MatchAccess::advance_frame(match, now_ms, devices);
            now_ms += FRAME_MS;
            devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = false});
            for (std::size_t tick = 0; tick < 100 && !MatchAccess::rounds(match).recording_done(); ++tick) {
                MatchAccess::advance_frame(match, now_ms, devices);
                now_ms += FRAME_MS;
            }
            REQUIRE(MatchAccess::rounds(match).recording_done());
            auto recorded = MatchAccess::rounds(match).finish_recording_stage();
            REQUIRE(recorded);
            inputs.at(owner) = std::move(*recorded);
            inputs.at(other).team = static_cast<std::int32_t>(other + 1);
            inputs.at(other).frames.frames.resize(PLACEMENT_FRAMES);
            CHECK(play(round, inputs) < PLACEMENT_FRAMES);
        } else {
            // Nobody recorded a placement: the time is up at once and the game
            // places the worm, as it does when the clock itself runs out.
            CHECK(play(round, inputs) < PLACEMENT_FRAMES);
        }
    }

    CHECK(placements == std::array<std::size_t, 2>{2, 2});
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).online_local_team() == 1);
    REQUIRE(MatchAccess::rounds(*rig.matches[1]).online_local_team() == 2);
    constexpr std::size_t TURN_FRAMES = 100;
    const auto host = rig.record(0, Key::LEFT, now_ms, 2 * TURN_FRAMES);
    const auto guest = rig.record(1, Key::RIGHT, now_ms, 17);
    CHECK(host.frames.size() == TURN_FRAMES);
    now_ms += 2 * TURN_FRAMES * FRAME_MS;
    CHECK(play(4, {host, guest}) <= TURN_FRAMES + 3);
}

TEST_CASE("online Immediate opens the first combat after placement with its whole turn left",
          "[game][online][simultaneous]") {
    constexpr std::size_t COMBAT_FRAMES = 100;
    constexpr std::uint32_t PLACEMENT_ROUNDS = 4;
    // Frames at the end of the log in which the host's worm may walk.
    constexpr std::size_t LAST_FRAMES = 6;

    const auto play_first_combat = [&](bool walks_at_the_end) {
        SimultaneousRig rig(2, 2, wh::assets::WormheadTurnEndPolicy::IMMEDIATE, true);
        std::uint64_t now_ms = 0;
        const auto play = [&](std::uint32_t round, const RoundInput& host) {
            CAPTURE(round);
            REQUIRE(MatchAccess::rounds(*rig.matches[0])
                        .submit_online_round(host, nonce_for(static_cast<std::uint8_t>(2 * round))));
            REQUIRE(MatchAccess::rounds(*rig.matches[1])
                        .submit_online_round(RoundInput{}, nonce_for(static_cast<std::uint8_t>(2 * round + 1))));
            for (int tick = 0; tick < 1000 && (MatchAccess::rounds(*rig.matches[0]).round_number() == round ||
                                               MatchAccess::rounds(*rig.matches[1]).round_number() == round);
                 ++tick) {
                rig.advance_all(now_ms);
            }

            REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == round + 1);
            REQUIRE(MatchAccess::rounds(*rig.matches[1]).round_number() == round + 1);
            CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
        };

        for (std::uint32_t round = 0; round < PLACEMENT_ROUNDS; ++round) {
            play(round, {});
        }

        RoundInput host{.team = 1, .frames = {}};
        host.frames.frames.resize(COMBAT_FRAMES);
        if (walks_at_the_end) {
            for (std::size_t frame = COMBAT_FRAMES - LAST_FRAMES; frame < COMBAT_FRAMES; ++frame) {
                host.frames.frames.at(frame).held.set(wh::controls::Action::WALK_LEFT);
            }
        }

        play(PLACEMENT_ROUNDS, host);
        return rig.matches[0]->checksum();
    };

    // Only a turn that began with all its time still takes orders this late.
    CHECK(play_first_combat(true) != play_first_combat(false));
}

TEST_CASE("online Immediate goes on placing worms when a player leaves", "[game][online][simultaneous]") {
    constexpr std::size_t LEAVER = 1;
    const bool owner_leaves = GENERATE(true, false);
    const bool while_revealing = GENERATE(false, true);
    CAPTURE(owner_leaves, while_revealing);
    SimultaneousRig rig(3, 2, wh::assets::WormheadTurnEndPolicy::IMMEDIATE, true);
    std::uint64_t now_ms = 0;
    std::uint32_t round = 0;
    bool left = false;
    const auto advance = [&] {
        Devices idle;
        for (std::size_t wire = left ? 1 : 0; wire < rig.wires.size(); ++wire) {
            rig.wires.at(wire).pump();
        }

        for (std::size_t slot = 0; slot < rig.matches.size(); ++slot) {
            if (!left || slot != LEAVER) {
                MatchAccess::advance_frame(*rig.matches.at(slot), now_ms, idle);
            }
        }

        now_ms += FRAME_MS;
    };
    const auto submit = [&](std::size_t slot) {
        REQUIRE(MatchAccess::rounds(*rig.matches.at(slot))
                    .submit_online_round(RoundInput{},
                                         nonce_for(static_cast<std::uint8_t>(std::size_t{3} * round + slot))));
    };
    const auto drop = [&] {
        rig.wires[0].host_end.lost();
        rig.wires[0].client_end.lost();
        left = true;
    };
    const auto finish = [&] {
        CAPTURE(round);
        for (int tick = 0; tick < 1200 && (MatchAccess::rounds(*rig.matches[0]).round_number() == round ||
                                           MatchAccess::rounds(*rig.matches[2]).round_number() == round);
             ++tick) {
            advance();
        }

        REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == round + 1);
        REQUIRE(MatchAccess::rounds(*rig.matches[2]).round_number() == round + 1);
        CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
        CHECK(rig.matches[0]->steps() == rig.matches[2]->steps());
        ++round;
    };

    // Play empty placements up to the one the player leaves in.
    while ((MatchAccess::rounds(*rig.matches[LEAVER]).online_local_team() != 0) != owner_leaves) {
        REQUIRE(round < 3);
        for (std::size_t slot = 0; slot < rig.matches.size(); ++slot) {
            submit(slot);
        }

        finish();
    }

    submit(0);
    submit(2);
    if (while_revealing) {
        submit(LEAVER);
        Devices idle;
        MatchAccess::advance_frame(*rig.matches[LEAVER], now_ms, idle);
        MatchAccess::advance_frame(*rig.matches[2], now_ms, idle);
        rig.wires[0].pump();
        rig.wires[1].pump();
        MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
        REQUIRE(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
        now_ms += FRAME_MS;
    }

    drop();
    finish();
    const std::vector<session::RoundFault> gone{{.peer = LEAVER, .fault = session::RoundPeerFault::DISCONNECTED}};
    CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults() == gone);
    CHECK(MatchAccess::rounds(*rig.matches[2]).last_round_faults() == gone);

    // The two players who stayed place the rest of their worms, one at a time.
    while ((MatchAccess::rounds(*rig.matches[0]).online_local_team() != 0) !=
           (MatchAccess::rounds(*rig.matches[2]).online_local_team() != 0)) {
        CAPTURE(round);
        REQUIRE(round < 6);
        submit(0);
        submit(2);
        finish();
        CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults().empty());
    }

    // Combat opens for both at once.
    CHECK(MatchAccess::rounds(*rig.matches[0]).online_local_team() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[2]).online_local_team() == 3);
    submit(0);
    submit(2);
    finish();
}

TEST_CASE("online Immediate ends the match when the last opponent leaves during placement",
          "[game][online][simultaneous]") {
    const bool owner_leaves = GENERATE(true, false);
    CAPTURE(owner_leaves);
    SimultaneousRig rig(2, 2, wh::assets::WormheadTurnEndPolicy::IMMEDIATE, true);
    std::uint64_t now_ms = 0;
    Devices idle;
    if ((MatchAccess::rounds(*rig.matches[1]).online_local_team() != 0) != owner_leaves) {
        REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round(RoundInput{}, nonce_for(1)));
        REQUIRE(MatchAccess::rounds(*rig.matches[1]).submit_online_round(RoundInput{}, nonce_for(2)));
        for (int tick = 0; tick < 1200 && MatchAccess::rounds(*rig.matches[0]).round_number() == 0; ++tick) {
            rig.advance_all(now_ms);
        }

        REQUIRE((MatchAccess::rounds(*rig.matches[0]).online_local_team() == 0) == owner_leaves);
    }

    REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round(RoundInput{}, nonce_for(3)));
    rig.wires[0].host_end.lost();
    rig.wires[0].client_end.lost();
    for (int tick = 0; tick < 1200 && !rig.matches[0]->end(); ++tick) {
        MatchAccess::advance_frame(*rig.matches[0], now_ms, idle);
        now_ms += FRAME_MS;
    }

    CHECK(rig.matches[0]->end() == wh::game::MatchEnd::ROUND_ENDED);
}

TEST_CASE("online simultaneous Immediate gives each recording a fresh turn", "[game][online][simultaneous]") {
    SimultaneousRig rig(2, 10, wh::assets::WormheadTurnEndPolicy::IMMEDIATE);
    std::uint64_t now_ms = 0;
    constexpr std::size_t FULL_TURN = 500;
    // Both matches have come to the first round's gate before anyone plays.
    CHECK(rig.matches[0]->steps() == 1);
    CHECK(rig.matches[1]->steps() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
    const auto play = [&](std::uint32_t round, const RoundInput& host, const RoundInput& guest) {
        const std::size_t before = rig.matches[0]->steps();
        const std::size_t recorded = std::max(host.frames.size(), guest.frames.size());
        CAPTURE(round, recorded);
        REQUIRE(MatchAccess::rounds(*rig.matches[0])
                    .submit_online_round(host, nonce_for(static_cast<std::uint8_t>(2 * round))));
        REQUIRE(MatchAccess::rounds(*rig.matches[1])
                    .submit_online_round(guest, nonce_for(static_cast<std::uint8_t>(2 * round + 1))));
        for (std::size_t tick = 0;
             tick < FULL_TURN + 100 && (MatchAccess::rounds(*rig.matches[0]).round_number() == round ||
                                        MatchAccess::rounds(*rig.matches[1]).round_number() == round);
             ++tick) {
            rig.advance_all(now_ms);
        }

        for (const auto& peer : rig.matches) {
            CAPTURE(peer->steps(), MatchAccess::rounds(*peer).online_round_phase(),
                    MatchAccess::rounds(*peer).playing_out(), peer->end());
            REQUIRE(MatchAccess::rounds(*peer).round_number() == round + 1);
            CHECK(MatchAccess::rounds(*peer).last_round_faults().empty());
            CHECK(peer->steps() == rig.matches[0]->steps());
            CHECK(peer->checksum() == rig.matches[0]->checksum());
        }
        // The round opens, plays its frames and comes to the next round's gate,
        // a step later when a crate drops. An empty recording still has its
        // turn, which is over at once.
        constexpr std::size_t HANDOFF_STEPS = 4;
        CHECK(rig.matches[0]->steps() > before + recorded);
        CHECK(rig.matches[0]->steps() <= before + recorded + HANDOFF_STEPS);
    };

    // Aiming keeps the worm out of harm, so its turn lasts to the end.
    const RoundInput first_host = rig.record(0, Key::UP, now_ms, FULL_TURN + 5);
    const RoundInput first_guest = rig.record(1, Key::RIGHT, now_ms, 220);
    REQUIRE(first_host.frames.size() == FULL_TURN);
    now_ms += (FULL_TURN + 5) * FRAME_MS;
    play(0, first_host, first_guest);

    const RoundInput short_host = rig.record(0, Key::LEFT, now_ms, 5);
    const RoundInput short_guest = rig.record(1, Key::RIGHT, now_ms, 220);
    now_ms += short_guest.frames.size() * FRAME_MS;
    play(1, short_host, short_guest);

    const RoundInput host = rig.record(0, Key::UP, now_ms, FULL_TURN + 5);
    const RoundInput guest = rig.record(1, Key::LEFT, now_ms, 17);
    REQUIRE(host.frames.size() == FULL_TURN);
    now_ms += (FULL_TURN + 5) * FRAME_MS;
    play(2, host, guest);
    play(3, {.team = 1, .frames = {}}, {.team = 2, .frames = {}});
    const RoundInput last_host = rig.record(0, Key::LEFT, now_ms, 17);
    const RoundInput last_guest = rig.record(1, Key::RIGHT, now_ms, 31);
    now_ms += last_guest.frames.size() * FRAME_MS;
    play(4, last_host, last_guest);
}

namespace {

// Which of a match's frames draw the weapon panel, as the SDL backend draws
// them: the panel's picture is sent once, and blitted while the panel shows.
struct PanelWatch {
    // The next `frames` frames of `match`, a frame of time each: how many drew
    // the panel.
    std::size_t advance(Match& match, std::uint64_t& now_ms, Devices& devices, std::size_t frames) {
        constexpr std::int32_t PANEL_WIDTH = 256;
        constexpr std::int32_t PANEL_HEIGHT = 480;
        std::size_t drew = 0;
        for (std::size_t frame = 0; frame < frames; ++frame) {
            now_ms += FRAME_MS;
            MatchAccess::advance_frame(match, now_ms, devices);
            const auto shown = match.frame();
            const wh::renderer::gpu::FrameOps& ops = wh::game::testing::ops_of(shown.drawn);
            for (const wh::renderer::gpu::Texture& texture : ops.textures) {
                if (texture.width == PANEL_WIDTH && texture.height == PANEL_HEIGHT) {
                    textures.push_back(texture.id);
                }
            }

            if (std::ranges::any_of(ops.ops, [this](const wh::renderer::gpu::Op& op) {
                    const auto* blit = std::get_if<wh::renderer::gpu::Blit>(&op);
                    return blit != nullptr && std::ranges::contains(textures, blit->source);
                })) {
                ++drew;
            }
        }

        return drew;
    }

    std::vector<wh::renderer::gpu::TextureId> textures;
};

}  // namespace

TEST_CASE("a weapon panel opened in one online Settle round is open in the next round's recording",
          "[game][online][simultaneous]") {
    using wh::controls::MouseButton;
    using wh::controls::PointerButtonEvent;
    // The first turn starts once the match has opened.
    constexpr std::size_t OPENING = 270;
    constexpr std::size_t SLIDES_IN = 30;
    constexpr std::size_t HELD = 3;
    constexpr std::uint8_t TURN_SECONDS = 30;
    SimultaneousRig rig(2, TURN_SECONDS);
    Match& host = *rig.matches[0];
    host.set_backend(wh::game::DrawBackend::SDL);
    std::uint64_t now_ms = 0;

    REQUIRE(MatchAccess::rounds(host).start_recording_stage().has_value());
    Devices devices;
    PanelWatch watch;
    CHECK(watch.advance(host, now_ms, devices, OPENING) == 0);
    devices.apply(PointerButtonEvent{.button = MouseButton::RIGHT, .down = true});
    static_cast<void>(watch.advance(host, now_ms, devices, HELD));
    devices.apply(PointerButtonEvent{.button = MouseButton::RIGHT, .down = false});
    CHECK(watch.advance(host, now_ms, devices, SLIDES_IN) > 0);
    const auto opened = MatchAccess::rounds(host).finish_recording_stage();
    REQUIRE(opened.has_value());
    const RoundInput guest = rig.record(1, Key::RIGHT, now_ms, 6);

    REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round(*opened));
    REQUIRE(MatchAccess::rounds(*rig.matches[1]).submit_online_round(guest, nonce_for(1)));
    constexpr std::size_t MOST_TICKS = 1000;
    for (std::size_t tick = 0; tick < MOST_TICKS && (MatchAccess::rounds(*rig.matches[0]).round_number() == 0 ||
                                                     MatchAccess::rounds(*rig.matches[1]).round_number() == 0);
         ++tick) {
        rig.advance_all(now_ms);
    }

    REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    REQUIRE(MatchAccess::rounds(*rig.matches[1]).round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());

    // The next recording goes on with the panel as the play-out left it.
    REQUIRE(MatchAccess::rounds(host).start_recording_stage().has_value());
    Devices idle;
    constexpr std::size_t FRAMES = 5;
    CHECK(watch.advance(host, now_ms, idle, FRAMES) == FRAMES);
}
