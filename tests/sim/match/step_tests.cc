// SPDX-License-Identifier: GPL-3.0-or-later
#include <manager/event_listener.hh>
#include <match/presence.hh>
#include <weapons/traits.hh>
#include <weapons/weapon_settings.hh>

#include <wh/sim/match.hh>
#include <wh/sim/state/match_setup.hh>
#include <wh/sim/state/state_stream.hh>

#include <support/match_checks.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace wh::sim;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::TestMatch;

namespace {

// The manager with a team and one worm, the landscape entity, and decor
// listener 0x1B with one decor sprite.
struct Fixture {
    MatchState state{};
    ObjectId root;
    ObjectId listener;
    ObjectId decor;
    ObjectId landscape;
    ObjectId worm;

    Fixture() {
        state.settings.logic_version = 400;
        state.data.handles.capacity = HANDLE_SLOTS;
        state.setup.map_left = Fixed::from_int(0);
        state.setup.map_right = Fixed::from_int(1000);
        root = state.objects.add_root(Manager{});
        LandscapeEntity land{};
        land.entity.block.layer = Layer::LANDSCAPE;
        landscape = state.objects.add(root, land);
        Team team{};
        team.block.team = 1;
        const ObjectId team_id = state.objects.add(root, team);
        // A worm standing on the map, well above its bottom.
        state.data.frame.lowest_spawn_y = 1000;
        Worm worm_object{};
        worm_object.entity.block.layer = Layer::STANDING_WORMS;
        worm_object.entity.block.state = std::to_underlying(WormState::IDLE);
        worm_object.entity.block.y = Fixed::from_int(100);
        worm_object.block.team = 1;
        worm_object.block.slot = 1;
        worm = state.objects.add(team_id, worm_object);
        state.objects.add(team_id, Gravestone{});
        EventListener decor_listener{};
        decor_listener.keys = {.first = 0, .second = 0x1B};

        // Listener 0x1B's set.
        for (const MessageId id :
             {MessageId::PRE_PHYSICS, MessageId::FRAME, MessageId::RENDER, MessageId::SET_WIND_TARGET}) {
            decor_listener.passes[static_cast<std::size_t>(id)] = 1;
        }

        listener = state.objects.add(root, decor_listener);
        Decor sprite{};
        sprite.block.frame_step = 3;
        sprite.block.x = Fixed::from_int(500);
        sprite.block.drift = Fixed::from_raw(0x100);
        decor = state.objects.add(listener, sprite);
        state.world.entities.append(landscape);
        state.world.entities.append(worm);
        state.world.layers[1].append(landscape);
        state.world.layers[2].append(worm);
    }

    DecorBlock& decor_block() { return state.objects.get<Decor>(decor).block; }

    LandscapeBlock& landscape_block() { return state.objects.get<LandscapeEntity>(landscape).block; }
};

Command wind_command(std::int32_t wind) { return {.id = MessageId::SET_WIND_TARGET, .payload = {wind}, .size = 4}; }

Command frame() { return {.id = MessageId::FRAME}; }

}  // namespace

TEST_CASE("a step without commands runs the frame and moves the counter on", "[step]") {
    Fixture fixture;
    fixture.state.data.frame.frame = 41;
    step(fixture.state, {});
    CHECK(fixture.state.data.frame.frame == 42u);
    CHECK(fixture.state.data.frame.stepping == 0u);
    // The decor heard the frame once.
    CHECK(fixture.decor_block().frame == 3);
}

TEST_CASE("a step plays the same with an observer that listens to nothing", "[step]") {
    struct Silent final : MatchObserver {};

    Fixture plain;
    Fixture watched;
    Silent silent;
    const std::vector<Command> commands{wind_command(0x20000), frame()};
    step(plain.state, commands);
    step(watched.state, commands, {}, &silent);
    CHECK(write_state(watched.state) == write_state(plain.state));
}

TEST_CASE("an observer can be owned through its base", "[step]") {
    struct Silent final : MatchObserver {};

    std::unique_ptr<MatchObserver> owned = std::make_unique<Silent>();
    owned->delivered(ObjectId{1}, Message{.id = MessageId::FRAME});
    owned.reset();
    CHECK(owned == nullptr);
}

TEST_CASE("the physics countdown moves one toward zero each step", "[step]") {
    // Far below zero, where the frame's own re-arming (to 12 while
    // something moves, from -12 up) leaves it alone.
    Fixture fixture;

    for (const auto& [before, after] : {std::pair{-50, -49}, std::pair{-20, -19}}) {
        fixture.state.data.frame.physics_countdown = before;
        step(fixture.state, {});
        CHECK(fixture.state.data.frame.physics_countdown == after);
    }
}

TEST_CASE("commands reach the objects in order and the frame command ends them", "[step]") {
    Fixture fixture;
    const std::vector<Command> commands{wind_command(0x20000), frame(), wind_command(0x50000)};
    step(fixture.state, commands);
    // The wind target arrived before the frame; the command after it did not.
    CHECK(fixture.decor_block().target_wind == Fixed::from_raw(0x20000));
    CHECK(fixture.landscape_block().target_wind == Fixed::from_raw(0x20000));
    CHECK(fixture.decor_block().frame == 3);
    // One step of wind easing toward the new target.
    CHECK(fixture.decor_block().wind == Fixed::from_raw(327));
    CHECK(fixture.landscape_block().wind == Fixed::from_raw(327));
}

