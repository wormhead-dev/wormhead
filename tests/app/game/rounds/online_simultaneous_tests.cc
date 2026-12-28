// SPDX-License-Identifier: GPL-3.0-or-later
// End-to-end tests for online simultaneous Battle Royale rounds over real
// StreamLinks (full framing byte transport): RecordingStage -> RoundExchange
// (commit, host close list, chunked reveal, peer-left handling) -> RoundPlayback.
#include <resources/match_resources.hh>
#include <rounds/online_play.hh>
#include <rounds/recording_stage.hh>
#include <rounds/round_codec.hh>
#include <rounds/round_playback.hh>
#include <world/match_world.hh>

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
#include <wh/match_setup/online_request.hh>
#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/version_info.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/round_messages.hh>
#include <wh/protocol/session/stream_link.hh>
#include <wh/sdl/random.hh>

#include <support/builtin_schemes_program.hh>
#include <support/input_match.hh>
#include <support/installed_schemes.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <iterator>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace lobby = wh::protocol::lobby;
namespace session = wh::protocol::session;

using wh::assets::SchemeOption;
using wh::controls::Devices;
using wh::controls::Key;
using wh::controls::KeyEvent;
using wh::game::FrameClock;
using wh::game::Match;
using wh::game::OnlineRound;
using wh::game::RoundInput;
using wh::match_setup::OnlineChoices;
using wh::match_setup::OnlineTeam;
using wh::match_setup::test::SyntheticGame;

