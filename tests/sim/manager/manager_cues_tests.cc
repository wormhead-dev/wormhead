// SPDX-License-Identifier: GPL-3.0-or-later
// The sounds the manager tells (docs/design/audio-emit-sites.md): the turn
// timer's hurry line and ticks, time up, the turn's end lines, the round's
// end, sudden death and the match's start, cowards, and the team panel's
// drops and bounces.
#include <manager/manager_frame.hh>
#include <manager/manager_update.hh>
#include <manager/standings.hh>
#include <manager/turn.hh>

#include <wh/math/random.hh>

#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <type_traits>
#include <vector>

using namespace wh::sim;
using wh::ids::EffectSample;
using wh::ids::Sound;
using wh::ids::SpeechCategory;
using wh::ids::SpeechLine;
using wh::math::Fixed;
using wh::sim::testing::TestMatch;

namespace {

template <typename F>
void as_manager(TestMatch& match, const F& f) {
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            f(object, delivery);
        }
    });
}

void update(TestMatch& match) {
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { update_turn(manager, delivery); });
}

void tell(TestMatch& match, MessageId id, std::initializer_list<std::int32_t> words = {}) {
    const Payload payload = payload_of(words);
    match.deliver(match.root, Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
}

Sound line(std::uint8_t team, SpeechCategory said) { return SpeechLine{.team = team, .line = said}; }

// The sounds queued since the last call, in order.
std::vector<SoundQueued> take_queued(TestMatch& match) {
    std::vector<SoundQueued> queued = match.events.told<SoundQueued>();
    match.events.events.clear();
    return queued;
}

std::vector<Sound> take_sounds(TestMatch& match) {
    std::vector<Sound> sounds;

    for (const SoundQueued& queued : take_queued(match)) {
        sounds.push_back(queued.sound);
    }

    return sounds;
}

bool has(const std::vector<Sound>& sounds, const Sound& sound) { return std::ranges::contains(sounds, sound); }

// A generator state whose next draw on frame 0 is one `wanted` accepts.
std::uint32_t state_drawing(const std::function<bool(std::uint32_t)>& wanted) {
    for (std::uint32_t state = 0;; ++state) {
        if (wanted(wh::math::MatchRandom(state).next(0))) {
            return state;
        }
    }
}

// Team 1's turn with 30 seconds left; the physics still runs.
TestMatch turn_match() {
    TestMatch match({1, 1});
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    match.state.data.frame.physics_countdown = 5;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.team = 1;
    turn.worm = 1;
    turn.last_team = 1;
    turn.last_worm = 1;
    turn.turn_time_left_ms = 30000;
    match.team(1).block.has_turn = 1;
    match.worm(1, 1).block.has_turn = 1;
    return match;
}

// Between turns, the physics settled and team 1 next.
TestMatch between_turns() {
    TestMatch match({1, 1});
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    match.state.settings.fixed_wind = true;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.turn_end_phase = 1;
    turn.scheduler_team_count = 2;
    turn.cursors.teams[0] = 1;
    turn.cursors.teams[1] = 2;
    return match;
}

bool react(TestMatch& match) {
    bool said = false;
    as_manager(match, [&](Manager& manager, MatchDelivery& delivery) { said = react_to_turn(manager, delivery); });
    return said;
}

}  // namespace

TEST_CASE("the last five seconds: a hurry line, then a tick each second, and a last tick at the end",
          "[manager cues]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.turn_time_left_ms = 5020;
    update(match);
    CHECK(take_queued(match).empty());
    // Under five seconds the team says hurry, once.
    update(match);
    CHECK(take_sounds(match) == std::vector{line(1, SpeechCategory::HURRY)});
    // A new second ticks, a twentieth lower for each second left, rounded up.
    turn.turn_time_left_ms = 4000;
    update(match);
    const auto ticks = take_queued(match);
    REQUIRE(ticks.size() == 1);
    CHECK(ticks[0].sound == Sound{EffectSample::TIMER_TICK});
    CHECK(ticks[0].priority == 8);
    CHECK(ticks[0].pitch.raw() == 0x10000 - 0x40000 / 20);
    // The same second ticks no more.
    update(match);
    CHECK(take_queued(match).empty());
    // The time running out ticks, and the timer box ticks the new second
    // (the worm's turn still running, the time is not up yet).
    turn.turn_time_left_ms = 20;
    match.record(1, 1).turn_running = 1;
    update(match);
    const auto last = take_queued(match);
    REQUIRE(last.size() == 2);
    CHECK(last[0].pitch.raw() == 0x10000);
    CHECK(last[1].pitch.raw() == 0x10000);
}