TEST_CASE("a listener keeps the messages outside its set from its children", "[step]") {
    Fixture fixture;
    fixture.state.objects.get<EventListener>(fixture.listener)
        .passes[static_cast<std::size_t>(MessageId::SET_WIND_TARGET)] = 0;
    step(fixture.state, std::vector<Command>{wind_command(0x20000)});
    CHECK(fixture.decor_block().target_wind == Fixed{});
    CHECK(fixture.landscape_block().target_wind == Fixed::from_raw(0x20000));
}

TEST_CASE("the wind snaps to a target less than a step away", "[step]") {
    Fixture fixture;
    fixture.decor_block().wind = Fixed::from_raw(1000);
    fixture.decor_block().target_wind = Fixed::from_raw(500);
    fixture.landscape_block().wind = Fixed::from_raw(-100);
    step(fixture.state, {});
    CHECK(fixture.decor_block().wind == Fixed::from_raw(1000 - 327));
    CHECK(fixture.landscape_block().wind == Fixed{});
    step(fixture.state, {});
    CHECK(fixture.decor_block().wind == Fixed::from_raw(500));
}

TEST_CASE("decor comes back on the far side 128 px past either edge", "[step]") {
    Fixture fixture;
    DecorBlock& block = fixture.decor_block();
    block.drift = Fixed{};
    block.x = Fixed::from_int(1128) + Fixed::from_raw(1);
    step(fixture.state, {});
    CHECK(block.x == Fixed::from_int(-128));
    block.x = Fixed::from_int(-128) - Fixed::from_raw(1);
    step(fixture.state, {});
    CHECK(block.x == Fixed::from_int(1128));
    // Wind drives the drift ten times over.
    block.x = Fixed::from_int(500);
    block.wind = Fixed::from_raw(2);
    block.target_wind = Fixed::from_raw(2);
    step(fixture.state, {});
    CHECK(block.x == Fixed::from_int(500) + Fixed::from_raw(20));
}

TEST_CASE("a step ends by squeezing every list and dropping removed objects", "[step]") {
    Fixture fixture;
    fixture.state.objects.remove(fixture.decor);
    fixture.state.world.entities.empty_slot(fixture.landscape);
    fixture.state.world.layers[1].empty_slot(fixture.landscape);
    step(fixture.state, {});
    CHECK(fixture.state.objects.find(fixture.decor) == nullptr);
    CHECK(fixture.state.objects.at(fixture.listener).children.size() == 0);
    CHECK(fixture.state.world.entities.size() == 1);
    CHECK(fixture.state.world.layers[1].size() == 0);
}

TEST_CASE("the stream's layout names where each value landed", "[step]") {
    const Fixture fixture;
    StateLayout layout;
    const StateImage image = write_state(fixture.state, &layout);
    REQUIRE_FALSE(layout.empty());
    CHECK(layout.front().what == "frame block");
    CHECK(layout.front().offset == 0u);
    CHECK(layout.front().size == sizeof(FrameBlock));
    const auto worm_block =
        std::ranges::find_if(layout, [](const StateSpan& span) { return span.what == "worm block"; });
    REQUIRE(worm_block != layout.end());
    CHECK(worm_block->object == "worm 1.1");
    CHECK(worm_block->offset + worm_block->size <= image.hashed.size());
    // Without a layout the bytes are the same.
    CHECK(write_state(fixture.state) == image);
}

TEST_CASE("a listener passes on every message numbered 98 or more", "[step]") {
    EventListener listener{};
    listener.passes[2] = 1;
    CHECK(passes_on(listener, MessageId::FRAME));
    CHECK_FALSE(passes_on(listener, MessageId::PRE_PHYSICS));
    CHECK(passes_on(listener, MessageId::LOCK_FACING));
    CHECK_FALSE(passes_on(listener, MessageId::TEAM_READY));
}

TEST_CASE("network, checksum and replay commands stay in the engine", "[step]") {
    TestMatch match({1});
    const std::vector<Command> commands{
        {.id = MessageId::CONTROL_SPACER}, {.id = MessageId::PLAYER_LEFT}, {.id = MessageId::TEAM_CONTROL}, frame()};
    step(match.state, commands);
    CHECK_FALSE(noted(match.state, "an engine command that changes the match (22 or 119)"));
    CHECK(match.state.data.frame.frame == 1u);
}

TEST_CASE("a command the engine ends the step at leaves the rest with no frame", "[step]") {
    TestMatch match({1});
    const std::vector<Command> commands{
        {.id = MessageId::TEAM_CONTROL}, {.id = MessageId::SYNC_CHECKSUM, .payload = {0, 0}, .size = 8}, frame()};
    std::vector<MessageId> asked;
    const auto until_sync = [&asked](const Command& command) {
        asked.push_back(command.id);
        return command.id != MessageId::SYNC_CHECKSUM;
    };
    CHECK(step(match.state, commands, {}, nullptr, until_sync) == 2);
    CHECK(asked == std::vector{MessageId::TEAM_CONTROL, MessageId::SYNC_CHECKSUM});
    CHECK(match.state.data.frame.frame == 0u);
    CHECK(step(match.state, commands) == 3);
    CHECK(match.state.data.frame.frame == 1u);
}