constexpr std::uint32_t SEED = 0xB4771E;
constexpr std::int32_t LOGIC_VERSION = 500;
constexpr std::int32_t WIDTH = 640;
constexpr std::int32_t HEIGHT = 480;
constexpr std::uint64_t FRAME_MS = FrameClock::FRAME_MS;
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
    wh::assets::WormheadTurnEndPolicy turn_end = wh::assets::WormheadTurnEndPolicy::SETTLE,
    bool place_by_hand = false) {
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
            human_team(static_cast<std::uint8_t>(row), static_cast<std::uint8_t>(row), std::format("Team{}", row));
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
                             bool place_by_hand = false)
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
                                                            turn_end, place_by_hand),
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
            match->advance(now_ms, idle);
        }

        for (StreamWire& wire : wires) {
            wire.pump();
        }

        now_ms += FRAME_MS;
    }

    RoundInput record(std::size_t slot, Key key, std::uint64_t start_ms, std::size_t frames) {
        Match& match = *matches.at(slot);
        REQUIRE(match.start_recording_stage().has_value());
        Devices devices;
        devices.apply(KeyEvent{.key = key, .down = true});
        match.advance(start_ms, devices);
        for (std::size_t step = 1; step <= frames; ++step) {
            match.advance(start_ms + step * FRAME_MS, devices);
        }

        devices.apply(KeyEvent{.key = key, .down = false});
        auto recorded = match.finish_recording_stage();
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
    CHECK(rig.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING);
    REQUIRE(rig.matches[0]->start_recording_stage().has_value());
    REQUIRE(rig.matches[0]->finish_recording_stage().has_value());

    std::uint64_t now_ms = 0;
    for (std::uint32_t round = 0; round < 2; ++round) {
        const std::uint64_t round_start_ms = now_ms;
        const RoundInput host_input = rig.record(0, round == 0 ? Key::LEFT : Key::RIGHT, round_start_ms, 6);
        const RoundInput guest_input = rig.record(1, round == 0 ? Key::RIGHT : Key::LEFT, round_start_ms, 6);
        CHECK_FALSE(host_input.frames.empty());
        CHECK_FALSE(guest_input.frames.empty());

        REQUIRE(rig.matches[0]->submit_online_round(host_input));
        REQUIRE(rig.matches[1]->submit_online_round(guest_input, nonce_for(static_cast<std::uint8_t>(20 + round))));
        CHECK_FALSE(rig.matches[0]->start_recording_stage().has_value());

        for (int tick = 0;
             tick < 400 && (rig.matches[0]->round_number() == round || rig.matches[1]->round_number() == round);
             ++tick) {
            rig.advance_all(now_ms);
        }

        CHECK(rig.matches[0]->round_number() == round + 1);
        CHECK(rig.matches[1]->round_number() == round + 1);
        CHECK(rig.matches[0]->last_round_faults().empty());
        CHECK(rig.matches[1]->last_round_faults().empty());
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

TEST_CASE("late peer omitted from host close list plays empty input while staying in sync",
          "[game][online][simultaneous]") {
    SimultaneousRig rig(3);
    std::uint64_t now_ms = 0;

    const RoundInput host_input = rig.record(0, Key::LEFT, now_ms, 5);
    const RoundInput peer2_input = rig.record(2, Key::RIGHT, now_ms, 5);
    REQUIRE(rig.matches[0]->submit_online_round(host_input, nonce_for(1)));
    REQUIRE(rig.matches[2]->submit_online_round(peer2_input, nonce_for(3)));
    CHECK_FALSE(rig.matches[1]->close_online_round(now_ms).has_value());

    // Pump commits to host, then host closes before peer 1 commits.
    for (int tick = 0; tick < 6; ++tick) {
        rig.advance_all(now_ms);
    }
    REQUIRE(rig.matches[0]->close_online_round(now_ms).has_value());

    for (int tick = 0; tick < 400 && (rig.matches[0]->round_number() == 0 || rig.matches[1]->round_number() == 0 ||
                                      rig.matches[2]->round_number() == 0);
         ++tick) {
        rig.advance_all(now_ms);
    }

    CHECK(rig.matches[0]->round_number() == 1);
    CHECK(rig.matches[1]->round_number() == 1);
    CHECK(rig.matches[2]->round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
    CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
    CHECK(rig.matches[0]->last_round_faults().empty());
}

TEST_CASE("peer disconnecting after close list leaves consistently on surviving machines",
          "[game][online][simultaneous]") {
    SimultaneousRig rig(3);
    std::uint64_t now_ms = 0;

    const RoundInput host_input = rig.record(0, Key::LEFT, now_ms, 4);
    const RoundInput peer1_input = rig.record(1, Key::LEFT, now_ms, 4);
    const RoundInput peer2_input = rig.record(2, Key::RIGHT, now_ms, 4);
    REQUIRE(rig.matches[0]->submit_online_round(host_input, nonce_for(1)));
    REQUIRE(rig.matches[1]->submit_online_round(peer1_input, nonce_for(2)));
    REQUIRE(rig.matches[2]->submit_online_round(peer2_input, nonce_for(3)));

    // record() ran online->service() up to 4 * FRAME_MS; step past it so the
    // host polls both client commits without letting peer 1's reveal arrive.
    now_ms = 5 * FRAME_MS;
    Devices idle;
    rig.matches[1]->advance(now_ms, idle);
    rig.matches[2]->advance(now_ms, idle);
    rig.wires[0].pump();
    rig.wires[1].pump();
    rig.matches[0]->advance(now_ms, idle);
    REQUIRE(rig.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    rig.wires[0].host_end.lost();
    rig.wires[0].client_end.lost();
    now_ms += FRAME_MS;

    // Pump host and peer 2 until both finish round 0 with peer 1 dropped.
    for (int tick = 0; tick < 300 && (rig.matches[0]->round_number() == 0 || rig.matches[2]->round_number() == 0);
         ++tick) {
        rig.wires[1].pump();
        rig.matches[0]->advance(now_ms, idle);
        rig.matches[2]->advance(now_ms, idle);
        rig.wires[1].pump();
        now_ms += FRAME_MS;
    }

    CHECK(rig.matches[0]->round_number() == 1);
    CHECK(rig.matches[2]->round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
    CHECK(rig.matches[0]->last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}});
    CHECK(rig.matches[2]->last_round_faults() == rig.matches[0]->last_round_faults());
}

TEST_CASE("online simultaneous match fades to ROUND_ENDED when last opponent disconnects",
          "[game][online][simultaneous]") {
    using wh::assets::WormheadTurnEndPolicy;
    const auto turn_end = GENERATE(WormheadTurnEndPolicy::SETTLE, WormheadTurnEndPolicy::IMMEDIATE);
    SimultaneousRig rig(2, 10, turn_end);
    std::uint64_t now_ms = 0;

    const RoundInput host_input = rig.record(0, Key::LEFT, now_ms, 4);
    const RoundInput peer1_input = rig.record(1, Key::RIGHT, now_ms, 4);
    REQUIRE(rig.matches[0]->submit_online_round(host_input));
    REQUIRE(rig.matches[1]->submit_online_round(peer1_input));

    now_ms = 5 * FRAME_MS;
    Devices idle;
    rig.matches[1]->advance(now_ms, idle);
    rig.wires[0].pump();
    rig.matches[0]->advance(now_ms, idle);
    REQUIRE(rig.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    rig.wires[0].host_end.lost();
    rig.wires[0].client_end.lost();
    now_ms += FRAME_MS;

    for (int tick = 0; tick < 500 && !rig.matches[0]->end(); ++tick) {
        rig.matches[0]->advance(now_ms, idle);
        now_ms += FRAME_MS;
    }

    REQUIRE(rig.matches[0]->end().has_value());
    CHECK(rig.matches[0]->end() == wh::game::MatchEnd::ROUND_ENDED);
    CHECK(rig.matches[0]->last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}});
}

TEST_CASE("peer disconnecting during COMMITTING surrenders once on surviving machines",
          "[game][online][simultaneous]") {
    SimultaneousRig rig(3);
    std::uint64_t now_ms = 0;

    const RoundInput host_input = rig.record(0, Key::LEFT, now_ms, 4);
    const RoundInput peer2_input = rig.record(2, Key::RIGHT, now_ms, 4);
    REQUIRE(rig.matches[0]->submit_online_round(host_input, nonce_for(1)));
    REQUIRE(rig.matches[2]->submit_online_round(peer2_input, nonce_for(3)));

    // Drop peer 1 before it commits; surviving peers wait in COMMITTING while
    // Escape remains responsive, then finish round 0 with peer 1 surrendered.
    rig.wires[0].host_end.lost();
    rig.wires[0].client_end.lost();
    now_ms = 5 * FRAME_MS;
    Devices escape;
    escape.apply(KeyEvent{.key = Key::ESCAPE, .down = true});
    rig.matches[0]->advance(now_ms, escape);
    escape.apply(KeyEvent{.key = Key::ESCAPE, .down = false});
    rig.matches[0]->advance(now_ms + FRAME_MS, escape);
    // Close Escape again before playing out.
    escape.apply(KeyEvent{.key = Key::ESCAPE, .down = true});
    rig.matches[0]->advance(now_ms + 2 * FRAME_MS, escape);
    escape.apply(KeyEvent{.key = Key::ESCAPE, .down = false});
    now_ms += 3 * FRAME_MS;

    Devices idle;
    for (int tick = 0; tick < 300 && (rig.matches[0]->round_number() == 0 || rig.matches[2]->round_number() == 0);
         ++tick) {
        rig.wires[1].pump();
        rig.matches[0]->advance(now_ms, idle);
        rig.matches[2]->advance(now_ms, idle);
        rig.wires[1].pump();
        now_ms += FRAME_MS;
    }

    CHECK(rig.matches[0]->round_number() == 1);
    CHECK(rig.matches[2]->round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
    CHECK(rig.matches[0]->last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}});
    CHECK(rig.matches[2]->last_round_faults() == rig.matches[0]->last_round_faults());

    // Round 1 must not re-announce peer 1.
    const RoundInput host_input2 = rig.record(0, Key::RIGHT, now_ms, 4);
    const RoundInput peer2_input2 = rig.record(2, Key::LEFT, now_ms, 4);
    REQUIRE(rig.matches[0]->submit_online_round(host_input2, nonce_for(11)));
    REQUIRE(rig.matches[2]->submit_online_round(peer2_input2, nonce_for(13)));
    for (int tick = 0; tick < 300 && (rig.matches[0]->round_number() == 1 || rig.matches[2]->round_number() == 1);
         ++tick) {
        rig.wires[1].pump();
        rig.matches[0]->advance(now_ms, idle);
        rig.matches[2]->advance(now_ms, idle);
        rig.wires[1].pump();
        now_ms += FRAME_MS;
    }

    CHECK(rig.matches[0]->round_number() == 2);
    CHECK(rig.matches[2]->round_number() == 2);
    CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
    CHECK(rig.matches[0]->last_round_faults().empty());
    CHECK(rig.matches[2]->last_round_faults().empty());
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
    CHECK(match->round_number() == 0);
    CHECK(match->online_round_phase() == session::RoundPhase::IDLE);
    CHECK_FALSE(match->submit_online_round(RoundInput{}).has_value());
    CHECK_FALSE(match->close_online_round(0).has_value());
    CHECK(match->last_round_faults().empty());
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

    wh::game::RoundPlayback playback(match.state, {}, 0, 0);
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

TEST_CASE("online Immediate only releases Fire on a verified frame", "[game][online][simultaneous]") {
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

    const bool verified_release = GENERATE(false, true);
    if (verified_release) {
        host.frames.frames.emplace_back();
    }

    wh::game::RoundPlayback playback(match.state, {host, guest}, 1, 0, 0, true);
    const auto first = playback.produce(match.state);
    REQUIRE(std::ranges::contains(first, sim::MessageId::FIRE, &sim::Command::id));
    match.set_state(sim::WormState::CHARGING);
    match.record().turn_running = 1;
    REQUIRE_FALSE(playback.done());

    const auto second = playback.produce(match.state);
    CHECK(std::ranges::contains(second, sim::MessageId::FIRE_RELEASED, &sim::Command::id) == verified_release);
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
        match.advance(now_ms, devices);
        now_ms += FRAME_MS;
        devices.apply(KeyEvent{.key = Key::ESCAPE, .down = false});
        match.advance(now_ms, devices);
        now_ms += FRAME_MS;
    };

    auto click = [&](Match& match, Devices& devices, std::int32_t dy) {
        devices.apply(wh::controls::PointerMotion{.dx = 0, .dy = dy});
        devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = true});
        match.advance(now_ms, devices);
        now_ms += FRAME_MS;
        devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = false});
        match.advance(now_ms, devices);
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
    REQUIRE(rig.matches[0]->start_recording_stage().has_value());
    CHECK(rig.matches[0]->escape_menu() == wh::game::EscapeMenuShown::NONE);
    auto host_input = rig.matches[0]->finish_recording_stage();
    REQUIRE(host_input.has_value());

    // Starting play-out closes an open Escape menu on the client automatically.
    const RoundInput guest_input = rig.record(1, Key::RIGHT, now_ms, 4);
    now_ms += 5 * FRAME_MS;
    Devices guest_devices;
    press_escape(*rig.matches[1], guest_devices);
    REQUIRE(rig.matches[1]->escape_menu() == wh::game::EscapeMenuShown::MENU);
    REQUIRE(rig.matches[0]->submit_online_round(*host_input));
    REQUIRE(rig.matches[1]->submit_online_round(guest_input));
    for (int tick = 0; tick < 400 && (rig.matches[0]->round_number() == 0 || rig.matches[1]->round_number() == 0);
         ++tick) {
        rig.advance_all(now_ms);
    }
    REQUIRE(rig.matches[1]->round_number() == 1);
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
    for (int tick = 0; tick < 200 && !rig.matches[0]->end(); ++tick) {
        rig.matches[0]->advance(now_ms, host_devices);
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
        REQUIRE(
            rig.matches[slot]->submit_online_round({.team = static_cast<std::int32_t>(slot + 1), .frames = idle_log},
                                                   nonce_for(static_cast<std::uint8_t>(10 + slot))));
    }

    Devices idle;
    std::array<std::uint64_t, 3> clock_ms{0, 0, 0};
    // Pump commit-reveal at 50 Hz until all peers start play-out.
    for (int tick = 0; tick < 60 && (!rig.matches[0]->playing_out() || !rig.matches[1]->playing_out() ||
                                     !rig.matches[2]->playing_out());
         ++tick) {
        for (StreamWire& wire : rig.wires) {
            wire.pump();
        }
        for (std::size_t slot = 0; slot < 3; ++slot) {
            rig.matches[slot]->advance(clock_ms[slot], idle);
            clock_ms[slot] += FRAME_MS;
        }
    }
    REQUIRE(rig.matches[0]->playing_out());
    REQUIRE(rig.matches[1]->playing_out());
    REQUIRE(rig.matches[2]->playing_out());

    // Advance peer 0 at 50 Hz, peer 1 at ~144 Hz (7 ms), and peer 2 after a
    // 600 ms stall in 80 ms catch-up bursts.
    std::uint64_t peer2_delay = 600;
    for (int step = 0; step < 3000 && rig.matches[0]->round_number() == 0; ++step) {
        rig.matches[0]->advance(clock_ms[0], idle);
        clock_ms[0] += FRAME_MS;
    }
    for (int step = 0; step < 6000 && rig.matches[1]->round_number() == 0; ++step) {
        rig.matches[1]->advance(clock_ms[1], idle);
        clock_ms[1] += 7;
    }
    // Wait with unchanged/advancing display ticks before peer 2 bursts through play-out.
    rig.matches[2]->advance(clock_ms[2] + peer2_delay, idle);
    clock_ms[2] += peer2_delay;
    for (int step = 0; step < 1000 && rig.matches[2]->round_number() == 0; ++step) {
        clock_ms[2] += 80;
        rig.matches[2]->advance(clock_ms[2], idle);
    }

    REQUIRE(rig.matches[0]->round_number() == 1);
    REQUIRE(rig.matches[1]->round_number() == 1);
    REQUIRE(rig.matches[2]->round_number() == 1);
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
    REQUIRE(rig.matches[0]->submit_online_round(empty_host, nonce_for(1)));
    REQUIRE(rig.matches[1]->submit_online_round(empty_peer, nonce_for(2)));

    Devices idle;
    rig.matches[1]->advance(now_ms, idle);
    rig.wires[0].pump();
    rig.matches[0]->advance(now_ms, idle);
    REQUIRE(rig.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);

    // 600 calls at unchanged timestamp do not advance the reveal deadline.
    for (int call = 0; call < 600; ++call) {
        rig.matches[0]->advance(now_ms, idle);
    }
    CHECK(rig.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);

    // ~144 Hz calls (7 ms steps) for 9 s exceed 500 calls without timing out.
    const std::uint64_t start_ms = now_ms;
    while (now_ms - start_ms < 9000) {
        now_ms += 7;
        rig.matches[0]->advance(now_ms, idle);
    }
    CHECK(rig.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);

    // Crossing 10 s (500 ticks at 50 Hz) times out peer 1 cleanly.
    while (now_ms - start_ms < 10500 && rig.matches[0]->last_round_faults().empty()) {
        now_ms += 7;
        rig.matches[0]->advance(now_ms, idle);
    }
    CHECK(now_ms - start_ms >= 9900);
    CHECK(now_ms - start_ms < 10500);
    CHECK(rig.matches[0]->online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(rig.matches[0]->last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});

    // Also verify 30 Hz cadence (33 ms steps) fires near 10 s rather than 16.5 s.
    SimultaneousRig rig30(2);
    std::uint64_t now30 = 0;
    REQUIRE(rig30.matches[0]->submit_online_round(empty_host, nonce_for(3)));
    REQUIRE(rig30.matches[1]->submit_online_round(empty_peer, nonce_for(4)));
    rig30.matches[1]->advance(now30, idle);
    rig30.wires[0].pump();
    rig30.matches[0]->advance(now30, idle);
    REQUIRE(rig30.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    while (now30 < 11000 && rig30.matches[0]->last_round_faults().empty()) {
        now30 += 33;
        rig30.matches[0]->advance(now30, idle);
    }
    CHECK(rig30.matches[0]->online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(now30 >= 9900);
    CHECK(now30 < 11000);
    CHECK(rig30.matches[0]->last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});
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
        rig.matches[1]->advance(now_ms, idle);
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
    REQUIRE(rig.matches[0]->submit_online_round({.team = 1, .frames = {}}, nonce_for(1)));
    REQUIRE(rig.matches[2]->submit_online_round({.team = 3, .frames = {}}, nonce_for(3)));
    rig.matches[2]->advance(now_ms, idle);
    rig.wires[1].pump();
    rig.matches[0]->advance(now_ms, idle);
    // Only pump host -> client 2 (CLOSE_LIST); hold client 2 -> host (reveal).
    const auto to_client2 = rig.wires[1].host_end.take_outgoing();
    if (!to_client2.empty()) {
        rig.wires[1].client_end.push(to_client2);
    }
    now_ms += FRAME_MS;
    rig.matches[2]->advance(now_ms, idle);
    REQUIRE(rig.matches[2]->online_round_phase() == session::RoundPhase::REVEALING);
    rig.wires[1].host_end.lost();
    rig.wires[1].client_end.lost();
    for (int tick = 0; tick < 60 && !rig.matches[2]->end(); ++tick) {
        now_ms += FRAME_MS;
        rig.matches[2]->advance(now_ms, idle);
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
    REQUIRE(rig5.matches[0]->submit_online_round(empty_host, nonce_for(1)));
    REQUIRE(rig5.matches[1]->submit_online_round(empty_peer, nonce_for(2)));
    Devices idle;
    rig5.matches[1]->advance(now_ms, idle);
    rig5.wires[0].pump();
    rig5.matches[0]->advance(now_ms, idle);
    REQUIRE(rig5.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);

    // At 5 FPS (200 ms steps), the 10-second deadline fires near 10 s, not 20 s.
    while (now_ms < 9800) {
        now_ms += 200;
        rig5.matches[0]->advance(now_ms, idle);
    }
    CHECK(rig5.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    now_ms += 400;
    rig5.matches[0]->advance(now_ms, idle);
    CHECK(rig5.matches[0]->online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(rig5.matches[0]->last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});

    // After a single 12-second stall, the deadline fires immediately.
    SimultaneousRig rig_stall(2);
    now_ms = 0;
    REQUIRE(rig_stall.matches[0]->submit_online_round(empty_host, nonce_for(3)));
    REQUIRE(rig_stall.matches[1]->submit_online_round(empty_peer, nonce_for(4)));
    rig_stall.matches[1]->advance(now_ms, idle);
    rig_stall.wires[0].pump();
    rig_stall.matches[0]->advance(now_ms, idle);
    REQUIRE(rig_stall.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    now_ms += 12000;
    rig_stall.matches[0]->advance(now_ms, idle);
    CHECK(rig_stall.matches[0]->online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(rig_stall.matches[0]->last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});

    // A 12-second stall while COMMITTING with the last commit ready to read
    // initializes next_tick_ at 0, catches up into REVEALING without charging
    // the stall to the new deadline, and still times out ~10 s later.
    SimultaneousRig rig_commit_stall(2);
    now_ms = 0;
    REQUIRE(rig_commit_stall.matches[0]->submit_online_round(empty_host, nonce_for(5)));
    REQUIRE(rig_commit_stall.matches[1]->submit_online_round(empty_peer, nonce_for(6)));
    rig_commit_stall.matches[0]->advance(now_ms, idle);
    rig_commit_stall.matches[1]->advance(now_ms, idle);
    rig_commit_stall.wires[0].pump();
    REQUIRE(rig_commit_stall.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING);
    now_ms = 12000;
    rig_commit_stall.matches[0]->advance(now_ms, idle);
    CHECK(rig_commit_stall.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    CHECK(rig_commit_stall.matches[0]->last_round_faults().empty());
    now_ms = 21800;
    rig_commit_stall.matches[0]->advance(now_ms, idle);
    CHECK(rig_commit_stall.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    now_ms = 22200;
    rig_commit_stall.matches[0]->advance(now_ms, idle);
    CHECK(rig_commit_stall.matches[0]->online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(rig_commit_stall.matches[0]->last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});

    // An explicit close_online_round() right after a 12-second stall with an
    // accepted remote commit also grants the client a full ~10 s reveal deadline.
    SimultaneousRig rig_explicit_stall(2);
    now_ms = 0;
    REQUIRE(rig_explicit_stall.matches[1]->submit_online_round(empty_peer, nonce_for(7)));
    rig_explicit_stall.matches[1]->advance(now_ms, idle);
    rig_explicit_stall.wires[0].pump();
    rig_explicit_stall.matches[0]->advance(now_ms, idle);
    REQUIRE(rig_explicit_stall.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING);
    now_ms = 12000;
    REQUIRE(rig_explicit_stall.matches[0]->close_online_round(now_ms).has_value());
    rig_explicit_stall.matches[0]->advance(now_ms, idle);
    CHECK(rig_explicit_stall.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    CHECK(rig_explicit_stall.matches[0]->last_round_faults().empty());
    now_ms = 21800;
    rig_explicit_stall.matches[0]->advance(now_ms, idle);
    CHECK(rig_explicit_stall.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    now_ms = 22200;
    rig_explicit_stall.matches[0]->advance(now_ms, idle);
    CHECK(rig_explicit_stall.matches[0]->online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(rig_explicit_stall.matches[0]->last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});

    // Conversely, a 12-second stall that occurs AFTER explicit close_online_round()
    // is charged to the reveal deadline and times out immediately at 12,000 ms.
    SimultaneousRig rig_post_close_stall(2);
    now_ms = 0;
    REQUIRE(rig_post_close_stall.matches[1]->submit_online_round(empty_peer, nonce_for(8)));
    rig_post_close_stall.matches[1]->advance(now_ms, idle);
    rig_post_close_stall.wires[0].pump();
    rig_post_close_stall.matches[0]->advance(now_ms, idle);
    REQUIRE(rig_post_close_stall.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING);
    REQUIRE(rig_post_close_stall.matches[0]->close_online_round(std::uint64_t{0}).has_value());
    now_ms = 12000;
    rig_post_close_stall.matches[0]->advance(now_ms, idle);
    CHECK(rig_post_close_stall.matches[0]->online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(rig_post_close_stall.matches[0]->last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});

    // A full 69-chunk reveal already buffered in the link before a 12-second
    // stall ends is drained before extra deadline ticks are charged.
    SimultaneousRig rig_buffered(2, 30);
    now_ms = 0;
    constexpr std::size_t NEAR_LIMIT = 65531;
    session::RoundTeamInput large_team{.team = 2, .frame_count = 1500, .frames = {}};
    std::uint16_t frame_index = 0;
    const auto large_size = [&] {
        return session::encode_round_payload({.round = 0, .teams = {large_team}},
                                             {.expected_round = 0, .sender_slot = 1})
            .value()
            .size();
    };
    while (large_size() + 72 <= NEAR_LIMIT) {
        session::RoundActionFrame frame;
        frame.frame_index = frame_index++;
        frame.elapsed = frame_index + 1;
        frame.step_state = frame_index % 5;
        frame.pan_threshold = static_cast<std::int32_t>(frame_index * 17U);
        frame.motion_dx = static_cast<std::int32_t>(frame_index * 3U);
        frame.motion_dy = -static_cast<std::int32_t>(frame_index * 2U);
        frame.held = {0x0102030405060708ULL ^ (std::size_t{frame_index} * 0x1111ULL),
                      std::uint64_t{1} << (frame_index % 40)};
        frame.repeated = {std::uint64_t{1} << (frame_index % 60), 0};
        large_team.frames.push_back(frame);
    }
    const std::size_t min_start = large_team.frames.size();
    while (large_size() < NEAR_LIMIT) {
        session::RoundActionFrame frame;
        frame.frame_index = frame_index++;
        frame.online = true;
        large_team.frames.push_back(frame);
    }
    const std::size_t overshoot = large_size() - NEAR_LIMIT;
    for (std::size_t adj = 0; adj < overshoot; ++adj) {
        large_team.frames.pop_back();
        large_team.frames.at(min_start + adj).online = false;
        large_team.frames.at(min_start + adj).elapsed = 1;
    }
    const session::RoundPayload large_payload{.round = 0, .teams = {std::move(large_team)}};
    const auto large_bytes =
        session::encode_round_payload(large_payload, {.expected_round = 0, .sender_slot = 1}).value();
    REQUIRE(large_bytes.size() == NEAR_LIMIT);
    const auto large_nonce = nonce_for(99);
    const auto large_hash = session::round_commit_hash(0, 1, large_nonce, large_bytes);
    const auto large_chunks = session::chunk_round_reveal(0, large_nonce, large_bytes).value();
    REQUIRE(large_chunks.size() == session::ROUND_MAX_CHUNKS);

    REQUIRE(rig_buffered.matches[0]->submit_online_round(empty_host, nonce_for(9)));
    rig_buffered.wires[0].host_end.push(
        wh::protocol::framing::frame(wh::protocol::framing::Channel::GAME,
                                     session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                     session::encode_commit({.round = 0, .hash = large_hash}))));
    rig_buffered.matches[0]->advance(now_ms, idle);
    REQUIRE(rig_buffered.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    for (const auto& chunk : large_chunks) {
        rig_buffered.wires[0].host_end.push(wh::protocol::framing::frame(
            wh::protocol::framing::Channel::GAME,
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunk)));
    }
    now_ms = 12000;
    rig_buffered.matches[0]->advance(now_ms, idle);
    CHECK(rig_buffered.matches[0]->last_round_faults().empty());
    CHECK(rig_buffered.matches[0]->online_round_phase() == session::RoundPhase::COMPLETE);

    // On an ordinary 20 ms service tick with one reveal tick remaining, all
    // 69 already-buffered chunks are still drained before the tick expires.
    SimultaneousRig rig_last_tick(2, 30);
    now_ms = 0;
    REQUIRE(rig_last_tick.matches[0]->submit_online_round(empty_host, nonce_for(10)));
    rig_last_tick.wires[0].host_end.push(
        wh::protocol::framing::frame(wh::protocol::framing::Channel::GAME,
                                     session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                     session::encode_commit({.round = 0, .hash = large_hash}))));
    rig_last_tick.matches[0]->advance(now_ms, idle);
    REQUIRE(rig_last_tick.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    now_ms = 9980;
    rig_last_tick.matches[0]->advance(now_ms, idle);
    REQUIRE(rig_last_tick.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    for (const auto& chunk : large_chunks) {
        rig_last_tick.wires[0].host_end.push(wh::protocol::framing::frame(
            wh::protocol::framing::Channel::GAME,
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunk)));
    }
    now_ms = 10000;
    rig_last_tick.matches[0]->advance(now_ms, idle);
    CHECK(rig_last_tick.matches[0]->last_round_faults().empty());
    CHECK(rig_last_tick.matches[0]->online_round_phase() == session::RoundPhase::COMPLETE);

    // Control packets queued ahead of the 69-chunk reveal on the last tick
    // still count as poll progress so the buffered reveal is not expired.
    SimultaneousRig rig_last_tick_ctrl(2, 30);
    now_ms = 0;
    REQUIRE(rig_last_tick_ctrl.matches[0]->submit_online_round(empty_host, nonce_for(11)));
    rig_last_tick_ctrl.wires[0].host_end.push(
        wh::protocol::framing::frame(wh::protocol::framing::Channel::GAME,
                                     session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                     session::encode_commit({.round = 0, .hash = large_hash}))));
    rig_last_tick_ctrl.matches[0]->advance(now_ms, idle);
    REQUIRE(rig_last_tick_ctrl.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    now_ms = 9980;
    rig_last_tick_ctrl.matches[0]->advance(now_ms, idle);
    REQUIRE(rig_last_tick_ctrl.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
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
    now_ms = 10000;
    rig_last_tick_ctrl.matches[0]->advance(now_ms, idle);
    CHECK(rig_last_tick_ctrl.matches[0]->last_round_faults().empty());
    CHECK(rig_last_tick_ctrl.matches[0]->online_round_phase() == session::RoundPhase::COMPLETE);

    // More than 16 control packets ahead of a 69-chunk reveal defer the final
    // deadline tick until the buffered input finishes draining.
    SimultaneousRig rig_last_tick_ctrl24(2, 30);
    now_ms = 0;
    REQUIRE(rig_last_tick_ctrl24.matches[0]->submit_online_round(empty_host, nonce_for(12)));
    rig_last_tick_ctrl24.wires[0].host_end.push(
        wh::protocol::framing::frame(wh::protocol::framing::Channel::GAME,
                                     session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                     session::encode_commit({.round = 0, .hash = large_hash}))));
    rig_last_tick_ctrl24.matches[0]->advance(now_ms, idle);
    REQUIRE(rig_last_tick_ctrl24.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    now_ms = 9980;
    rig_last_tick_ctrl24.matches[0]->advance(now_ms, idle);
    REQUIRE(rig_last_tick_ctrl24.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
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
    now_ms = 10000;
    rig_last_tick_ctrl24.matches[0]->advance(now_ms, idle);
    CHECK(rig_last_tick_ctrl24.matches[0]->last_round_faults().empty());
    rig_last_tick_ctrl24.matches[0]->advance(now_ms, idle);
    CHECK(rig_last_tick_ctrl24.matches[0]->last_round_faults().empty());
    CHECK(rig_last_tick_ctrl24.matches[0]->online_round_phase() == session::RoundPhase::COMPLETE);

    // More than 16 control packets ahead of a client commit defer explicit
    // close_online_round() until the buffered commit is drained into CLOSE_LIST.
    SimultaneousRig rig_close_ctrl24(2, 30);
    now_ms = 0;
    const std::uint32_t close_start_checksum = rig_close_ctrl24.matches[0]->checksum();
    const RoundInput guest_move = rig_close_ctrl24.record(1, Key::RIGHT, 0, 6);
    REQUIRE(rig_close_ctrl24.matches[0]->submit_online_round(empty_host, nonce_for(13)));
    REQUIRE(rig_close_ctrl24.matches[1]->submit_online_round(guest_move, nonce_for(14)));
    rig_close_ctrl24.matches[0]->advance(now_ms, idle);
    REQUIRE(rig_close_ctrl24.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING);
    for (std::uint32_t count = 0; count < 1100; ++count) {
        rig_close_ctrl24.wires[0].host_end.push(wh::protocol::framing::frame(
            wh::protocol::framing::Channel::GAME,
            session::packet({.slot = 1, .type = session::PacketType::BARRIER_ACK, .value = count}, {})));
    }
    rig_close_ctrl24.matches[1]->advance(now_ms + 7 * FRAME_MS, idle);
    rig_close_ctrl24.wires[0].pump();
    REQUIRE(rig_close_ctrl24.matches[0]->close_online_round(now_ms).has_value());
    CHECK(rig_close_ctrl24.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING);
    rig_close_ctrl24.matches[0]->advance(now_ms, idle);
    CHECK(rig_close_ctrl24.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    std::uint64_t play_ms = now_ms + 8 * FRAME_MS;
    for (int tick = 0; tick < 400 && (rig_close_ctrl24.matches[0]->round_number() == 0 ||
                                      rig_close_ctrl24.matches[1]->round_number() == 0);
         ++tick) {
        rig_close_ctrl24.advance_all(play_ms);
    }
    CHECK(rig_close_ctrl24.matches[0]->last_round_faults().empty());
    CHECK(rig_close_ctrl24.matches[0]->checksum() == rig_close_ctrl24.matches[1]->checksum());
    CHECK(rig_close_ctrl24.matches[0]->checksum() != close_start_checksum);

    // A 12-second stall before close_online_round(12000) with a commit followed
    // by trailing control packets still anchors REVEALING to 12,000 ms.
    SimultaneousRig rig_close_anchor(2, 30);
    now_ms = 0;
    REQUIRE(rig_close_anchor.matches[0]->submit_online_round(empty_host, nonce_for(15)));
    rig_close_anchor.matches[0]->advance(now_ms, idle);
    rig_close_anchor.wires[0].host_end.push(
        wh::protocol::framing::frame(wh::protocol::framing::Channel::GAME,
                                     session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                     session::encode_commit({.round = 0, .hash = large_hash}))));
    for (std::uint32_t count = 0; count < 2000; ++count) {
        rig_close_anchor.wires[0].host_end.push(wh::protocol::framing::frame(
            wh::protocol::framing::Channel::GAME,
            session::packet({.slot = 1, .type = session::PacketType::BARRIER_ACK, .value = count}, {})));
    }
    now_ms = 12000;
    REQUIRE(rig_close_anchor.matches[0]->close_online_round(now_ms).has_value());
    CHECK(rig_close_anchor.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    rig_close_anchor.matches[0]->advance(now_ms, idle);
    CHECK(rig_close_anchor.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    CHECK(rig_close_anchor.matches[0]->last_round_faults().empty());

    // Sustained BARRIER_ACK spam across frames cannot stall close_online_round()
    // or prevent REVEAL_TIMEOUT from firing.
    SimultaneousRig rig_spam(2, 30);
    now_ms = 0;
    REQUIRE(rig_spam.matches[0]->submit_online_round(empty_host, nonce_for(16)));
    rig_spam.matches[0]->advance(now_ms, idle);
    const auto spam_control = [&](std::uint32_t count) {
        for (std::uint32_t index = 0; index < count; ++index) {
            rig_spam.wires[0].host_end.push(wh::protocol::framing::frame(
                wh::protocol::framing::Channel::GAME,
                session::packet({.slot = 1, .type = session::PacketType::BARRIER_ACK, .value = index}, {})));
        }
    };
    spam_control(2000);
    REQUIRE(rig_spam.matches[0]->close_online_round(now_ms).has_value());
    for (int step = 0; step < 10 && rig_spam.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING;
         ++step) {
        spam_control(2000);
        now_ms += FRAME_MS;
        rig_spam.matches[0]->advance(now_ms, idle);
    }
    CHECK(rig_spam.matches[0]->online_round_phase() != session::RoundPhase::COMMITTING);

    SimultaneousRig rig_reveal_spam(2, 30);
    now_ms = 0;
    REQUIRE(rig_reveal_spam.matches[0]->submit_online_round(empty_host, nonce_for(17)));
    rig_reveal_spam.wires[0].host_end.push(
        wh::protocol::framing::frame(wh::protocol::framing::Channel::GAME,
                                     session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                     session::encode_commit({.round = 0, .hash = large_hash}))));
    rig_reveal_spam.matches[0]->advance(now_ms, idle);
    REQUIRE(rig_reveal_spam.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    for (int step = 0; step < 20 && rig_reveal_spam.matches[0]->online_round_phase() == session::RoundPhase::REVEALING;
         ++step) {
        for (std::uint32_t index = 0; index < 2000; ++index) {
            rig_reveal_spam.wires[0].host_end.push(wh::protocol::framing::frame(
                wh::protocol::framing::Channel::GAME,
                session::packet({.slot = 1, .type = session::PacketType::BARRIER_ACK, .value = index}, {})));
        }
        now_ms += 1000;
        rig_reveal_spam.matches[0]->advance(now_ms, idle);
    }
    CHECK(rig_reveal_spam.matches[0]->online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(rig_reveal_spam.matches[0]->last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});
}

TEST_CASE("omitted client exits RecordingStage automatically when the online round completes",
          "[game][online][simultaneous]") {
    SimultaneousRig rig(2);
    std::uint64_t now_ms = 0;

    REQUIRE(rig.matches[1]->start_recording_stage().has_value());
    REQUIRE(rig.matches[1]->recording_stage());
    REQUIRE(rig.matches[0]->submit_online_round({.team = 1, .frames = {}}, nonce_for(1)));
    REQUIRE(rig.matches[0]->close_online_round(now_ms).has_value());

    for (int tick = 0; tick < 400 && (rig.matches[0]->round_number() == 0 || rig.matches[1]->round_number() == 0);
         ++tick) {
        rig.advance_all(now_ms);
    }

    CHECK_FALSE(rig.matches[1]->recording_stage());
    CHECK(rig.matches[0]->round_number() == 1);
    CHECK(rig.matches[1]->round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
}

TEST_CASE("host drains final round messages before ROUND_ENDED and drops stalled recipients after limit",
          "[game][online][simultaneous]") {
    auto confirm_quit = [](Match& match, Devices& devices, std::uint64_t& now_ms) {
        auto press_escape = [&] {
            devices.apply(KeyEvent{.key = Key::ESCAPE, .down = true});
            match.advance(now_ms, devices);
            now_ms += FRAME_MS;
            devices.apply(KeyEvent{.key = Key::ESCAPE, .down = false});
            match.advance(now_ms, devices);
            now_ms += FRAME_MS;
        };
        auto click = [&](std::int32_t dy) {
            devices.apply(wh::controls::PointerMotion{.dx = 0, .dy = dy});
            devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = true});
            match.advance(now_ms, devices);
            now_ms += FRAME_MS;
            devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = false});
            match.advance(now_ms, devices);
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

    // Case 1: throttled peer clears backlog during final drain; ROUND_FINAL arrives before ROUND_ENDED.
    SimultaneousRig rig(2);
    std::uint64_t now_ms = 0;
    Devices host_devices;
    rig.wires[0].host_end.set_unsent(4096);
    REQUIRE(rig.matches[0]->submit_online_round({.team = 1, .frames = {}}, nonce_for(1)));
    REQUIRE(rig.matches[0]->close_online_round(now_ms).has_value());
    for (int tick = 0; tick < 400 && rig.matches[0]->round_number() == 0; ++tick) {
        now_ms += FRAME_MS;
        rig.matches[0]->advance(now_ms, host_devices);
    }
    REQUIRE(rig.matches[0]->round_number() == 1);
    confirm_quit(*rig.matches[0], host_devices, now_ms);
    for (int tick = 0; tick < 80; ++tick) {
        now_ms += FRAME_MS;
        rig.matches[0]->advance(now_ms, host_devices);
    }
    // Fade finished (50 frames), yet ROUND_ENDED waits while ROUND_FINAL is blocked.
    CHECK_FALSE(rig.matches[0]->end().has_value());
    rig.wires[0].host_end.set_unsent(0);
    for (int tick = 0; tick < 10 && !rig.matches[0]->end(); ++tick) {
        now_ms += FRAME_MS;
        rig.matches[0]->advance(now_ms, host_devices);
        rig.wires[0].pump();
    }
    CHECK(rig.matches[0]->end() == wh::game::MatchEnd::ROUND_ENDED);
    CHECK(rig.wires[0].host_end.connected());
    CHECK(rig.matches[0]->finish_online(1).has_value());

    // Case 2: permanently stalled peer is disconnected once the 10-second final drain expires.
    SimultaneousRig stalled(2);
    std::uint64_t now2 = 0;
    Devices host_devices2;
    stalled.wires[0].host_end.set_unsent(4096);
    REQUIRE(stalled.matches[0]->submit_online_round({.team = 1, .frames = {}}, nonce_for(2)));
    REQUIRE(stalled.matches[0]->close_online_round(now2).has_value());
    for (int tick = 0; tick < 400 && stalled.matches[0]->round_number() == 0; ++tick) {
        now2 += FRAME_MS;
        stalled.matches[0]->advance(now2, host_devices2);
    }
    REQUIRE(stalled.matches[0]->round_number() == 1);
    confirm_quit(*stalled.matches[0], host_devices2, now2);
    for (int tick = 0; tick < 80; ++tick) {
        now2 += FRAME_MS;
        stalled.matches[0]->advance(now2, host_devices2);
    }
    CHECK_FALSE(stalled.matches[0]->end().has_value());
    now2 += 12000;
    stalled.matches[0]->advance(now2, host_devices2);
    CHECK_FALSE(stalled.wires[0].host_end.connected());
    CHECK(stalled.matches[0]->end() == wh::game::MatchEnd::ROUND_ENDED);
    CHECK(stalled.matches[0]->finish_online(1).has_value());
}

TEST_CASE("online simultaneous rounds enforce the scheme's turn duration symmetrically",
          "[game][online][simultaneous]") {
    SimultaneousRig rig(2, 10);
    CHECK(rig.matches[0]->max_round_frames() == 500);

    wh::controls::ActionLog at_limit;
    at_limit.frames.resize(500);
    wh::controls::ActionLog over_limit;
    over_limit.frames.resize(501);
    CHECK_FALSE(rig.matches[0]->submit_online_round({.team = 1, .frames = over_limit}).has_value());
    REQUIRE(rig.matches[0]->submit_online_round({.team = 1, .frames = at_limit}).has_value());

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
    rig.matches[0]->advance(now_ms, idle);
    REQUIRE(rig.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);

    for (const auto& chunk : bad_chunks) {
        rig.wires[0].host_end.push(wh::protocol::framing::frame(
            wh::protocol::framing::Channel::GAME,
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunk)));
    }
    for (int tick = 0; tick < 60 && rig.matches[0]->last_round_faults().empty(); ++tick) {
        now_ms += FRAME_MS;
        rig.matches[0]->advance(now_ms, idle);
    }
    CHECK(rig.matches[0]->online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK(rig.matches[0]->last_round_faults() ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::INVALID_REVEAL}});
}

TEST_CASE("online simultaneous Immediate stays in sync across rounds with a shot in flight",
          "[game][online][simultaneous]") {
    const auto record_bazooka = [](SimultaneousRig& rig, std::size_t slot, std::uint64_t start_ms) {
        Match& match = *rig.matches.at(slot);
        REQUIRE(match.start_recording_stage().has_value());
        Devices devices;
        std::uint64_t now = start_ms;
        // Select Bazooka (F1), hold Space briefly, then release so the shot is
        // still flying when Round 1's recorded input ends.
        devices.apply(KeyEvent{.key = Key::F1, .down = true});
        match.advance(now, devices);
        now += FRAME_MS;
        devices.apply(KeyEvent{.key = Key::F1, .down = false});
        match.advance(now, devices);
        now += FRAME_MS;
        devices.apply(KeyEvent{.key = Key::SPACE, .down = true});
        for (int step = 0; step < 5; ++step) {
            match.advance(now, devices);
            now += FRAME_MS;
        }
        devices.apply(KeyEvent{.key = Key::SPACE, .down = false});
        for (int step = 0; step < 2; ++step) {
            match.advance(now, devices);
            now += FRAME_MS;
        }
        auto recorded = match.finish_recording_stage();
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
        REQUIRE(
            rig.matches[0]->submit_online_round(host_input, nonce_for(static_cast<std::uint8_t>(10 + expected_round))));
        REQUIRE(rig.matches[1]->submit_online_round(guest_input,
                                                    nonce_for(static_cast<std::uint8_t>(30 + expected_round))));
        CAPTURE(expected_round, rig.matches[0]->backend());
        std::array<bool, 2> saw_blast{};
        for (int tick = 0; tick < 600 && (rig.matches[0]->round_number() == expected_round ||
                                          rig.matches[1]->round_number() == expected_round);
             ++tick) {
            rig.advance_all(now_ms);
            for (std::size_t peer = 0; peer < saw_blast.size(); ++peer) {
                if (!saw_blast.at(peer) && rig.matches.at(peer)->backend() == wh::game::DrawBackend::SDL) {
                    saw_blast.at(peer) = !rig.matches.at(peer)->frame().effects.lights.empty();
                }
            }
        }
        REQUIRE(rig.matches[0]->round_number() == expected_round + 1);
        REQUIRE(rig.matches[1]->round_number() == expected_round + 1);
        CHECK(rig.matches[0]->last_round_faults().empty());
        CHECK(rig.matches[1]->last_round_faults().empty());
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
            REQUIRE(rig.matches.at(peer)->submit_online_round(
                inputs.at(peer), nonce_for(static_cast<std::uint8_t>(std::size_t{2} * round + peer))));
        }

        for (std::size_t tick = 0; tick < 2 * PLACEMENT_FRAMES &&
                                   (rig.matches[0]->round_number() == round || rig.matches[1]->round_number() == round);
             ++tick) {
            rig.advance_all(now_ms);
        }

        for (const auto& peer : rig.matches) {
            CAPTURE(peer->steps(), peer->online_round_phase(), peer->playing_out(), peer->end());
            REQUIRE(peer->round_number() == round + 1);
            CHECK(peer->last_round_faults().empty());
            CHECK(peer->checksum() == rig.matches[0]->checksum());
            CHECK(peer->steps() == rig.matches[0]->steps());
        }
        return rig.matches[0]->steps() - before;
    };

    for (std::uint32_t round = 0; round < 4; ++round) {
        CAPTURE(round);
        const std::array teams{rig.matches[0]->online_local_team(), rig.matches[1]->online_local_team()};
        REQUIRE((teams == std::array{1, 0} || teams == std::array{0, 2}));
        const std::size_t owner = teams[0] == 1 ? 0 : 1;
        const std::size_t other = 1 - owner;
        ++placements.at(owner);
        CHECK_FALSE(rig.matches.at(other)->start_recording_stage());
        CHECK(rig.matches[0]->max_round_frames() == PLACEMENT_FRAMES);
        CHECK(rig.matches[1]->max_round_frames() == PLACEMENT_FRAMES);
        std::array<RoundInput, 2> inputs{};
        if (round == 1) {
            Match& match = *rig.matches.at(owner);
            REQUIRE(match.start_recording_stage());
            Devices devices;
            match.advance(now_ms, devices);
            now_ms += FRAME_MS;
            devices.apply(wh::controls::PointerMotion{.dx = -80, .dy = -150});
            match.advance(now_ms, devices);
            now_ms += FRAME_MS;
            devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = true});
            match.advance(now_ms, devices);
            now_ms += FRAME_MS;
            devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = false});
            for (std::size_t tick = 0; tick < 100 && !match.recording_placement_finished(); ++tick) {
                match.advance(now_ms, devices);
                now_ms += FRAME_MS;
            }
            REQUIRE(match.recording_placement_finished());
            auto recorded = match.finish_recording_stage();
            REQUIRE(recorded);
            inputs.at(owner) = std::move(*recorded);
            inputs.at(other).team = static_cast<std::int32_t>(other + 1);
            inputs.at(other).frames.frames.resize(PLACEMENT_FRAMES);
            CHECK(play(round, inputs) < PLACEMENT_FRAMES);
        } else {
            CHECK(play(round, inputs) >= PLACEMENT_FRAMES);
        }
    }

    CHECK(placements == std::array<std::size_t, 2>{2, 2});
    REQUIRE(rig.matches[0]->online_local_team() == 1);
    REQUIRE(rig.matches[1]->online_local_team() == 2);
    const std::size_t limit = rig.matches[0]->max_round_frames();
    REQUIRE(limit == 100);
    CHECK(rig.matches[1]->max_round_frames() == limit);
    const auto host = rig.record(0, Key::LEFT, now_ms, limit);
    const auto guest = rig.record(1, Key::RIGHT, now_ms, 17);
    REQUIRE(host.frames.size() == limit);
    now_ms += limit * FRAME_MS;
    CHECK(play(4, {host, guest}) <= limit + 2);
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
            REQUIRE(rig.matches[0]->submit_online_round(host, nonce_for(static_cast<std::uint8_t>(2 * round))));
            REQUIRE(
                rig.matches[1]->submit_online_round(RoundInput{}, nonce_for(static_cast<std::uint8_t>(2 * round + 1))));
            for (int tick = 0;
                 tick < 1000 && (rig.matches[0]->round_number() == round || rig.matches[1]->round_number() == round);
                 ++tick) {
                rig.advance_all(now_ms);
            }

            REQUIRE(rig.matches[0]->round_number() == round + 1);
            REQUIRE(rig.matches[1]->round_number() == round + 1);
            CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
        };

        for (std::uint32_t round = 0; round < PLACEMENT_ROUNDS; ++round) {
            play(round, {});
        }

        REQUIRE(rig.matches[0]->max_round_frames() == COMBAT_FRAMES);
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
    constexpr std::size_t COMBAT_FRAMES = 100;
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
                rig.matches.at(slot)->advance(now_ms, idle);
            }
        }

        now_ms += FRAME_MS;
    };
    const auto submit = [&](std::size_t slot) {
        REQUIRE(rig.matches.at(slot)->submit_online_round(
            RoundInput{}, nonce_for(static_cast<std::uint8_t>(std::size_t{3} * round + slot))));
    };
    const auto drop = [&] {
        rig.wires[0].host_end.lost();
        rig.wires[0].client_end.lost();
        left = true;
    };
    const auto finish = [&] {
        CAPTURE(round);
        for (int tick = 0;
             tick < 1200 && (rig.matches[0]->round_number() == round || rig.matches[2]->round_number() == round);
             ++tick) {
            advance();
        }

        REQUIRE(rig.matches[0]->round_number() == round + 1);
        REQUIRE(rig.matches[2]->round_number() == round + 1);
        CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
        CHECK(rig.matches[0]->steps() == rig.matches[2]->steps());
        ++round;
    };

    // Play empty placements up to the one the player leaves in.
    while ((rig.matches[LEAVER]->online_local_team() != 0) != owner_leaves) {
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
        rig.matches[LEAVER]->advance(now_ms, idle);
        rig.matches[2]->advance(now_ms, idle);
        rig.wires[0].pump();
        rig.wires[1].pump();
        rig.matches[0]->advance(now_ms, idle);
        REQUIRE(rig.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
        now_ms += FRAME_MS;
    }

    drop();
    finish();
    const std::vector<session::RoundFault> gone{{.peer = LEAVER, .fault = session::RoundPeerFault::DISCONNECTED}};
    CHECK(rig.matches[0]->last_round_faults() == gone);
    CHECK(rig.matches[2]->last_round_faults() == gone);

    // The two players who stayed place the rest of their worms, one at a time.
    while (rig.matches[0]->max_round_frames() != COMBAT_FRAMES) {
        CAPTURE(round);
        REQUIRE(round < 6);
        CHECK(rig.matches[2]->max_round_frames() == rig.matches[0]->max_round_frames());
        CHECK((rig.matches[0]->online_local_team() != 0) != (rig.matches[2]->online_local_team() != 0));
        submit(0);
        submit(2);
        finish();
        CHECK(rig.matches[0]->last_round_faults().empty());
    }

    // Combat opens for both at once.
    CHECK(rig.matches[2]->max_round_frames() == COMBAT_FRAMES);
    CHECK(rig.matches[0]->online_local_team() == 1);
    CHECK(rig.matches[2]->online_local_team() == 3);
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
    if ((rig.matches[1]->online_local_team() != 0) != owner_leaves) {
        REQUIRE(rig.matches[0]->submit_online_round(RoundInput{}, nonce_for(1)));
        REQUIRE(rig.matches[1]->submit_online_round(RoundInput{}, nonce_for(2)));
        for (int tick = 0; tick < 1200 && rig.matches[0]->round_number() == 0; ++tick) {
            rig.advance_all(now_ms);
        }

        REQUIRE((rig.matches[0]->online_local_team() == 0) == owner_leaves);
    }

    REQUIRE(rig.matches[0]->submit_online_round(RoundInput{}, nonce_for(3)));
    rig.wires[0].host_end.lost();
    rig.wires[0].client_end.lost();
    for (int tick = 0; tick < 1200 && !rig.matches[0]->end(); ++tick) {
        rig.matches[0]->advance(now_ms, idle);
        now_ms += FRAME_MS;
    }

    CHECK(rig.matches[0]->end() == wh::game::MatchEnd::ROUND_ENDED);
}