TEST_CASE("a turn out of time without a retreat: the nearest other team finds it boring", "[manager cues]") {
    TestMatch match = turn_match();
    match.manager().turn.turn_time_left_ms = 20;
    match.manager().turn.timer_warning_played = 1;
    match.manager().turn.last_timer_second = 0;
    update(match);
    CHECK(take_sounds(match) == std::vector{Sound{EffectSample::TIMER_TICK}, line(2, SpeechCategory::BORING)});
}

TEST_CASE("sudden death sounds before its line, and the match's start sounds after its announcement",
          "[manager cues]") {
    TestMatch sudden = between_turns();
    sudden.manager().turn.sudden_death_turns = 1;
    update(sudden);
    CHECK(has(take_sounds(sudden), Sound{EffectSample::SUDDEN_DEATH}));

    TestMatch start = between_turns();
    start.manager().turn.match_start_pending = 1;
    update(start);
    CHECK(has(take_sounds(start), Sound{EffectSample::START_ROUND}));
}

TEST_CASE("a drawn round is boring to the turn's speaker, if there is one", "[manager cues]") {
    for (const std::uint32_t speaker : {0u, 2u}) {
        TestMatch match = between_turns();
        match.state.data.teams.teams[0].eliminated = 1;
        match.state.data.teams.teams[1].eliminated = 1;
        match.manager().turn.speech_team = speaker;
        update(match);
        CHECK(take_sounds(match) ==
              (speaker == 0 ? std::vector<Sound>{} : std::vector{line(2, SpeechCategory::BORING)}));
    }
}

TEST_CASE("a turn ended without a shot, or a team giving up, is a coward's", "[manager cues]") {
    for (const std::uint32_t shot : {0u, 1u}) {
        TestMatch match = turn_match();
        match.manager().turn.shot_ended_turn = shot;
        tell(match, MessageId::END_TURN);
        CHECK(take_sounds(match) == (shot == 0 ? std::vector{line(2, SpeechCategory::COWARD)} : std::vector<Sound>{}));
    }

    // Team 2 gives up during team 1's turn: team 1 calls it a coward.
    TestMatch match = turn_match();
    tell(match, MessageId::SURRENDER, {2});
    CHECK(take_sounds(match) == std::vector{line(1, SpeechCategory::COWARD)});
}

TEST_CASE("a team that hurt itself hears from the nearest other team, or says bummer", "[manager cues]") {
    const std::vector<std::pair<std::uint32_t, Sound>> picks{{0U, line(2, SpeechCategory::STUPID)},
                                                             {1U, line(2, SpeechCategory::OI_NUTTER)},
                                                             {2U, line(1, SpeechCategory::BUMMER)}};
    for (const auto& [pick, said] : picks) {
        TestMatch match({1, 1});
        match.state.data.random.match_random =
            state_drawing([pick](std::uint32_t draw) { return (draw >> 16) % 3 == pick; });
        ManagerTurnBlock& turn = match.manager().turn;
        turn.self_kill_team = 1;
        turn.shot_ended_turn = 1;
        CHECK(react(match));
        CHECK(take_sounds(match) == std::vector{said});
    }

    // Without its conditions it says nothing.
    TestMatch quiet({1, 1});
    quiet.manager().turn.self_kill_team = 1;
    CHECK(react(quiet));
    CHECK(take_sounds(quiet).empty());
}