TEST_CASE("a turn's end queues the engine a frame when no worm with a player is in play", "[step]") {
    TestMatch match({1});
    EngineFrames& frames = match.state.transient.engine_frames;
    const std::vector<Command> ended{{.id = MessageId::CONTROL_SPACER}, frame()};
    // A worm with a player in play: the engine counts nothing.
    match.state.transient.active_teams.with_player = 1;
    step(match.state, ended);
    CHECK(frames == EngineFrames{});
    // None: a frame command goes to the end of the engine's queue, and the
    // count runs down from -1.
    match.state.transient.active_teams.with_player = 0;
    step(match.state, ended);
    CHECK(frames == EngineFrames{.own = -1, .queued = 1});
    // Once counting down, another 0 queues nothing.
    step(match.state, ended);
    CHECK(frames == EngineFrames{.own = -1, .queued = 1});
    // A 0 or a frame command after the engine's own frames starts the count
    // down; one own frame is not enough for a frame command.
    frames = {.own = 1};
    step(match.state, std::vector<Command>{{.id = MessageId::CONTROL_SPACER}});
    CHECK(frames.own == -1);
    frames = {.own = 1};
    step(match.state, std::vector<Command>{frame()});
    CHECK(frames.own == 1);
    frames = {.own = 2};
    step(match.state, std::vector<Command>{frame()});
    CHECK(frames.own == -1);
    CHECK(frames.queued == 0);
    // A step whose commands hold no frame command takes the one its 0
    // queued, rather than a frame of its own: one frame, nothing left queued.
    frames = {};
    const auto before = match.state.data.frame.frame;
    step(match.state, std::vector<Command>{{.id = MessageId::CONTROL_SPACER}});
    CHECK(match.state.data.frame.frame == before + 1);
    CHECK(frames == EngineFrames{.own = -1, .queued = 0});
}

TEST_CASE("while a recording plays, commands 6, 13 and 109 change its players' presence", "[step]") {
    TestMatch match({1, 1});
    Settings& settings = match.state.settings;
    settings.logic_version = 400;
    settings.header_format = 20;
    settings.participant_count = 3;
    settings.local_participant = 0;
    match.state.transient.presence.in_match = {1, 1, 1};
    const std::vector<Command> commands{{.id = MessageId::TEAM_CONTROL, .payload = {2}, .size = 4},
                                        {.id = MessageId::TEAM_STATUS, .payload = {1, 2}, .size = 8},
                                        {.id = MessageId::PLAYER_LEFT, .payload = {2, 1}, .size = 8},
                                        {.id = MessageId::PLAYER_LEFT, .payload = {1, 6}, .size = 8},
                                        frame()};
    // Not while a match runs live.
    TestMatch live = match;
    step(live.state, commands);
    CHECK(live.state.transient.presence == match.state.transient.presence);

    settings.plays_recording = true;
    step(match.state, commands);
    const PlayerPresence& presence = match.state.transient.presence;
    CHECK(presence.leave_noted[2] == 1);
    // Reason 7 by the checksum, then 6 past 5 taken as none.
    CHECK(presence.left_reason[1] == LeaveReason::REASON_7);
    CHECK(presence.left_reason[2] == LeaveReason::LEFT);
    CHECK(presence.in_match == std::array<std::uint8_t, 13>{1, 0, 0});
}

TEST_CASE("command 43 is the team's surrender", "[step]") {
    TestMatch match({1, 1});
    match.state.transient.presence.in_match = {1, 1};
    step(match.state, std::vector<Command>{{.id = MessageId::SURRENDER, .payload = {2}, .size = 4}, frame()});
    CHECK(match.state.data.teams.teams[1].eliminated == 1u);
    CHECK(match.state.transient.presence.in_match[1] == 1);
}

TEST_CASE("between a played recording's turns a falling drop's announcement waits for the next step", "[step]") {
    TestMatch match({1});
    ManagerTurnBlock& turn = match.state.objects.get<Manager>(match.state.objects.root()).turn;
    turn.drop_falling = 1;
    match.state.settings.plays_recording = true;
    match.state.settings.recorded_online = true;
    // Nothing until the drop wants it.
    CHECK(produce_input(match.state).empty());
    CHECK(match.state.transient.announce_pending == 0);
    turn.drop_announced = 1;
    CHECK(produce_input(match.state).empty());
    CHECK(match.state.transient.announce_pending == 1);
    CHECK(turn.drop_announced == 0);
    // Not online, the manager queues command 23 instead.
    match.state.transient.announce_pending = 0;
    match.state.settings.recorded_online = false;
    turn.drop_announced = 1;
    const auto made = produce_input(match.state);
    REQUIRE(made.size() == 1);
    CHECK(made[0].id == MessageId::ANNOUNCE);
    CHECK(made[0].size == 0);
    CHECK(match.state.transient.announce_pending == 0);
    CHECK(turn.drop_announced == 0);
    // Live, too.
    match.state.settings.plays_recording = false;
    match.state.settings.recorded_online = true;
    turn.drop_announced = 1;
    REQUIRE(produce_input(match.state).size() == 1);
    CHECK(match.state.transient.announce_pending == 0);
    // A crate that landed wants nothing.
    turn.drop_falling = 0;
    turn.drop_announced = 1;
    CHECK(produce_input(match.state).empty());
    CHECK(turn.drop_announced == 1);
}