TEST_CASE("online simultaneous Immediate gives each recording a fresh turn", "[game][online][simultaneous]") {
    SimultaneousRig rig(2, 10, wh::assets::WormheadTurnEndPolicy::IMMEDIATE);
    std::uint64_t now_ms = 0;
    const std::size_t full_turn = rig.matches[0]->max_round_frames();
    // Both authoritative simulations have already taken the opening step.
    // A recording's first frame can drive the worm in round zero too.
    CHECK(rig.matches[0]->steps() == 1);
    CHECK(rig.matches[1]->steps() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
    const auto play = [&](std::uint32_t round, const RoundInput& host, const RoundInput& guest) {
        const std::size_t before = rig.matches[0]->steps();
        const std::size_t recorded = std::max(host.frames.size(), guest.frames.size());
        CAPTURE(round, recorded);
        REQUIRE(rig.matches[0]->submit_online_round(host, nonce_for(static_cast<std::uint8_t>(2 * round))));
        REQUIRE(rig.matches[1]->submit_online_round(guest, nonce_for(static_cast<std::uint8_t>(2 * round + 1))));
        for (std::size_t tick = 0; tick < full_turn + 100 &&
                                   (rig.matches[0]->round_number() == round || rig.matches[1]->round_number() == round);
             ++tick) {
            rig.advance_all(now_ms);
        }

        for (const auto& peer : rig.matches) {
            CAPTURE(peer->steps(), peer->online_round_phase(), peer->playing_out(), peer->end());
            REQUIRE(peer->round_number() == round + 1);
            CHECK(peer->last_round_faults().empty());
            CHECK(peer->steps() == rig.matches[0]->steps());
            CHECK(peer->checksum() == rig.matches[0]->checksum());
        }
        // The freshly opened turn has consumed none of the verified frames.
        // An empty recording still closes its turn and opens another.
        CHECK(rig.matches[0]->steps() > before + recorded);
        CHECK(rig.matches[0]->steps() <= before + recorded + 2);
    };

    const RoundInput first_host = rig.record(0, Key::LEFT, now_ms, full_turn);
    const RoundInput first_guest = rig.record(1, Key::RIGHT, now_ms, 220);
    REQUIRE(first_host.frames.size() == full_turn);
    now_ms += full_turn * FRAME_MS;
    play(0, first_host, first_guest);

    const RoundInput short_host = rig.record(0, Key::LEFT, now_ms, 5);
    const RoundInput short_guest = rig.record(1, Key::RIGHT, now_ms, 220);
    now_ms += short_guest.frames.size() * FRAME_MS;
    play(1, short_host, short_guest);

    const RoundInput host = rig.record(0, Key::RIGHT, now_ms, full_turn);
    const RoundInput guest = rig.record(1, Key::LEFT, now_ms, 17);
    REQUIRE(host.frames.size() == full_turn);
    now_ms += full_turn * FRAME_MS;
    play(2, host, guest);
    play(3, {.team = 1, .frames = {}}, {.team = 2, .frames = {}});
    const RoundInput last_host = rig.record(0, Key::LEFT, now_ms, 17);
    const RoundInput last_guest = rig.record(1, Key::RIGHT, now_ms, 31);
    now_ms += last_guest.frames.size() * FRAME_MS;
    play(4, last_host, last_guest);
}