TEST_CASE("the turn's end lines, one at most, in the order WA.exe asks", "[manager cues]") {
    struct Case {
        std::function<void(ManagerTurnBlock&)> set;
        Sound said;
    };

    const std::vector<Case> cases{
        {[](ManagerTurnBlock& turn) {
             turn.damage_dealt = 10;
             turn.speech_team = 1;
         },
         line(1, SpeechCategory::FIRST_BLOOD)},
        {[](ManagerTurnBlock& turn) { turn.ally_kill_team = 2; }, line(2, SpeechCategory::TRAITOR)},
        {[](ManagerTurnBlock& turn) { turn.status_teams[0] = 2; }, line(2, SpeechCategory::PERFECT)},
        {[](ManagerTurnBlock& turn) { turn.status_teams[1] = 2; }, line(2, SpeechCategory::AMAZING)},
        {[](ManagerTurnBlock& turn) { turn.status_teams[2] = 2; }, line(2, SpeechCategory::EXCELLENT)},
        {[](ManagerTurnBlock& turn) { turn.status_teams[3] = 2; }, line(2, SpeechCategory::BRILLIANT)},
        {[](ManagerTurnBlock& turn) {
             turn.status_teams[3] = 1;
             turn.ally_kill_team = 2;
         },
         line(2, SpeechCategory::TRAITOR)},
        {[](ManagerTurnBlock& turn) { turn.killed_by_team = 2; }, line(2, SpeechCategory::REVENGE)},
        {[](ManagerTurnBlock& turn) {
             turn.worm_died = 1;
             turn.last_team = 1;
             turn.last_worm = 1;
         },
         line(1, SpeechCategory::FATALITY)},
    };

    for (const Case& test : cases) {
        TestMatch match({1, 1});
        test.set(match.manager().turn);
        CHECK(react(match));
        CHECK(take_sounds(match) == std::vector{test.said});
    }
}

TEST_CASE("the team hurt most swears revenge by the draw's high half", "[manager cues]") {
    const std::vector<std::pair<std::uint32_t, SpeechCategory>> picks{{0U, SpeechCategory::ILL_GET_YOU},
                                                                      {1U, SpeechCategory::JUST_YOU_WAIT},
                                                                      {2U, SpeechCategory::YOULL_REGRET_THAT}};
    for (const auto& [pick, said] : picks) {
        TestMatch match({1, 1});
        match.state.data.random.match_random =
            state_drawing([pick](std::uint32_t draw) { return (draw >> 16) % 3 == pick; });
        ManagerTurnBlock& turn = match.manager().turn;
        turn.reacted = 1;
        turn.damage_dealt = 10;
        turn.highest_damage_team = 2;
        CHECK(react(match));
        CHECK(take_sounds(match) == std::vector{line(2, said)});
    }
}

TEST_CASE("a shot that hurt nobody: missed, says the nearest other team, or oops, by bit 16", "[manager cues]") {
    for (const bool bit : {false, true}) {
        TestMatch match({1, 1});
        match.state.data.random.match_random =
            state_drawing([bit](std::uint32_t draw) { return ((draw & 0x10000U) != 0) == bit; });
        ManagerTurnBlock& turn = match.manager().turn;
        turn.fired = 1;
        turn.speech_team = 1;
        CHECK(react(match));
        CHECK(take_sounds(match) == std::vector{bit ? line(2, SpeechCategory::MISSED) : line(1, SpeechCategory::OOPS)});
    }
}

TEST_CASE("a standing team wins flawlessly when none of its worms was hurt", "[manager cues]") {
    for (const std::uint32_t received : {0u, 5u}) {
        TestMatch match({1, 1});
        match.state.data.teams.teams[1].eliminated = 1;
        match.record(1, 1).damage_received = received;
        match.manager().turn.standing_cursor = 1;
        as_manager(match,
                   [](Manager& manager, MatchDelivery& delivery) { CHECK(announce_standing_team(manager, delivery)); });
        CHECK(take_sounds(match) ==
              std::vector{line(1, received == 0 ? SpeechCategory::FLAWLESS : SpeechCategory::VICTORY)});
    }
}

TEST_CASE("a team that starts to drop and a team that bounces sound after the panel's frame", "[manager cues]") {
    TestMatch match({1, 1});
    ManagerFrameBlock& frame = match.manager().frame;
    frame.water_rise_progress = -1;
    frame.quake_progress = -1;
    frame.flash_progress = -1;
    // Both teams in one alliance; team 2 beaten falls from the bottom.
    match.state.settings.roster[1].alliance = 0;
    build_standings(match.state);
    StandingsList& teams = match.state.transient.standings.teams[0];
    teams.skip_bounce = 0;
    match.state.data.teams.teams[1].eliminated = 1;
    REQUIRE(standings_begin_drop(match.state));
    CHECK(standings_drop_began(match.state));
    const auto run = [&] {
        as_manager(match, [](Manager& manager, MatchDelivery& delivery) { manager_frame_work(manager, delivery); });
    };
    run();
    const auto dropped = take_queued(match);
    REQUIRE(dropped.size() == 1);
    CHECK(dropped[0].sound == Sound{EffectSample::TEAM_DROP});
    CHECK_FALSE(standings_drop_began(match.state));

    // It falls for sixteen frames, then from the top of its bounce for
    // sixteen more, and lands at 16 times 0x20C, four times as loud.
    for (int step = 0; step < 30; ++step) {
        run();
    }

    CHECK(take_queued(match).empty());
    run();
    const auto bounced = take_queued(match);
    REQUIRE(bounced.size() == 1);
    CHECK(bounced[0].sound == Sound{EffectSample::TEAM_BOUNCE});
    CHECK(bounced[0].volume.raw() == 4 * 16 * 0x20C);
}