TEST_CASE("over a network this machine's turn quits the teams whose players no longer play", "[step]") {
    // Team 1 is this machine's player's, with its worm in play; teams 2 and 3
    // are players 1 and 2's.
    const auto quits = [](auto&& change) {
        TestMatch match({1, 1, 1});
        MatchState& state = match.state;
        state.setup.network = true;
        state.settings.local_player = 0;

        for (std::size_t team = 0; team < 3; ++team) {
            state.settings.roster[team].player = static_cast<std::int8_t>(team);
        }

        state.data.teams.teams[0].active_worm = 1;
        SessionPeers peers;
        peers.playing = {true, false, true};
        change(state, peers);
        std::vector<std::int32_t> teams;

        for (const Command& command : produce_input(state, peers)) {
            CHECK(command.id == MessageId::SURRENDER);
            CHECK(command.size == 4);
            teams.push_back(command.payload.at(0));
        }

        return teams;
    };
    CHECK(quits([](MatchState&, SessionPeers&) {}) == std::vector<std::int32_t>{2});
    CHECK(quits([](MatchState&, SessionPeers& peers) { peers.playing[2] = false; }) == std::vector<std::int32_t>{2, 3});
    // A player whose round's end was noted, a team out, a team without a
    // player: none quits.
    CHECK(quits([](MatchState& state, SessionPeers&) { state.transient.presence.leave_noted[1] = 1; }).empty());
    CHECK(quits([](MatchState& state, SessionPeers&) { state.data.teams.teams[1].eliminated = 1; }).empty());
    CHECK(quits([](MatchState& state, SessionPeers&) { state.settings.roster[1].player = -1; }).empty());
    // Not this machine's turn, or no network: nothing.
    CHECK(quits([](MatchState& state, SessionPeers&) { state.data.teams.teams[0].active_worm = 0; }).empty());
    CHECK(quits([](MatchState& state, SessionPeers&) { state.settings.local_player = 1; }).empty());
    CHECK(quits([](MatchState& state, SessionPeers&) { state.setup.network = false; }).empty());
}

TEST_CASE("a team's player past the session's slots is noted, not quit", "[step]") {
    TestMatch match({1, 1});
    MatchState& state = match.state;
    state.setup.network = true;
    state.settings.roster[0].player = 0;
    state.settings.roster[1].player = 13;
    state.data.teams.teams[0].active_worm = 1;
    SessionPeers peers;
    peers.playing[0] = true;
    CHECK(produce_input(state, peers).empty());
    CHECK(std::ranges::find(state.unported.parts, "a team's player past the session's thirteen") !=
          state.unported.parts.end());
}

TEST_CASE("a step starts from the cursor where this machine's input left it", "[step]") {
    TestMatch match({1});
    const MatchCursor start = match.state.transient.cursor;
    step(match.state, std::vector<Command>{frame()});
    CHECK(match.state.transient.cursor == start);
    const MatchCursor moved{.x = Fixed::from_int(12), .y = Fixed::from_int(-7)};
    step(match.state, std::vector<Command>{frame()}, LocalInput{.cursor = moved});
    CHECK(match.state.transient.cursor == moved);
}

TEST_CASE("a recorded step is preceded by message PRODUCE_INPUT when the engine sends it", "[step]") {
    TestMatch match({1});
    ManagerTurnBlock& turn = match.state.objects.get<Manager>(match.state.objects.root()).turn;
    turn.drop_falling = 1;
    match.state.transient.active_teams.with_player = 0;
    const auto announced = [&] {
        turn.drop_announced = 1;
        match.state.transient.announce_pending = 0;
        before_recorded_step(match.state);
        return turn.drop_announced == 0;
    };
    // A live match: before every step, its command 23 recorded already.
    CHECK(announced());
    CHECK(match.state.transient.announce_pending == 0);
    // A played online recording: between turns only, and the next step
    // sends message ANNOUNCE.
    match.state.settings.plays_recording = true;
    match.state.settings.recorded_online = true;
    match.state.transient.active_teams.with_player = 1;
    CHECK_FALSE(announced());
    match.state.transient.active_teams.with_player = 0;
    CHECK(announced());
    CHECK(match.state.transient.announce_pending == 1);
    // A played offline one: never.
    match.state.settings.recorded_online = false;
    CHECK_FALSE(announced());
}

TEST_CASE("a step's start clears the announcement and the first frame's tracked pairs", "[step]") {
    TestMatch match({1});
    match.state.transient.announce_pending = 1;
    std::array<TrackedPair, TRACKED_PAIR_COUNT> pairs{};
    pairs[3] = {.first_worm = 17, .second_worm = 18, .value = 5};
    match.state.tracked = pairs;
    step(match.state, {});
    CHECK(match.state.transient.announce_pending == 0);
    CHECK((*match.state.tracked)[3].first_worm == 0);
    // Only on frame 0.
    (*match.state.tracked)[3].first_worm = 17;
    step(match.state, {});
    CHECK((*match.state.tracked)[3].first_worm == 17);
}