TEST_CASE("the top team of a list and a list built not to bounce land without a sound", "[manager cues]") {
    for (const auto& [index, skip] : {std::pair{0, 0}, std::pair{1, 1}}) {
        MatchState state{};
        state.settings.team_count = 2;
        state.data.teams.teams[0].worm_count = 1;
        state.data.teams.teams[0].worms[0].health = 100;
        state.data.teams.teams[1].worm_count = 1;
        state.data.teams.teams[1].worms[0].health = 100;
        build_standings(state);
        StandingsList& teams = state.transient.standings.teams[0];
        teams.skip_bounce = skip;
        teams.drop_state = DropState::BOUNCING;
        teams.drop_index = index;
        teams.drop_progress = 0xFFFF;
        teams.drop_velocity = 0x1000;
        CHECK(tick_standings(state) == 0);
    }
}

TEST_CASE("an earthquake and a flash hold their rumble at their strength", "[manager cues]") {
    TestMatch match({1});
    ManagerFrameBlock& frame = match.manager().frame;
    frame.water_rise_progress = -1;
    frame.flash_progress = -1;
    frame.quake_seconds = 2;
    frame.quake_progress = 0;
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { manager_frame_work(manager, delivery); });
    const auto held = match.events.told<SoundHeld>();
    REQUIRE(held.size() == 4);
    const auto expected = [&](EffectSample sound, std::int32_t volume, std::uint8_t field) {
        return SoundHeld{.sound = sound,
                         .loop = true,
                         .priority = 10,
                         .volume = Fixed::from_raw(volume),
                         .source = {},
                         .slot = SoundSlot{.owner = match.root, .field = field}};
    };
    CHECK(held[0] == expected(EffectSample::NUKE_PART1, 3276, 1));
    CHECK(held[1] == expected(EffectSample::NUKE_PART2, 3276, 2));
    CHECK(held[2] == expected(EffectSample::NUKE_PART1, 0, 3));
    CHECK(held[3] == expected(EffectSample::NUKE_PART2, 0, 4));
}

TEST_CASE("only a drop with no progress and no speed yet has just begun", "[manager cues]") {
    MatchState state{};
    StandingsList& teams = state.transient.standings.teams[2];
    CHECK_FALSE(standings_drop_began(state));
    teams.drop_state = DropState::FALLING;
    CHECK(standings_drop_began(state));
    teams.drop_velocity = 0x20C;
    CHECK_FALSE(standings_drop_began(state));
    teams.drop_progress = 0x20C;
    CHECK_FALSE(standings_drop_began(state));
    teams.drop_velocity = 0;
    CHECK_FALSE(standings_drop_began(state));
    teams.drop_progress = 0;
    teams.drop_state = DropState::BOUNCING;
    CHECK_FALSE(standings_drop_began(state));
}

TEST_CASE("over a network a turn's start sends what the session holds", "[manager cues]") {
    TestMatch offline = between_turns();
    update(offline);
    CHECK(offline.events.told<SessionDrain>().empty());

    TestMatch online = between_turns();
    online.state.setup.network = true;
    update(online);
    CHECK(online.events.told<SessionDrain>().size() == 1);
}

TEST_CASE("a turn's start moves the music on; sudden death loops its own track", "[manager cues]") {
    TestMatch start = between_turns();
    update(start);
    CHECK(start.events.told<MusicTurnStarted>().size() == 1);

    for (const bool ends_round : {false, true}) {
        TestMatch sudden = between_turns();
        sudden.state.settings.sudden_death_ends_round = ends_round;
        sudden.manager().turn.sudden_death_turns = 1;
        update(sudden);
        CHECK(sudden.events.told<MusicTrackLooped>() == std::vector{MusicTrackLooped{.track = ends_round ? 12 : 13}});
    }
}