TEST_CASE("the scheme's drop comes every 250 frames, from frame 250", "[step]") {
    // This match has no turn order: the drop's peek at the next team is
    // what shows it ran.
    constexpr std::string_view PEEKED = "a division WA.exe faults on (a turn order without alliances or teams)";

    for (const auto& [frame, on, runs] :
         {std::tuple{0U, true, false}, std::tuple{249U, true, false}, std::tuple{250U, true, true},
          std::tuple{500U, true, true}, std::tuple{250U, false, false}}) {
        CAPTURE(frame, on);
        TestMatch match({1});
        match.state.settings.periodic_weapon_drops = on;
        match.state.data.frame.frame = frame;
        step(match.state, {});
        CHECK(noted(match.state, PEEKED) == runs);
    }
}

TEST_CASE("the scheme's forced weapon values give the sheep endless fuses every step", "[step]") {
    TestMatch match({1});
    match.state.data.random.excluded_drop_kind_shift = 1;
    match.state.settings.weapon_options = 2;
    step(match.state, {});
    const auto shots = [&](Weapon weapon) {
        return weapon_settings<LaunchSettings>(weapon_def(match.state.setup, weapon)).shots;
    };
    CHECK(shots(Weapon::SUPER_SHEEP).first_shot.fuse_ms == 100000000);
    CHECK(shots(Weapon::AQUA_SHEEP).first_shot.fuse_ms == 100000000);
    CHECK(shots(Weapon::SHEEP_LAUNCHER).second_shot.fuse_ms == 100000000);
    CHECK(shots(Weapon::SHEEP_LAUNCHER).first_shot.fuse_ms == 0);
}

TEST_CASE("input before the frame is scanned for weapon choices first", "[step]") {
    TestMatch match({1});
    const std::vector<Command> commands{{.id = MessageId::SET_TARGET, .payload = {1, 2}, .size = 8},
                                        {.id = MessageId::SELECT_WEAPON, .payload = {1, 0, 0, 0}, .size = 16},
                                        frame()};
    step(match.state, commands);
    CHECK(match.state.data.frame.frame == 1u);
}

TEST_CASE("the engine keeps its network, checksum, replay and status commands", "[step]") {
    TestMatch match({1});
    // The team takes its weapon as the aim's when the manager hears the input
    // scan (message INPUT_SCAN), which a command for the manager before the frame
    // would start.
    match.team(1).block.weapon = Weapon::CLUSTER_BOMB;
    std::vector<Command> commands;

    for (const MessageId id :
         {MessageId::CONTROL_SPACER, MessageId::SYNC_CHECKSUM, MessageId::START_CHECKSUM, MessageId::LOADING_PERCENT,
          MessageId::TEAM_STATUS, MessageId::CHAT, MessageId::CHECKSUM_STATUS, MessageId::UNKNOWN_102,
          MessageId::TEAM_ROUTING, MessageId::CHECKSUM_DISAGREED, MessageId::PLAYER_LEFT, MessageId::BAD_PACKET,
          MessageId::BAD_COMMANDS, MessageId::BLOB, MessageId::PACKETS_SKIPPED}) {
        commands.push_back({.id = id});
    }

    commands.push_back(frame());
    step(match.state, commands);
    CHECK(match.team(1).transient.aim_weapon == Weapon::NONE);
    CHECK_FALSE(noted(match.state, "an engine command that changes the match (22 or 119)"));
    CHECK(match.state.data.frame.frame == 1u);
}

TEST_CASE("a played peer's report ends the engine's step with no frame", "[step]") {
    const auto report = [](std::int32_t team, std::int32_t size, std::int32_t kind, std::int32_t about) {
        return Command{.id = MessageId::BLOB, .payload = {team, size, kind | (about << 8), 0, 0, 0, 0}, .size = 28};
    };
    const auto frames_after = [](bool playback, const std::vector<Command>& commands) {
        TestMatch match({1, 1});
        match.state.settings.participant_count = 3;
        match.state.settings.plays_recording = playback;
        step(match.state, commands);
        return match.state.data.frame.frame;
    };
    // Kind 2 from player 2 about player 1, as a recording's checksum report.
    CHECK(frames_after(true, {report(2, 0x12, 2, 1)}) == 0u);
    CHECK(frames_after(true, {report(2, 0xE, 3, 0)}) == 0u);
    CHECK(frames_after(true, {report(0, 0xA, 4, 2)}) == 0u);
    // The commands after it wait for the next step.
    CHECK(frames_after(true, {report(2, 0x12, 2, 1), frame()}) == 0u);
    {
        TestMatch match({1, 1});
        match.state.settings.participant_count = 3;
        match.state.settings.plays_recording = true;
        const std::vector<Command> commands{frame(), report(2, 0x12, 2, 1), frame()};
        CHECK(step(match.state, commands) == 1u);
        CHECK(step(match.state, std::span(commands).subspan(1)) == 1u);
        CHECK(step(match.state, std::span(commands).subspan(2)) == 1u);
        CHECK(match.state.data.frame.frame == 2u);
    }

    // Live, or a report the engine rejects, is kept like any other.
    CHECK(frames_after(false, {report(2, 0x12, 2, 1)}) == 1u);
    CHECK(frames_after(true, {report(3, 0x12, 2, 1)}) == 1u);   // from no player
    CHECK(frames_after(true, {report(2, 0x11, 2, 1)}) == 1u);   // too short
    CHECK(frames_after(true, {report(2, 0x12, 5, 1)}) == 1u);   // another kind
    CHECK(frames_after(true, {report(2, 0x12, 2, 3)}) == 1u);   // about no player
    CHECK(frames_after(true, {report(2, 0x12, 2, 0xFF)}) == 1u);  // about -1, unsigned
    // A payload too short to hold a report's header.
    CHECK(frames_after(true, {Command{.id = MessageId::BLOB, .payload = {2, 0x12}, .size = 8}}) == 1u);
}

TEST_CASE("with peers, the report of the player whose team is in play ends the step with no frame", "[step]") {
    const auto frames_after = [](bool peers, std::int32_t with_player, std::int32_t player) {
        TestMatch match({1, 1});
        match.state.settings.peers = peers;
        match.state.transient.active_teams.with_player = with_player;
        match.state.transient.active_teams.last_player = 2;
        const std::vector<Command> commands{{.id = MessageId::TEAM_STATUS, .payload = {player, 0}, .size = 8}, frame()};
        // The frame after it waits for the next step.
        const std::size_t taken = step(match.state, commands);
        return std::pair{taken, match.state.data.frame.frame};
    };
    CHECK(frames_after(true, 1, 2) == std::pair{std::size_t{1}, 0u});
    // Another player's, no team with a player in play, or no peers.
    CHECK(frames_after(true, 1, 1) == std::pair{std::size_t{2}, 1u});
    CHECK(frames_after(true, 0, 2) == std::pair{std::size_t{2}, 1u});
    CHECK(frames_after(false, 1, 2) == std::pair{std::size_t{2}, 1u});
}

TEST_CASE("the scheme's anti-lock aim levels every worm's aim once between turns", "[step]") {
    TestMatch match({2});
    match.state.settings.anti_lock_aim = true;
    const auto aim_both = [&](std::int32_t aim) {
        for (const std::uint32_t slot : {1u, 2u}) {
            match.worm(1, slot).block.aim_angle = match.worm(1, slot).block.shown_aim_angle = aim;
        }
    };
    const auto aimed = [&](std::int32_t aim) {
        return match.worm(1, 1).block.aim_angle == aim && match.worm(1, 2).block.aim_angle == aim;
    };
    aim_both(0x9C00);
    // The engine's own frame takes no command, so nothing is levelled.
    step(match.state, std::vector<Command>{});
    CHECK(aimed(0x9C00));
    // The first command between turns levels the aim, and only the first.
    step(match.state, std::vector<Command>{frame()});
    CHECK(aimed(0x8000));
    CHECK(match.worm(1, 1).block.shown_aim_angle != 0x9C00);
    CHECK(match.state.transient.aim_levelled == 1);
    aim_both(0x9C00);
    step(match.state, std::vector<Command>{frame()});
    CHECK(aimed(0x9C00));
    // A command during a turn re-arms it.
    match.state.data.frame.turn_team = 1;
    step(match.state, std::vector<Command>{frame()});
    CHECK(aimed(0x9C00));
    CHECK(match.state.transient.aim_levelled == 0);
    match.state.data.frame.turn_team = 0;
    step(match.state, std::vector<Command>{frame()});
    CHECK(aimed(0x8000));
    // Without the scheme's option the aim stays.
    match.state.settings.anti_lock_aim = false;
    match.state.transient.aim_levelled = 0;
    aim_both(0x9C00);
    step(match.state, std::vector<Command>{frame()});
    CHECK(aimed(0x9C00));
}

TEST_CASE("the anti-lock aim passes over the world list's empty slots and removed entities", "[step]") {
    TestMatch match({3});
    match.state.settings.anti_lock_aim = true;

    for (const std::uint32_t slot : {1u, 2u, 3u}) {
        match.worm(1, slot).block.aim_angle = 0x9C00;
    }

    // Worm 1.2 has left the world's list; worm 1.3 is removed but still in it.
    CHECK(match.state.world.entities.empty_slot(match.worm_id(1, 2)));
    match.state.objects.remove(match.worm_id(1, 3));
    step(match.state, std::vector<Command>{frame()});
    CHECK(match.worm(1, 1).block.aim_angle == 0x8000);
    CHECK(match.worm(1, 2).block.aim_angle == 0x9C00);
    // The engine's end of input is never handed on, so it levels nothing.
    match.state.data.frame.turn_team = 1;
    step(match.state, std::vector<Command>{frame()});
    match.state.data.frame.turn_team = 0;
    match.worm(1, 1).block.aim_angle = 0x9C00;
    step(match.state, std::vector<Command>{Command{.id = MessageId::END_OF_INPUT}});
    CHECK(match.worm(1, 1).block.aim_angle == 0x9C00);
}

TEST_CASE("a peer's end of the match goes to the manager unless it answers with a kind past 2", "[step]") {
    struct Case {
        std::int32_t kind;
        std::int32_t answer;
        bool manager;
    };

    for (const Case test : {Case{7, 0, true}, Case{2, 1, true}, Case{1, 1, true}, Case{0, 1, true}, Case{3, 1, false},
                            Case{9, 1, false}, Case{-1, 1, false}}) {
        CAPTURE(test.kind, test.answer);
        TestMatch match({1});
        match.state.transient.sync.snapshot_taken = 1;
        step(match.state, std::vector<Command>{
                              {.id = MessageId::MATCH_END, .payload = {test.kind, test.answer}, .size = 8}, frame()});
        // Its entry (20 bytes) and the frame's (12).
        CHECK(match.state.transient.replay_log.write == (test.manager ? 32 : 12));
        // As message SURRENDER it would have been team 1's surrender.
        CHECK(match.state.data.teams.teams[0].eliminated == 0u);
    }
}

namespace {

// Team 1's worm, in the turn, owed its placement, with two Teleports; how
// many it keeps.
std::int32_t teleports_after(TestMatch& match, const std::vector<Command>& commands, const LocalInput& input = {}) {
    std::int32_t& teleports = match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(Weapon::TELEPORT)];
    teleports = 2;
    match.team(1).block.has_turn = 1;
    match.worm(1, 1).block.placement_owed = 1;
    step(match.state, commands, input);
    return teleports;
}

}  // namespace

TEST_CASE("a peer's end of the match the manager takes gives back owed placements from logic version 77", "[step]") {
    const std::vector<Command> ending{{.id = MessageId::MATCH_END, .payload = {7, 0}, .size = 8}, frame()};
    TestMatch match({1});
    CHECK(teleports_after(match, ending) == 1);
    // Not once the round's end has begun, nor for the engine's answer.
    CHECK(teleports_after(match, ending, LocalInput{.engine_frame_held = true}) == 2);
    CHECK(teleports_after(
              match, std::vector<Command>{{.id = MessageId::MATCH_END, .payload = {4, 1}, .size = 8}, frame()}) == 2);
    TestMatch old({1});
    old.state.settings.logic_version = 76;
    CHECK(teleports_after(old, ending) == 2);
}

TEST_CASE("once a peer's end of the match begins the round's end a played recording takes no frame of its own",
          "[step]") {
    for (const bool playback : {false, true}) {
        CAPTURE(playback);
        TestMatch match({1});
        match.state.settings.plays_recording = playback;
        match.state.transient.sync.snapshot_taken = 1;
        step(match.state, std::vector<Command>{{.id = MessageId::MATCH_END, .payload = {7, 0}, .size = 8}});
        // The command's entry (20 bytes), then the engine's frame (12) unless held.
        CHECK(match.state.transient.replay_log.write == (playback ? 20 : 32));
    }
}

TEST_CASE("the round's end a driver begins gives back owed placements from logic version 77", "[step]") {
    TestMatch match({1});
    std::int32_t& teleports = match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(Weapon::TELEPORT)];
    teleports = 2;
    match.team(1).block.has_turn = 1;
    match.worm(1, 1).block.placement_owed = 1;
    begin_round_end(match.state);
    CHECK(teleports == 1);
    CHECK(match.worm(1, 1).block.placement_owed == 0);
    TestMatch old({1});
    old.state.settings.logic_version = 76;
    old.state.data.teams.inventories[0].counts[static_cast<std::size_t>(Weapon::TELEPORT)] = 2;
    old.team(1).block.has_turn = 1;
    old.worm(1, 1).block.placement_owed = 1;
    begin_round_end(old.state);
    CHECK(old.state.data.teams.inventories[0].counts[static_cast<std::size_t>(Weapon::TELEPORT)] == 2);
}

TEST_CASE("a player quitting while its team is in play ends the step with the engine's own frame", "[step]") {
    TestMatch match({1});
    Settings& settings = match.state.settings;
    settings.plays_recording = true;
    settings.container_format = 16;
    settings.participant_count = 3;
    settings.local_participant = 0;
    reset_presence(match.state);
    ActiveTeams& active = match.state.transient.active_teams;
    active.count = 1;
    active.last_player = 2;
    const std::vector<Command> commands{
        {.id = MessageId::PLAYER_QUITS, .payload = {2}, .size = 4}, {.id = MessageId::WALK_LEFT}, frame()};
    CHECK(step(match.state, commands) == 1);
    CHECK(match.state.data.frame.frame == 1u);
    CHECK(match.state.transient.presence.left_reason[2] == LeaveReason::LEFT);
    // The rest are the next step's.
    CHECK(step(match.state, std::span(commands).subspan(1)) == 2);
    CHECK(match.state.data.frame.frame == 2u);
    // Another player's team in play: the manager takes it, and the step goes on.
    active.last_player = 1;
    CHECK(step(match.state, commands) == 3);
    CHECK(match.state.data.frame.frame == 3u);
}

TEST_CASE("a step whose commands all stay in the engine still scans for input and runs its frame", "[step]") {
    TestMatch match({1});
    match.team(1).block.weapon = Weapon::CLUSTER_BOMB;
    step(match.state, std::vector<Command>{{.id = MessageId::PLAYER_LEFT}});
    // With no frame command the step starts with the input scan.
    CHECK(match.team(1).transient.aim_weapon == Weapon::CLUSTER_BOMB);
    CHECK(match.state.data.frame.frame == 1u);
}

TEST_CASE("the forced weapon values need the scheme's option bit", "[step]") {
    TestMatch match({1});
    match.state.data.random.excluded_drop_kind_shift = 1;
    match.state.settings.weapon_options = 1;
    step(match.state, {});
    CHECK(first_shot_of(weapon_def(match.state.setup, Weapon::SUPER_SHEEP)).fuse_ms == 0);
    // Nor without the match's flag.
    match.state.data.random.excluded_drop_kind_shift = 0;
    match.state.settings.weapon_options = 2;
    step(match.state, {});
    CHECK(first_shot_of(weapon_def(match.state.setup, Weapon::SUPER_SHEEP)).fuse_ms == 0);
}

// ---- the instant replay's log of commands ----

TEST_CASE("while the turn's snapshot is kept, the manager's commands and the frame go into the replay's log",
          "[step]") {
    Fixture fixture;
    fixture.state.transient.sync.snapshot_taken = 1;
    // A wind command of 4 bytes (16 for its entry) and the frame (12).
    step(fixture.state, std::vector<Command>{wind_command(0x20000), frame()});
    CHECK(fixture.state.transient.replay_log.write == 28);
    // A step without a frame command: the engine's own frame, logged after it.
    step(fixture.state, {});
    CHECK(fixture.state.transient.replay_log.write == 40);
    // The log keeps the commands, each where its entry starts.
    CHECK(fixture.state.transient.replay_log.entries ==
          std::vector<LoggedCommand>{{.offset = 0, .command = wind_command(0x20000)},
                                     {.offset = 16, .command = frame()},
                                     {.offset = 28, .command = frame()}});
    // Unless the engine holds it: no frame, nothing logged.
    step(fixture.state, {}, LocalInput{.engine_frame_held = true});
    CHECK(fixture.state.transient.replay_log.write == 40);
    // Engine commands are not logged; without a snapshot nothing is.
    step(fixture.state, std::vector<Command>{Command{.id = MessageId::CHAT}, frame()});
    CHECK(fixture.state.transient.replay_log.write == 52);
    fixture.state.transient.sync.snapshot_taken = 0;
    step(fixture.state, std::vector<Command>{wind_command(0x20000), frame()});
    CHECK(fixture.state.transient.replay_log.write == 52);
}

TEST_CASE("the announcement a step starts with is logged; a new snapshot empties the log", "[step]") {
    Fixture fixture;
    TurnSync& sync = fixture.state.transient.sync;
    sync.snapshot_taken = 1;
    fixture.state.transient.announce_pending = 1;
    step(fixture.state, {});
    CHECK(fixture.state.transient.replay_log.write == 24);
    CHECK(fixture.state.transient.replay_log.entries ==
          std::vector<LoggedCommand>{{.offset = 0, .command = Command{.id = MessageId::ANNOUNCE}},
                                     {.offset = 12, .command = frame()}});
    sync.snapshot_taken = 0;
    sync.ready = 1;
    step(fixture.state, {});
    CHECK(sync.snapshot_taken == 1u);
    const ReplayLog& log = fixture.state.transient.replay_log;
    CHECK(log.write == 0);
    CHECK(log.read == 0);
    CHECK(log.entries.empty());
}

TEST_CASE("while the replay plays, each command taken moves the log's read; the last empties it", "[step]") {
    Fixture fixture;
    fixture.state.transient.sync.replaying = 1;
    ReplayLog& log = fixture.state.transient.replay_log;
    // A wind command of 4 bytes (16 for its entry) and two frames (12 each);
    // the entries themselves are not needed (a state taken over has none).
    log.write = 40;
    step(fixture.state, std::vector<Command>{wind_command(0x20000), frame()}, LocalInput{.queue_drained = false});
    CHECK(log.read == 28);
    CHECK(log.write == 40);
    // The engine's step's pop of the last entry puts write and read back to 0.
    step(fixture.state, std::vector<Command>{frame()}, LocalInput{.queue_drained = true});
    CHECK(log.read == 0);
    CHECK(log.write == 0);
    // The drained queue ended the replay; outside it the queue is not the log.
    CHECK(fixture.state.transient.sync.replaying == 0u);
    log.read = 16;
    log.write = 40;
    step(fixture.state, std::vector<Command>{frame()});
    CHECK(log.read == 16);
}

TEST_CASE("a log more than 95 percent full drops the snapshot; past its end it goes on from the start", "[step]") {
    struct Case {
        std::int32_t write;
        std::int32_t read;
        std::uint32_t kept;
        std::int32_t after;
    };

    for (const Case test : {
             Case{62914, 0, 1, 62926},   // 95 percent: the frame goes in
             Case{62915, 0, 0, 62915},   // past 95 percent: the snapshot is dropped
             Case{100, 4000, 1, 112},    // behind the reader
             Case{65530, 3000, 1, 12},   // no room at the end: from the start
         }) {
        CAPTURE(test.write, test.read);
        Fixture fixture;
        TurnSync& sync = fixture.state.transient.sync;
        sync.snapshot_taken = 1;
        fixture.state.transient.replay_log = {.write = test.write, .read = test.read, .entries = {}};
        step(fixture.state, {});
        CHECK(sync.snapshot_taken == test.kept);
        CHECK(fixture.state.transient.replay_log.write == test.after);

        // The frame's entry starts where the log put it.
        if (test.kept != 0) {
            CHECK(fixture.state.transient.replay_log.entries.at(0).offset == test.after - 12);
        }
    }
}
