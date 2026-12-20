// SPDX-License-Identifier: GPL-3.0-or-later
// Realtime play, a WORMHEAD rule (wh/sim/state/realtime.hh): the gate, every
// team's turn starting and ending with the holder's, each team taking its own
// keys in the same frame, the race mode's turn that nothing ends, the hidden
// move's clock, refusals, collisions and crate claims, its order of ties, its
// marks and its worms moved apart; kind A's phases, kind B's shots and
// retreats; the checksum and the reload.
#include <manager/manager_update.hh>
#include <manager/turn.hh>
#include <match/attack_source.hh>
#include <match/draws.hh>
#include <match/realtime.hh>
#include <match/send.hh>
#include <objects/crate.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <worms/idle_animations.hh>
#include <worms/worm_pickup.hh>

#include <wh/ids/weapon.hh>
#include <wh/math/random.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/match.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/messages/push.hh>
#include <wh/sim/messages/weapon_put_away.hh>
#include <wh/sim/reload.hh>
#include <wh/sim/state/event_listener.hh>
#include <wh/sim/state/fire.hh>
#include <wh/sim/state/oil_drum.hh>
#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/realtime.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/state_stream.hh>
#include <wh/sim/state/weapon_def.hh>
#include <wh/sim/state/worm_state.hh>

#include <support/match_checks.hh>
#include <support/raw_payload.hh>
#include <support/test_match.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <set>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using wh::ids::Weapon;
using wh::sim::testing::px;
using wh::sim::testing::TestMatch;
using wh::sim::testing::TestWorld;

namespace {

void as_manager(TestMatch& match, auto&& work) {
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            work(object, delivery);
        }
    });
}

// Starting a turn for `team`, and the turn's teardown.
void start(TestMatch& match, std::int32_t team) {
    as_manager(match, [&](Manager& manager, MatchDelivery& delivery) { start_turn(manager, delivery, team); });
}

void end(TestMatch& match) {
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { end_turn(manager, delivery); });
}

// The manager's update, as the end of its frame runs it.
void update(TestMatch& match) {
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { update_turn(manager, delivery); });
}

// The manager hears message `id` with these payload words.
void tell(TestMatch& match, MessageId id, std::initializer_list<std::int32_t> words = {}) {
    const Payload payload = payload_of(words);
    match.deliver(match.root, Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
}

// Teams of one worm each, every one its own alliance, with a 45-second turn
// and a fixed wind of strength 0 (the wind draws nothing).
TestMatch teams(std::initializer_list<int> worms) {
    TestMatch match(worms);
    Settings& settings = match.state.settings;
    settings.win_condition = WinCondition::LAST_ALLIANCE;
    settings.fixed_wind = true;
    settings.turn_seconds = 45;
    return match;
}

// Three teams under the race mode.
TestMatch race() {
    TestMatch match = teams({1, 1, 1});
    enable_realtime(match.state, RealtimeRule{});
    return match;
}

std::uint8_t playing(const TestMatch& match) { return match.state.realtime.value().playing; }

constexpr RealtimeRule HIDDEN_RULE{.mode = RealtimeMode::HIDDEN_MOVE, .finish = {}};

// Three teams under the hidden move mode.
TestMatch hidden() {
    TestMatch match = teams({1, 1, 1});
    enable_realtime(match.state, HIDDEN_RULE);
    return match;
}

// Team `team`'s worm holds `weapon` at rest, ready to use it.
void hold(TestMatch& match, std::uint32_t team, Weapon weapon) {
    Worm& worm = match.worm(team, 1);
    worm.block.weapon = static_cast<std::uint32_t>(std::to_underlying(weapon));
    worm.block.active = 1;
    worm.entity.block.state = std::to_underlying(WormState::IDLE);
}

// A key of team `team`'s.
Command key(MessageId id, std::int32_t team) { return Command{.id = id, .payload = {team}, .size = 4}; }

// The commands a step kept, the messages the manager (`root`) heard and the
// sounds the step started.
class Watcher final : public MatchObserver {
public:
    explicit Watcher(ObjectId root = NO_OBJECT) : root_(root) {}

    void pushed(const Command& command) noexcept override { kept.push_back(command.id); }

    void delivered(ObjectId target, const Message& message) noexcept override {
        if (target == root_) {
            heard.push_back(message.id);
        }
    }

    void on_event(const MatchEvent& event) noexcept override {
        if (const auto* const sound = std::get_if<SoundStarted>(&event)) {
            sounds.push_back(sound->sound);
        }
    }

    std::vector<MessageId> kept;
    std::vector<MessageId> heard;
    std::vector<wh::ids::Sound> sounds;

private:
    ObjectId root_;
};

// A fidget is due: the idle animation is in the last tenth of its frame.
constexpr std::int32_t FRAME_END = 0xF000;

// Team 1's worm fidgets, after team 2's when `other_first`: its cooldown, its
// team's generator and the match's.
std::tuple<std::int32_t, std::uint32_t, std::uint32_t> fidget(bool realtime, bool other_first) {
    TestMatch match = teams({1, 1});
    if (realtime) {
        enable_realtime(match.state, RealtimeRule{});
    }

    wh::sim::testing::time_sprites(match.state);

    for (std::uint32_t team = 1; team <= 2; ++team) {
        Worm& worm = match.worm(team, 1);
        worm.animation = {};
        worm.animation.glyph = 185;
        worm.animation.value = FRAME_END;
    }

    if (other_first) {
        static_cast<void>(pick_idle_animation(match.worm(2, 1), match.state));
    }

    static_cast<void>(pick_idle_animation(match.worm(1, 1), match.state));
    const std::uint32_t own = realtime ? match.state.realtime.value().team_random[0] : 0;
    return {match.worm(1, 1).block.idle_animation_cooldown, own, match.state.data.random.match_random};
}

}  // namespace

TEST_CASE("without the rule only the holder's team plays and the checksum gains nothing", "[realtime]") {
    TestMatch match = teams({1, 1, 1});
    start(match, 1);
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.team(3).block.has_turn == 0);
    CHECK(realtime_plays(match.state, 1));
    CHECK_FALSE(realtime_plays(match.state, 2));
    CHECK_FALSE(realtime_plays(match.state, 0));
    CHECK_FALSE(realtime_active(match.state));
    CHECK_FALSE(realtime_turn(match.state));
    CHECK_FALSE(realtime_keeps_turn(match.state));
    CHECK(realtime_checksum(match.state) == 0);
    CHECK_FALSE(match.state.realtime.has_value());
}

TEST_CASE("the rule moves the match to the WORMHEAD logic version and acts only under it", "[realtime]") {
    TestMatch match = race();
    CHECK(match.state.settings.logic_version == WORMHEAD_LOGIC_VERSION);
    CHECK(realtime_active(match.state));
    CHECK(realtime_race(match.state));
    CHECK_FALSE(realtime_keeps_turn(match.state));

    match.state.settings.logic_version = 500;
    CHECK_FALSE(realtime_active(match.state));
    CHECK_FALSE(realtime_race(match.state));
    CHECK(realtime_checksum(match.state) == 0);
    start(match, 1);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK_FALSE(realtime_plays(match.state, 2));
}

TEST_CASE("every team in play starts its turn with the holder's, and ends it with the holder's", "[realtime]") {
    TestMatch match = race();
    CHECK_FALSE(realtime_turn(match.state));
    start(match, 1);
    CHECK(realtime_turn(match.state));
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.state.data.frame.turn_team == 1u);

    for (std::uint32_t team = 1; team <= 3; ++team) {
        CHECK(match.team(team).block.has_turn == 1);
        CHECK(match.worm(team, 1).block.has_turn == 1u);
        CHECK(match.state.data.teams.teams[team - 1].active_worm == 1u);
        CHECK(realtime_plays(match.state, team));
    }

    CHECK(playing(match) == 0b110);
    CHECK(match.state.transient.active_teams.count == 3);
    CHECK_FALSE(realtime_plays(match.state, 4));
    CHECK_FALSE(realtime_plays(match.state, 7));

    end(match);
    CHECK(match.manager().turn.team == 0u);
    CHECK(playing(match) == 0);
    CHECK_FALSE(realtime_turn(match.state));

    for (std::uint32_t team = 1; team <= 3; ++team) {
        CHECK(match.team(team).block.has_turn == 0);
        CHECK(match.worm(team, 1).block.has_turn == 0u);
        CHECK(match.state.data.teams.teams[team - 1].active_worm == 0u);
        CHECK_FALSE(realtime_plays(match.state, team));
    }

    CHECK(match.state.transient.active_teams.count == 0);
}

TEST_CASE("the players of the teams the rule has in play", "[realtime]") {
    TestMatch match = teams({1, 1, 1, 1});
    enable_realtime(match.state, RealtimeRule{});
    auto& records = match.state.data.teams.teams;
    records[0].player = 0;
    records[1].player = 2;
    records[2].player = 40;  // past the bits
    records[3].player = 5;
    records[3].eliminated = 1;
    CHECK(realtime_players(match.state) == 0u);
    start(match, 1);
    CHECK(realtime_players(match.state) == 0b101u);
    records[2].player = -1;
    CHECK(realtime_players(match.state) == 0b101u);

    TestMatch plain = teams({1, 1});
    start(plain, 1);
    CHECK(realtime_players(plain.state) == 0u);
}

TEST_CASE("a team out, passive, or without worms or health does not play", "[realtime]") {
    TestMatch match = teams({1, 1, 1, 1, 0});
    enable_realtime(match.state, RealtimeRule{});
    match.state.data.teams.teams[1].eliminated = 1;
    match.state.settings.roster[2].passive = 1;
    match.record(4, 1).health = 0;
    start(match, 1);
    CHECK(playing(match) == 0);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.team(3).block.has_turn == 0);
    CHECK(match.team(4).block.has_turn == 0);
    CHECK(match.team(5).block.has_turn == 0);
}

TEST_CASE("while the worms are being placed the turns stay one team's", "[realtime]") {
    TestMatch match = race();
    match.state.data.teams.worm_awaiting_spawn = 1;
    match.record(1, 1).control_state = WormState::AWAITING_SPAWN;
    match.manager().turn.cursors.placing_worms = 1;
    start(match, 1);
    ManagerTurnBlock& turn = match.manager().turn;
    CHECK(playing(match) == 0);
    CHECK(match.team(2).block.has_turn == 0);

    const std::int32_t before = turn.turn_time_left_ms;
    update(match);
    CHECK(turn.turn_time_left_ms < before);

    match.state.setup.map_width = 640;
    match.state.setup.map_height = 480;
    match.state.setup.has_border = true;
    match.state.data.frame.lowest_spawn_y = 400;
    turn.turn_time_left_ms = 0;
    update(match);
    CHECK(match.worm(1, 1).block.target_y == 399 * wh::math::Fixed::ONE_RAW);

    match.state.setup.weapons[1].starts_retreat = 1;
    tell(match, MessageId::WEAPON_PUT_AWAY, {1, 1, 1});
    CHECK(turn.retreat_active == 1u);

    end(match);
    match.state.data.teams.worm_awaiting_spawn = 0;
    match.record(1, 1).control_state = WormState::IDLE;
    turn.cursors.placing_worms = 0;
    start(match, 1);
    CHECK(playing(match) == 0b110);
    CHECK(match.team(2).block.has_turn == 1);
}

TEST_CASE("a hidden team's worm choice is the same alone or after another team's key", "[realtime]") {
    const std::uint32_t selecting = GENERATE(1u, 2u);
    const std::uint32_t moving = 3u - selecting;
    const bool merged = GENERATE(false, true);
    TestMatch match = teams({2, 2, 1});
    match.state.settings.worm_select = WormSelect::CHOSEN;
    enable_realtime(match.state, HIDDEN_RULE);
    start(match, 1);
    REQUIRE(may_choose_worm(match.state, 1));
    REQUIRE(may_choose_worm(match.state, 2));
    CHECK_FALSE(may_choose_worm(match.state, 3));
    CHECK_FALSE(may_choose_worm(match.state, 0));
    CHECK_FALSE(may_choose_worm(match.state, 7));
    const auto team = static_cast<std::int32_t>(selecting);
    const std::uint32_t first = match.state.data.teams.teams[selecting - 1].active_worm;
    REQUIRE(first >= 1u);
    REQUIRE(first <= 2u);
    const std::uint32_t other = 3u - first;
    const std::uint32_t holder_worm = match.manager().turn.worm;

    if (merged) {
        const auto checksum = realtime_checksum(match.state);
        tell(match, MessageId::KEY_PRESSED, {static_cast<std::int32_t>(moving), 1});
        CHECK_FALSE(may_choose_worm(match.state, moving));
        if (moving != 1) {
            CHECK(realtime_checksum(match.state) != checksum);
        }
    }

    CHECK(may_choose_worm(match.state, selecting));
    tell(match, MessageId::NEXT_WORM, {team});
    CHECK(match.state.data.teams.teams[selecting - 1].active_worm == other);
    CHECK(match.manager().turn.worm == (selecting == 1 ? other : holder_worm));
    tell(match, MessageId::KEY_PRESSED, {team, 2});
    tell(match, MessageId::NEXT_WORM, {team});
    CHECK(match.state.data.teams.teams[selecting - 1].active_worm == other);
}

TEST_CASE("Select Worm restores only the firing team's worm choice in a race", "[realtime]") {
    TestMatch match = teams({2, 2, 2});
    enable_realtime(match.state, RealtimeRule{});
    TeamRecord& eliminated = match.state.data.teams.teams[2];
    eliminated.eliminated = 1;
    start(match, 1);
    REQUIRE(realtime_plays(match.state, 2));
    REQUIRE_FALSE(realtime_plays(match.state, 3));
    CHECK_FALSE(may_choose_worm(match.state, 1));
    CHECK_FALSE(may_choose_worm(match.state, 2));

    constexpr auto SELECT = std::to_underlying(Weapon::SELECT_WORM);
    tell(match, MessageId::WEAPON_USED, {3, 1, 0, 1, 1, 0, 0, SELECT});
    tell(match, MessageId::KEY_PRESSED, {3, 1});
    tell(match, MessageId::NEXT_WORM, {3});
    CHECK_FALSE(may_choose_worm(match.state, 3));
    CHECK(eliminated.active_worm == 0u);

    tell(match, MessageId::WEAPON_USED, {1, 1, 0, 1, 1, 0, 0, SELECT});
    CHECK(may_choose_worm(match.state, 1));
    CHECK_FALSE(may_choose_worm(match.state, 2));
    tell(match, MessageId::KEY_PRESSED, {1, 1});

    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, SELECT});
    CHECK_FALSE(may_choose_worm(match.state, 1));
    REQUIRE(may_choose_worm(match.state, 2));

    // A team still marked in play can lose its active worm before it switches.
    TeamRecord& peer = match.state.data.teams.teams[1];
    REQUIRE(peer.active_worm != 0u);
    peer.active_worm = 0;
    tell(match, MessageId::NEXT_WORM, {2});
    CHECK(peer.active_worm == 0u);
    CHECK(match.state.data.random.game_state != GameState::FAULT);
}

TEST_CASE("a team whose worm has gone from the tree stops the match before the others start", "[realtime]") {
    TestMatch match = race();
    match.state.objects.remove(match.worm_id(2, 1));
    start(match, 1);
    CHECK(match.state.data.random.game_state == GameState::FAULT);
    CHECK(playing(match) == 0);
    CHECK(match.team(3).block.has_turn == 0);
}

TEST_CASE("a stopped match starts no other team", "[realtime]") {
    TestMatch match = race();
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) {
        manager.turn.team = 1;
        delivery.context().data.random.game_state = GameState::FAULT;
        start_realtime_turns(manager, delivery);
    });
    CHECK(playing(match) == 0);
    CHECK(match.team(2).block.has_turn == 0);
}

TEST_CASE("without a holder the rule starts nothing", "[realtime]") {
    TestMatch match = race();
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { start_realtime_turns(manager, delivery); });
    CHECK(playing(match) == 0);
}

TEST_CASE("each team takes its own keys in the same frame", "[realtime]") {
    TestMatch match = race();
    start(match, 1);
    tell(match, MessageId::WALK_LEFT, {2});
    tell(match, MessageId::WALK_RIGHT, {3});
    tell(match, MessageId::WALK_RIGHT, {1});
    CHECK(match.worm(2, 1).block.left_held == 1u);
    CHECK(match.worm(2, 1).block.right_held == 0u);
    CHECK(match.worm(3, 1).block.right_held == 1u);
    CHECK(match.worm(1, 1).block.right_held == 1u);
    CHECK(match.worm(1, 1).block.left_held == 0u);

    // Without the rule a key of a team that waits reaches no worm.
    TestMatch plain = teams({1, 1});
    start(plain, 1);
    tell(plain, MessageId::WALK_LEFT, {2});
    CHECK(plain.worm(2, 1).block.left_held == 0u);
}

TEST_CASE("the race runs no clock and its turn has no time to run out", "[realtime]") {
    TestMatch match = race();
    start(match, 1);
    ManagerTurnBlock& turn = match.manager().turn;
    turn.round_time_left_ms = 60000;
    match.state.data.frame.physics_countdown = 5;
    const std::int32_t time_left = turn.turn_time_left_ms;
    update(match);
    CHECK(turn.turn_time_left_ms == time_left);
    CHECK(turn.round_time_left_ms == 60000u);
    CHECK(match.state.data.frame.turn_time_ms == 0u);

    // A turn of no time left runs on.
    turn.turn_time_left_ms = 0;
    update(match);
    CHECK(turn.team == 1u);
    CHECK(turn.retreat_active == 0u);
    CHECK(playing(match) == 0b110);
}

TEST_CASE("the race's turn goes on while the holder's worm is out of control or hurt", "[realtime]") {
    TestMatch match = race();
    start(match, 1);
    match.state.data.frame.physics_countdown = 5;
    match.record(1, 1).control_state = WormState::FLYING;
    match.record(1, 1).pending_damage = 10;
    update(match);
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.manager().turn.turn_end_phase == 0u);
    CHECK(playing(match) == 0b110);

    // Settled, the hurt worm's damage waits: the turn does not pause for it.
    match.state.data.frame.physics_countdown = 0;
    match.manager().frame.team_count = 3;
    update(match);
    CHECK(match.manager().turn.worm_turn_ended == 0u);
    CHECK(match.manager().turn.team == 1u);
}

TEST_CASE("the race's turn ignores the end-turn key and a used weapon starts no retreat", "[realtime]") {
    TestMatch match = race();
    start(match, 1);
    ManagerTurnBlock& turn = match.manager().turn;
    tell(match, MessageId::END_TURN, {2});
    tell(match, MessageId::END_TURN, {1});
    CHECK(turn.team == 1u);

    // Message 73 from the holder and from another team, a weapon that ends
    // the turn; then 74, one that starts the retreat.
    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.ends_turn = 1;
    weapon.starts_retreat = 1;
    tell(match, MessageId::WEAPON_USED, {1, 1, 0, 1, 1, 0, 0, 1});
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(turn.worm_turn_ended == 0u);
    CHECK(turn.fired == 0u);
    CHECK(turn.shot_ended_turn == 0u);
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(turn.retreat_active == 0u);
    CHECK(match.team(2).block.has_turn == 1);
}

TEST_CASE("the checksum adds the rule and the teams it started, and the reload keeps the rule", "[realtime]") {
    TestMatch match = race();
    const std::uint32_t before = realtime_checksum(match.state);
    const std::uint32_t whole = match_checksum(match.state);
    start(match, 1);
    CHECK(realtime_checksum(match.state) != before);
    CHECK(match_checksum(match.state) != whole);

    const StateImage snapshot = write_state(match.state);
    const RealtimeState kept = match.state.realtime.value();
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    REQUIRE(match.state.realtime.has_value());
    CHECK(match.state.realtime.value() == kept);
}

TEST_CASE("a match without the rule's state is not realtime even at the WORMHEAD logic version", "[realtime]") {
    TestMatch match = teams({1, 1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    CHECK_FALSE(realtime_active(match.state));
    as_manager(match, [](Manager&, MatchDelivery& delivery) { end_realtime_turns(delivery); });
    CHECK_FALSE(match.state.realtime.has_value());
}

TEST_CASE("each team's generator is seeded apart from the match's and the others'", "[realtime]") {
    TestMatch match = teams({1, 1});
    match.state.data.random.match_random = 0x12345678;
    enable_realtime(match.state, RealtimeRule{});
    const RealtimeState& state = match.state.realtime.value();
    const std::set<std::uint32_t> seeds(state.team_random.begin(), state.team_random.end());
    CHECK(seeds.size() == REALTIME_TEAM_SLOTS);
    CHECK_FALSE(seeds.contains(0x12345678));

    TestMatch again = teams({1, 1});
    again.state.data.random.match_random = 0x12345678;
    enable_realtime(again.state, RealtimeRule{});
    CHECK(again.state.realtime.value() == state);
}

TEST_CASE("under the rule a team draws from its own generator, with the frame mixed in", "[realtime]") {
    TestMatch match = race();
    match.state.data.frame.frame = 7;
    const std::uint32_t seed = match.state.realtime.value().team_random[1];
    wh::math::MatchRandom expected(seed);
    const std::uint32_t value = expected.next(7);
    CHECK(draw_team_random(match.state, 2) == value);
    CHECK(match.state.realtime.value().team_random[1] == value);
    CHECK(match.state.data.random.match_random == 0u);

    // No team, or one past the six, draws from the match's generator.
    wh::math::MatchRandom shared(0);
    const std::uint32_t first = shared.next(7);
    CHECK(draw_team_random(match.state, 0) == first);
    CHECK(draw_team_random(match.state, 7) == shared.next(7));

    // Without the rule every team does.
    TestMatch plain = teams({1, 1});
    plain.state.data.frame.frame = 7;
    CHECK(draw_team_random(plain.state, 2) == first);
}

TEST_CASE("under the rule a worm fidgets the same whatever another team's worm draws", "[realtime]") {
    const auto alone = fidget(true, false);
    const auto after = fidget(true, true);
    CHECK(alone == after);
    // The match's own generator was left alone.
    CHECK(std::get<2>(alone) == 0u);

    // Without the rule the other worm's draws shift this one's.
    const auto plain_alone = fidget(false, false);
    const auto plain_after = fidget(false, true);
    CHECK(std::get<2>(plain_alone) != std::get<2>(plain_after));
    CHECK(std::get<0>(plain_alone) != std::get<0>(plain_after));
}

TEST_CASE("the checksum follows each team's generator", "[realtime]") {
    TestMatch match = race();
    const std::uint32_t before = realtime_checksum(match.state);
    static_cast<void>(draw_team_random(match.state, 3));
    CHECK(realtime_checksum(match.state) != before);
}

TEST_CASE("a finish holds its left and top sides, not its right and bottom", "[realtime]") {
    constexpr FinishZone ZONE{.left = 10, .top = 20, .right = 30, .bottom = 40};
    CHECK(contains(ZONE, 10, 20));
    CHECK(contains(ZONE, 29, 39));
    CHECK_FALSE(contains(ZONE, 9, 20));
    CHECK_FALSE(contains(ZONE, 10, 19));
    CHECK_FALSE(contains(ZONE, 30, 20));
    CHECK_FALSE(contains(ZONE, 10, 40));
}

namespace {

// Three teams racing to a finish around x 300..400 (team 3's worm stands at
// 330, 500 and teams 1 and 2 left of it), in team 1's turn on frame 41.
TestMatch to_finish() {
    TestMatch match = teams({1, 1, 1});
    enable_realtime(match.state,
                    RealtimeRule{.mode = RealtimeMode::RACE,
                                 .finish = FinishZone{.left = 300, .top = 400, .right = 400, .bottom = 600}});
    start(match, 1);
    match.state.data.frame.frame = 41;
    return match;
}

void place(TestMatch& match, std::uint32_t team, std::int32_t x) {
    match.worm(team, 1).entity.block.x = wh::math::Fixed::from_int(x);
}

}  // namespace

TEST_CASE("the first team whose worm reaches the finish wins and the others are out", "[realtime]") {
    TestMatch match = to_finish();
    finish_race(match.state);
    const RealtimeState& state = match.state.realtime.value();
    CHECK(state.finished[2] == 42u);
    CHECK(state.finished[0] == 0u);
    CHECK(state.winner == 3u);
    CHECK(match.state.data.teams.teams[0].eliminated == 1);
    CHECK(match.state.data.teams.teams[1].eliminated == 1);
    CHECK(match.state.data.teams.teams[2].eliminated == 0);

    // A team that gets there later is noted with its frame; the winner stays.
    place(match, 1, 350);
    match.state.data.frame.frame = 60;
    finish_race(match.state);
    CHECK(state.finished[0] == 61u);
    CHECK(state.finished[2] == 42u);
    CHECK(state.winner == 3u);
}

TEST_CASE("teams that reach the finish on one frame are taken in team order", "[realtime]") {
    TestMatch match = to_finish();
    place(match, 2, 399);
    finish_race(match.state);
    CHECK(match.state.realtime.value().finished[1] == 42u);
    CHECK(match.state.realtime.value().finished[2] == 42u);
    CHECK(match.state.realtime.value().winner == 2u);
    CHECK(match.state.data.teams.teams[2].eliminated == 1);
}

TEST_CASE("a dead, drowning or healthless worm does not finish", "[realtime]") {
    for (const auto& [state, health] :
         {std::pair{WormState::DEAD, 100}, std::pair{WormState::DROWNING, 100}, std::pair{WormState::IDLE, 0}}) {
        TestMatch match = to_finish();
        match.record(3, 1).control_state = state;
        match.record(3, 1).health = health;
        finish_race(match.state);
        CHECK(match.state.realtime.value().finished[2] == 0u);
        CHECK(match.state.realtime.value().winner == 0u);
        CHECK(match.state.data.teams.teams[0].eliminated == 0);
    }

    // A worm whose keys name no team or slot of the records does not either.
    TestMatch match = to_finish();
    match.worm(3, 1).block.slot = 9;
    finish_race(match.state);
    CHECK(match.state.realtime.value().winner == 0u);
    match.worm(3, 1).block.slot = 1;
    match.worm(3, 1).block.team = 7;
    finish_race(match.state);
    CHECK(match.state.realtime.value().winner == 0u);
    match.worm(3, 1).block.team = 3;
    match.worm(3, 1).block.slot = 0;
    finish_race(match.state);
    CHECK(match.state.realtime.value().winner == 0u);
    match.worm(3, 1).block.team = 0;
    finish_race(match.state);
    CHECK(match.state.realtime.value().winner == 0u);
}

TEST_CASE("without a finish, the race mode or the rule nobody finishes", "[realtime]") {
    TestMatch open = race();
    open.worm(3, 1).entity.block.x = wh::math::Fixed::from_int(350);
    finish_race(open.state);
    CHECK(open.state.realtime.value().winner == 0u);

    TestMatch plain = teams({1, 1, 1});
    finish_race(plain.state);
    CHECK_FALSE(plain.state.realtime.has_value());

    // A worm removed from the tree, and a slot whose object has left, are
    // passed over.
    TestMatch gone = to_finish();
    gone.state.objects.remove(gone.worm_id(3, 1));
    REQUIRE(gone.state.world.entities.empty_slot(gone.worm_id(2, 1)));
    finish_race(gone.state);
    CHECK(gone.state.realtime.value().winner == 0u);
}

TEST_CASE("the manager's update notes the finish, and WA's round's end follows", "[realtime]") {
    TestMatch match = to_finish();
    const std::uint32_t before = realtime_checksum(match.state);
    match.state.data.frame.physics_countdown = 0;
    update(match);
    CHECK(match.state.realtime.value().winner == 3u);
    CHECK(realtime_checksum(match.state) != before);
    // One alliance stands: the turn ended for the round's end.
    CHECK(match.manager().turn.team == 0u);
    CHECK(playing(match) == 0);
    CHECK(standing_alliances(match.state) == 1);
}

TEST_CASE("reaching the race finish ends the round even when the scheme would play on", "[realtime]") {
    TestMatch match = to_finish();
    match.state.settings.win_condition = WinCondition::PLAYERS_SURVIVE;
    match.state.data.frame.physics_countdown = 0;
    REQUIRE_FALSE(round_over(match.manager(), match.state));
    update(match);
    CHECK(match.state.realtime.value().winner == 3u);
    CHECK(match.manager().turn.team == 0u);
    CHECK(round_over(match.manager(), match.state));
}

TEST_CASE("the rule's options compare", "[realtime]") {
    CHECK(RealtimeRule{} == RealtimeRule{.mode = RealtimeMode::RACE, .finish = {}});
    CHECK_FALSE(RealtimeRule{} == RealtimeRule{.mode = RealtimeMode::RACE, .finish = FinishZone{}});
    const FinishZone zone{.left = 1, .top = 2, .right = 3, .bottom = 4};
    CHECK(zone == FinishZone{.left = 1, .top = 2, .right = 3, .bottom = 4});
    CHECK_FALSE(zone == FinishZone{.left = 0, .top = 2, .right = 3, .bottom = 4});
    CHECK_FALSE(zone == FinishZone{.left = 1, .top = 0, .right = 3, .bottom = 4});
    CHECK_FALSE(zone == FinishZone{.left = 1, .top = 2, .right = 0, .bottom = 4});
    CHECK_FALSE(zone == FinishZone{.left = 1, .top = 2, .right = 3, .bottom = 0});
    CHECK(RealtimeState{} == RealtimeState{});
    CHECK_FALSE(RealtimeState{.rule = {}, .playing = 1, .team_random = {}, .finished = {}, .winner = 0, .claims = {}} ==
                RealtimeState{});
}

TEST_CASE("a hidden move runs in a team's turn of the hidden move mode, not while worms are placed", "[realtime]") {
    TestMatch match = hidden();
    CHECK(realtime_hidden(match.state));
    CHECK_FALSE(realtime_race(match.state));
    CHECK_FALSE(hidden_move(match.state));
    CHECK_FALSE(realtime_keeps_turn(match.state));
    start(match, 1);
    CHECK(hidden_move(match.state));
    CHECK(realtime_keeps_turn(match.state));
    CHECK(playing(match) == 0b110);

    // The race is no hidden move.
    TestMatch racing = race();
    start(racing, 1);
    CHECK_FALSE(realtime_hidden(racing.state));
    CHECK_FALSE(hidden_move(racing.state));

    // Placing worms keeps WA's turn: the end-turn key ends it.
    TestMatch placing = hidden();
    placing.manager().turn.cursors.placing_worms = 1;
    start(placing, 1);
    CHECK_FALSE(hidden_move(placing.state));
    CHECK_FALSE(realtime_keeps_turn(placing.state));
    tell(placing, MessageId::END_TURN, {1});
    CHECK(placing.manager().turn.team == 0u);
}

TEST_CASE("the hidden move's clock runs whatever any team does, and its end ends every team's turn", "[realtime]") {
    TestMatch match = hidden();
    match.state.settings.timer_waits_for_worm = true;
    // No ready time: no team waits, and none holds the clock.
    match.state.settings.ready_seconds = 5;
    start(match, 1);
    ManagerTurnBlock& turn = match.manager().turn;
    CHECK(turn.timer_frozen == 0u);
    CHECK(match.team(1).block.ready_countdown_ms == 0);
    CHECK(match.team(2).block.ready_countdown_ms == 0);
    match.state.data.frame.physics_countdown = 5;
    match.record(1, 1).turn_running = 1;
    const std::int32_t time_left = turn.turn_time_left_ms;
    update(match);
    CHECK(turn.turn_time_left_ms == time_left - FRAME_MS);
    CHECK(match.state.data.frame.turn_time_ms == static_cast<std::uint32_t>(FRAME_MS));

    // Nor would a team's wait: the last frame's time ends every team's move.
    turn.timer_frozen = 1;
    turn.turn_time_left_ms = FRAME_MS;
    update(match);
    CHECK(turn.team == 0u);
    CHECK(turn.turn_end_phase == 1u);
    CHECK(playing(match) == 0);
    CHECK(match.team(2).block.has_turn == 0);

    // WA's turn waits for its team to be ready.
    TestMatch plain = teams({1, 1});
    plain.state.settings.ready_seconds = 5;
    start(plain, 1);
    CHECK(plain.manager().turn.timer_frozen == 1u);
    CHECK(plain.team(1).block.ready_countdown_ms == 5000);
}

TEST_CASE("a hidden move goes on through all that ends a turn of WA's but its time", "[realtime]") {
    TestMatch match = hidden();
    start(match, 1);
    ManagerTurnBlock& turn = match.manager().turn;
    match.state.data.frame.physics_countdown = 5;
    match.record(1, 1).control_state = WormState::FLYING;
    match.record(1, 1).pending_damage = 10;
    update(match);
    CHECK(turn.team == 1u);
    tell(match, MessageId::END_TURN, {1});
    CHECK(turn.team == 1u);

    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.ends_turn = 1;
    weapon.starts_retreat = 1;
    tell(match, MessageId::WEAPON_USED, {1, 1, 0, 1, 1, 0, 0, 1});
    tell(match, MessageId::WEAPON_PUT_AWAY, {1, 1, 1});
    CHECK(turn.worm_turn_ended == 0u);
    CHECK(turn.retreat_active == 0u);

    // Neither the holder's dead worm nor its team's surrender ends it.
    match.record(1, 1).control_state = WormState::DEAD;
    update(match);
    CHECK(turn.team == 1u);
    tell(match, MessageId::SURRENDER, {1});
    CHECK(turn.team == 1u);
    CHECK(turn.turn_end_phase == 0u);
    CHECK(playing(match) == 0b110);
}

TEST_CASE("a hidden move refuses any team's fire key but for the moving tools", "[realtime]") {
    TestMatch match = hidden();
    start(match, 1);

    for (const Weapon weapon :
         {Weapon::BAZOOKA, Weapon::GIRDER, Weapon::LOWGRAVITY, Weapon::FASTWALK, Weapon::SKIP_GO, Weapon::SURRENDER}) {
        CAPTURE(weapon);
        hold(match, 2, weapon);
        CHECK(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    }

    for (const Weapon weapon :
         {Weapon::NINJA_ROPE, Weapon::BUNGEE, Weapon::PARACHUTE, Weapon::TELEPORT, Weapon::JET_PACK}) {
        CAPTURE(weapon);
        hold(match, 2, weapon);
        CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    }

    // The holder's own worm too.
    hold(match, 1, Weapon::BAZOOKA);
    CHECK(hidden_move_refuses(match.state, key(MessageId::FIRE, 1)));

    // Not where the fire key would not use the weapon; the jump key only
    // from a flung worm under the super-weapon rope rolls.
    hold(match, 2, Weapon::BAZOOKA);
    Worm& worm = match.worm(2, 1);
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::JUMP, 2)));
    worm.entity.block.state = std::to_underlying(WormState::KNOCKED);
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::JUMP, 2)));
    match.state.settings.super_weapons = SuperWeapons::ON;
    CHECK(hidden_move_refuses(match.state, key(MessageId::JUMP, 2)));

    // Nothing with the weapon put away or none in hand.
    hold(match, 2, Weapon::BAZOOKA);
    worm.block.active = 0;
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    hold(match, 2, Weapon::NONE);
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));

    // Nor another key, a key with no team, a team past the six, or a team
    // without its worm, its turn, or done.
    hold(match, 2, Weapon::BAZOOKA);
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::WALK_LEFT, 2)));
    CHECK_FALSE(hidden_move_refuses(match.state, Command{.id = MessageId::FIRE}));
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 7)));
    match.team(2).block.worm = 5;
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    match.team(2).block.worm = 1;
    match.team(2).block.worm_done = 1;
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    match.team(2).block.worm_done = 0;
    match.team(2).block.has_turn = 0;
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    match.team(2).block.has_turn = 1;
    CHECK(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));

    // Nor while the instant replay plays, nor in a race.
    match.state.transient.sync.replaying = 1;
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    TestMatch racing = race();
    start(racing, 1);
    hold(racing, 2, Weapon::BAZOOKA);
    CHECK_FALSE(hidden_move_refuses(racing.state, key(MessageId::FIRE, 2)));
}

TEST_CASE("a key the hidden move refuses is kept but not delivered, and its team's worm beeps", "[realtime]") {
    TestMatch match = hidden();
    start(match, 1);
    hold(match, 2, Weapon::BAZOOKA);
    Watcher watcher(match.root);
    step(match.state, std::vector<Command>{key(MessageId::FIRE, 2), {.id = MessageId::FRAME}}, {}, &watcher);
    // A played recording comes to the same refusal.
    CHECK(std::ranges::find(watcher.kept, MessageId::FIRE) != watcher.kept.end());
    CHECK(std::ranges::find(watcher.heard, MessageId::FIRE) == watcher.heard.end());
    CHECK(std::ranges::find(watcher.kept, MessageId::FRAME) != watcher.kept.end());
    REQUIRE_FALSE(watcher.sounds.empty());
    CHECK(watcher.sounds.front() == wh::ids::Sound{wh::ids::EffectSample::WARNING_BEEP});

    // The rope's fire key goes to the manager.
    hold(match, 2, Weapon::NINJA_ROPE);
    Watcher roped;
    step(match.state, std::vector<Command>{key(MessageId::FIRE, 2), {.id = MessageId::FRAME}}, {}, &roped);
    CHECK(std::ranges::find(roped.kept, MessageId::FIRE) != roped.kept.end());
}

TEST_CASE("in a hidden move two teams' entities pass through each other, and worms and crates", "[realtime]") {
    TestWorld world({2, 1});
    enable_realtime(world.state, HIDDEN_RULE);
    world.manager().turn.team = 1;
    const std::uint32_t crates = layer_bit(Layer::CRATES) | layer_bit(Layer::UNKNOWN_12);
    world.place_worm(1, 1, 10, 10, layer_bit(Layer::STANDING_WORMS) | layer_bit(Layer::GRAVESTONES) | crates);
    world.place_worm(1, 2, 20, 10);
    world.place_worm(2, 1, 30, 10);
    const ObjectId crate =
        world.add_stone(40, 10, layer_bit(Layer::STANDING_WORMS) | layer_bit(Layer::GRAVESTONES), Layer::CRATES);
    world.add_stone(50, 10, layer_bit(Layer::LANDSCAPE), Layer::UNKNOWN_12);
    const ObjectId stone = world.add_stone(60, 10, layer_bit(Layer::STANDING_WORMS));
    const ObjectId self = world.worm_id(1, 1);
    CHECK(find_collision_at(world.state, self, px(30), px(10)) == NO_OBJECT);
    CHECK(find_collision_at(world.state, self, px(40), px(10)) == NO_OBJECT);
    CHECK(find_collision_at(world.state, self, px(50), px(10)) == NO_OBJECT);
    // Its own team's worms, and nobody's entities, it still runs into.
    CHECK(find_collision_at(world.state, self, px(20), px(10)) == world.worm_id(1, 2));
    CHECK(find_collision_at(world.state, self, px(60), px(10)) == stone);
    // A crate passes through worms, not through the rest; nobody's entity
    // runs into a team's worm.
    CHECK(find_collision_at(world.state, crate, px(10), px(10)) == NO_OBJECT);
    CHECK(find_collision_at(world.state, crate, px(60), px(10)) == stone);
    CHECK(find_collision_at(world.state, stone, px(30), px(10)) == world.worm_id(2, 1));

    // Out of the hidden move WA's collisions hold.
    world.manager().turn.team = 0;
    CHECK(find_collision_at(world.state, self, px(30), px(10)) == world.worm_id(2, 1));
    CHECK(find_collision_at(world.state, self, px(40), px(10)) == crate);
}

TEST_CASE("a team's first touch of a crate in a hidden move is claimed with its frame", "[realtime]") {
    TestMatch match = hidden();
    start(match, 1);
    const ObjectId crate{.value = 40};
    const ObjectId other{.value = 41};
    std::uint32_t checksum = realtime_checksum(match.state);
    match.state.data.frame.frame = 30;
    claim_crate(match.state, crate, 2);
    CHECK(realtime_checksum(match.state) != checksum);
    checksum = realtime_checksum(match.state);
    match.state.data.frame.frame = 31;
    claim_crate(match.state, crate, 2);
    CHECK(realtime_checksum(match.state) == checksum);
    claim_crate(match.state, crate, 3);
    claim_crate(match.state, other, 2);
    const std::vector<CrateClaim> claimed{{.crate = crate, .team = 2, .frame = 30},
                                          {.crate = crate, .team = 3, .frame = 31},
                                          {.crate = other, .team = 2, .frame = 31}};
    CHECK(match.state.realtime.value().claims == claimed);

    RealtimeState changed = match.state.realtime.value();
    CHECK(changed == match.state.realtime.value());
    changed.claims.back().frame = 32;
    CHECK_FALSE(changed == match.state.realtime.value());

    // The turn's end takes them, crates or not.
    end(match);
    CHECK(match.state.realtime.value().claims.empty());
}

TEST_CASE("a hidden move draws its order of ties from the match's generator as it starts", "[realtime]") {
    TestMatch match = hidden();
    TestMatch racing = race();
    start(match, 1);
    start(racing, 1);
    CHECK(racing.state.realtime.value().tie_first == 0);

    // The race's start draws the same, but for the order's draw.
    MatchState drawn = racing.state;
    const std::uint32_t draw = draw_match_random(drawn);
    CHECK(match.state.data.random.match_random == drawn.data.random.match_random);
    CHECK(match.state.realtime.value().tie_first == 1 + (draw % 3));
    const std::uint32_t checksum = realtime_checksum(match.state);
    match.state.realtime.value().tie_first = static_cast<std::uint8_t>(1 + (draw + 1) % 3);
    CHECK(realtime_checksum(match.state) != checksum);

    // Placing worms draws none.
    TestMatch placing = hidden();
    placing.manager().turn.cursors.placing_worms = 1;
    start(placing, 1);
    CHECK(placing.state.realtime.value().tie_first == 0);
}

TEST_CASE("a hidden move marks where each playing team's worm arrived, and when", "[realtime]") {
    TestMatch match = teams({1, 1, 1, 1});
    enable_realtime(match.state, HIDDEN_RULE);
    match.state.data.teams.teams[3].eliminated = 1;
    start(match, 1);
    // Team 4 has no turn, though its record names a worm; team 3's worm is
    // out of play.
    match.state.data.teams.teams[3].active_worm = 1;
    match.state.data.teams.teams[2].active_worm = 0;
    match.state.data.frame.frame = 10;
    const std::uint32_t checksum = realtime_checksum(match.state);
    update(match);
    const auto& marks = match.state.realtime.value().marks;
    CHECK(marks[0] == MoveMark{.worm = 1, .x = 130, .y = 500, .frame = 10});
    CHECK(marks[1] == MoveMark{.worm = 1, .x = 230, .y = 500, .frame = 10});
    CHECK_FALSE(marks[2]);
    CHECK_FALSE(marks[3]);
    CHECK(realtime_checksum(match.state) != checksum);

    // A worm somewhere new is marked with the frame; one where it was keeps
    // its mark.
    match.state.data.frame.frame = 11;
    match.worm(2, 1).entity.block.y = px(490);
    update(match);
    CHECK(marks[0] == MoveMark{.worm = 1, .x = 130, .y = 500, .frame = 10});
    CHECK(marks[1] == MoveMark{.worm = 1, .x = 230, .y = 490, .frame = 11});

    // The turn's end forgets them.
    end(match);
    CHECK(std::ranges::none_of(marks, [](const std::optional<MoveMark>& mark) { return mark.has_value(); }));
}

namespace {

// Teams' worms as squares 3 pixels wide under the hidden move mode, team k's
// at pixel (x, 20) as the k-th of `worms` gives, marked as arriving there on
// the frame it gives.
TestWorld apart(std::initializer_list<std::pair<std::int32_t, std::uint32_t>> worms) {
    TestWorld world({1, 1, 1});
    enable_realtime(world.state, HIDDEN_RULE);
    std::uint32_t team = 1;

    for (const auto& [x, frame] : worms) {
        world.place_worm(team, 1, x, 20).shape = wh::sim::testing::SQUARE_SHAPE;
        world.state.realtime.value().marks.at(team - 1) = MoveMark{.worm = 1, .x = x, .y = 20, .frame = frame};
        ++team;
    }

    return world;
}

std::pair<std::int32_t, std::int32_t> pixel(TestWorld& world, std::uint32_t team) {
    const EntityBlock& entity = world.entity(world.worm_id(team, 1));
    return {entity.x.whole(), entity.y.whole()};
}

}  // namespace

TEST_CASE("once a hidden move's turns are over a worm on another moves off it, the later to arrive", "[realtime]") {
    TestWorld world = apart({{20, 10U}, {21, 12U}});
    world.state.realtime.value().tie_first = 2;
    const std::uint32_t checksum = realtime_checksum(world.state);
    move_worms_apart(world.state);
    CHECK(pixel(world, 1) == std::pair{20, 20});
    CHECK(pixel(world, 2) == std::pair{23, 20});
    // The marks and the order are gone.
    const RealtimeState& state = world.state.realtime.value();
    CHECK(std::ranges::none_of(state.marks, [](const std::optional<MoveMark>& mark) { return mark.has_value(); }));
    CHECK(state.tie_first == 0);
    CHECK(realtime_checksum(world.state) != checksum);

    // On one frame the later in the order of ties moves: team 1, after 2.
    TestWorld tied = apart({{20, 10U}, {21, 10U}});
    tied.state.realtime.value().tie_first = 2;
    move_worms_apart(tied.state);
    CHECK(pixel(tied, 1) == std::pair{18, 20});
    CHECK(pixel(tied, 2) == std::pair{21, 20});
}

TEST_CASE("a worm with no place within 16 pixels stays, and one out of the match or on none never moves",
          "[realtime]") {
    // Land all round: no place it fits.
    TestWorld walled = apart({{20, 10U}, {21, 12U}});
    walled.solid(0, 0, 64, 64);
    move_worms_apart(walled.state);
    CHECK(pixel(walled, 2) == std::pair{21, 20});

    // Team 1's worm is out of the match: team 2's moves off it all the same.
    // Team 3's is on none, and team 4's mark names no worm. A hole in the
    // world's list is passed over.
    TestWorld world = apart({{20, 12U}, {21, 10U}, {40, 14U}});
    world.record(1, 1).health = 0;
    world.state.realtime.value().marks.at(3) = MoveMark{.worm = 1, .x = 21, .y = 20, .frame = 20};
    world.state.world.entities.empty_slot(world.landscape);
    move_worms_apart(world.state);
    CHECK(pixel(world, 1) == std::pair{20, 20});
    CHECK(pixel(world, 2) == std::pair{23, 20});
    CHECK(pixel(world, 3) == std::pair{40, 20});
}

TEST_CASE("a hidden move's time running out moves apart the worms its turns left on each other", "[realtime]") {
    TestWorld world({1, 1});
    world.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    world.state.settings.fixed_wind = true;
    world.state.settings.turn_seconds = 45;
    enable_realtime(world.state, HIDDEN_RULE);
    start(world, 1);
    world.place_worm(1, 1, 20, 20).shape = wh::sim::testing::SQUARE_SHAPE;
    world.place_worm(2, 1, 21, 20).shape = wh::sim::testing::SQUARE_SHAPE;
    world.state.data.frame.frame = 10;
    update(world);
    world.state.data.frame.frame = 11;
    world.entity(world.worm_id(2, 1)).x = px(22);
    world.manager().turn.turn_time_left_ms = FRAME_MS;
    update(world);
    CHECK(world.manager().turn.team == 0u);
    CHECK(pixel(world, 1) == std::pair{20, 20});
    CHECK(pixel(world, 2) == std::pair{23, 20});
}

namespace {

constexpr RealtimeRule KIND_A_RULE{.mode = RealtimeMode::MOVE_AIM_FIRE, .finish = {}};

// Three teams under the move, aim and fire mode.
TestMatch kind_a() {
    TestMatch match = teams({1, 1, 1});
    enable_realtime(match.state, KIND_A_RULE);
    return match;
}

RealtimeState& realtime(TestMatch& match) { return match.state.realtime.value(); }

// The fire and release keys the manager hears, and the team's worm that
// hears them after it.
class HeardKeys final : public MatchObserver {
public:
    explicit HeardKeys(ObjectId root) : root_(root) {}

    void delivered(ObjectId target, const Message& message) noexcept override {
        if (message.id != MessageId::FIRE && message.id != MessageId::FIRE_RELEASED) {
            return;
        }

        (target == root_ ? keys : worms).emplace_back(message.id, target == root_ ? message.payload.front() : 0);
        targets.push_back(target);
    }

    std::vector<std::pair<MessageId, std::int32_t>> keys;
    std::vector<std::pair<MessageId, std::int32_t>> worms;
    std::vector<ObjectId> targets;

private:
    ObjectId root_;
};

// The manager's update, its messages watched.
void update(TestMatch& match, MatchObserver& observer) {
    MatchStage stage(match.state.objects, match.state, &observer);
    stage.call(match.root, [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            update_turn(object, delivery);
        }
    });
}

// A step of `commands` and a frame; which of them the manager heard. Every
// one is kept.
std::vector<MessageId> step_with(TestMatch& match, std::vector<Command> commands) {
    Watcher watcher(match.root);
    commands.push_back({.id = MessageId::FRAME});
    step(match.state, commands, {}, &watcher);
    CHECK(watcher.kept.size() == commands.size());
    std::erase_if(watcher.heard, [&](MessageId id) {
        return id == MessageId::FRAME ||
               std::ranges::none_of(commands, [id](const Command& command) { return command.id == id; });
    });
    return watcher.heard;
}

}  // namespace

TEST_CASE("the move, aim and fire mode's turn is hidden in its move and its aim, open in its look and fire",
          "[realtime]") {
    TestMatch match = kind_a();
    CHECK(realtime_hidden(match.state));
    CHECK_FALSE(hidden_turn(match.state));
    CHECK_FALSE(move_phase(match.state));
    start(match, 1);
    CHECK(playing(match) == 0b110);

    for (const HiddenPhase phase : {HiddenPhase::MOVE, HiddenPhase::LOOK, HiddenPhase::AIM, HiddenPhase::FIRE}) {
        CAPTURE(phase);
        realtime(match).phase = phase;
        CHECK(hidden_turn(match.state));
        CHECK(realtime_keeps_turn(match.state));
        CHECK(hidden_move(match.state) == (phase == HiddenPhase::MOVE || phase == HiddenPhase::AIM));
        CHECK(move_phase(match.state) == (phase == HiddenPhase::MOVE));
    }

    // Placing worms has no phases.
    TestMatch placing = kind_a();
    placing.manager().turn.cursors.placing_worms = 1;
    start(placing, 1);
    CHECK_FALSE(hidden_turn(placing.state));
}

TEST_CASE("the move's time running out starts the look, and the look's frames run out into the aim", "[realtime]") {
    TestMatch match = kind_a();
    start(match, 1);
    ManagerTurnBlock& turn = match.manager().turn;
    RealtimeState& state = realtime(match);
    state.tie_first = 2;
    turn.turn_time_left_ms = FRAME_MS;
    update(match);
    CHECK(state.phase == HiddenPhase::LOOK);
    CHECK(state.phase_frames == 0u);
    CHECK(turn.team == 1u);
    CHECK(turn.turn_end_phase == 0u);
    CHECK(playing(match) == 0b110);
    // The worms moved apart: the marks and the order are gone.
    CHECK(state.tie_first == 0);
    CHECK(std::ranges::none_of(state.marks, [](const std::optional<MoveMark>& mark) { return mark.has_value(); }));

    // The look runs no clock, the round's neither, and marks no moves.
    turn.round_time_left_ms = 60000;
    match.worm(2, 1).entity.block.y = px(490);

    for (std::uint32_t frame = 1; frame < LOOK_FRAMES; ++frame) {
        update(match);
    }

    CHECK(state.phase == HiddenPhase::LOOK);
    CHECK(state.phase_frames == LOOK_FRAMES - 1);
    CHECK(turn.turn_time_left_ms == 0);
    CHECK(turn.round_time_left_ms == 60000u);
    CHECK_FALSE(state.marks[1]);

    // Its last frame starts the aim, with the turn's time again.
    turn.timer_warning_played = 1;
    update(match);
    CHECK(state.phase == HiddenPhase::AIM);
    CHECK(state.phase_frames == 0u);
    CHECK(turn.turn_time_left_ms == 45000);
    CHECK(turn.smoothed_turn_time_ms == 45000u);
    CHECK(turn.timer_warning_played == 0u);

    // The aim's clock runs, the round's with it, and it marks no moves.
    update(match);
    CHECK(turn.turn_time_left_ms == 45000 - FRAME_MS);
    CHECK(turn.round_time_left_ms == 60000u - FRAME_MS);
    CHECK_FALSE(state.marks[1]);
}

TEST_CASE("the move's end gives out its crates and moves apart the worms it left on each other", "[realtime]") {
    TestWorld world({1, 1});
    world.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    world.state.settings.fixed_wind = true;
    world.state.settings.turn_seconds = 45;
    enable_realtime(world.state, KIND_A_RULE);
    start(world, 1);
    world.place_worm(1, 1, 20, 20).shape = wh::sim::testing::SQUARE_SHAPE;
    world.place_worm(2, 1, 21, 20).shape = wh::sim::testing::SQUARE_SHAPE;
    world.state.data.frame.frame = 10;
    update(world);
    world.state.data.frame.frame = 11;
    world.entity(world.worm_id(2, 1)).x = px(22);
    world.state.realtime.value().claims.push_back(CrateClaim{.crate = ObjectId{.value = 99}, .team = 2, .frame = 11});
    world.manager().turn.turn_time_left_ms = FRAME_MS;
    update(world);
    CHECK(world.manager().turn.team == 1u);
    CHECK(world.state.realtime.value().phase == HiddenPhase::LOOK);
    CHECK(world.state.realtime.value().claims.empty());
    CHECK(pixel(world, 1) == std::pair{20, 20});
    CHECK(pixel(world, 2) == std::pair{23, 20});
}

TEST_CASE("a hidden move gives a claimed crate to the first standing team's worm, by tie order", "[realtime]") {
    TestWorld world({1, 1, 1, 1, 1});
    world.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    world.state.settings.fixed_wind = true;
    world.state.settings.turn_seconds = 45;
    EventListener listener{};
    listener.keys = {.first = 0, .second = 25};
    static_cast<void>(world.state.objects.add(world.root, listener));
    world.state.data.handles.free_slots[0] = 9;
    world.state.data.handles.free_slots[1] = 10;
    world.state.data.handles.free_slot_count = 2;
    world.state.setup.shapes[5] = wh::sim::testing::solid_shape(1, 1);
    enable_realtime(world.state, KIND_A_RULE);
    start(world, 1);
    world.state.realtime.value().tie_first = 2;
    world.record(4, 1).health = 0;
    world.state.data.teams.teams[4].active_worm = 0;

    const auto spawn = [&](std::int32_t x) {
        CrateContents contents{};
        contents.kind = CrateKind::HEALTH;
        contents.health = 10;
        contents.drop_x = px(x);
        contents.drop_y = px(20);
        ObjectId id = NO_OBJECT;
        world.with_delivery([&](MatchDelivery& delivery) { id = spawn_crate(delivery, contents, CrateEntry::PLACED); });
        return id;
    };
    const ObjectId one = spawn(20);
    const ObjectId two = spawn(30);
    REQUIRE(one != NO_OBJECT);
    REQUIRE(two != NO_OBJECT);
    const ObjectId missing{.value = 999};

    // On `one`: a team with no worm, a dead team, then team 1 and a later
    // team 2; on `two`: one frame's claims, team 1 overtaken by the tie order
    // and team 3 after it. A missing crate has no first standing claim.
    RealtimeState& state = world.state.realtime.value();
    state.claims = {{.crate = missing, .team = 5, .frame = 1}, {.crate = one, .team = 5, .frame = 2},
                    {.crate = one, .team = 4, .frame = 3},     {.crate = one, .team = 1, .frame = 5},
                    {.crate = one, .team = 2, .frame = 6},     {.crate = two, .team = 1, .frame = 10},
                    {.crate = two, .team = 2, .frame = 10},    {.crate = two, .team = 3, .frame = 10}};
    world.call(world.root, [](auto&, MatchDelivery& delivery) { give_claimed_crates(delivery); });
    CHECK(state.claims.empty());
    CHECK(world.state.objects.at(one).removed);
    CHECK(world.state.objects.at(two).removed);
}

TEST_CASE("a shot in move and shoot cannot collect a crate before an earlier worm's claim", "[realtime]") {
    TestWorld world({1, 1});
    world.state.settings.fixed_wind = true;
    EventListener listener{};
    listener.keys = {.first = 0, .second = 25};
    static_cast<void>(world.state.objects.add(world.root, listener));
    world.state.data.handles.free_slots[0] = 9;
    world.state.data.handles.free_slot_count = 1;
    world.state.setup.shapes[5] = wh::sim::testing::solid_shape(1, 1);
    enable_realtime(world.state, RealtimeRule{.mode = RealtimeMode::MOVE_AND_SHOOT, .finish = {}});
    start(world, 1);
    world.place_worm(1, 1, 20, 20);
    CrateContents contents{};
    contents.kind = CrateKind::HEALTH;
    contents.health = 10;
    contents.drop_x = px(20);
    contents.drop_y = px(20);
    ObjectId crate = NO_OBJECT;
    world.with_delivery([&](MatchDelivery& delivery) { crate = spawn_crate(delivery, contents, CrateEntry::PLACED); });
    REQUIRE(crate != NO_OBJECT);
    const auto first_health = world.record(1, 1).health;
    const auto second_health = world.record(2, 1).health;
    world.state.data.frame.frame = 10;
    world.call(world.worm_id(1, 1), [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            object.block.pickup_scan_pending = 1;
            CHECK(collect_crates(object, delivery) == 0);
        }
    });

    world.state.data.frame.frame = 11;
    const ObjectId shot = world.add_stone(20, 20, 0);
    world.call(shot, [&](auto&, MatchDelivery& delivery) {
        CHECK(collect_crate(delivery, world.entity(shot), 2, 1, nullptr) == CrateKind::NONE);
    });
    REQUIRE_FALSE(world.state.objects.at(crate).removed);
    CHECK(world.state.realtime.value().claims ==
          std::vector<CrateClaim>{{.crate = crate, .team = 1, .frame = 10}, {.crate = crate, .team = 2, .frame = 11}});
    CHECK(world.record(1, 1).health == first_health);
    CHECK(world.record(2, 1).health == second_health);
    world.call(world.root, [](auto&, MatchDelivery& delivery) { give_claimed_crates(delivery); });
    CHECK(world.state.objects.at(crate).removed);
    CHECK(world.record(1, 1).health == first_health + 10);
    CHECK(world.record(2, 1).health == second_health);
}

TEST_CASE("a hidden team's push credits the attacking team and worm, not the turn's holder", "[realtime]") {
    TestMatch match = hidden();
    start(match, 1);
    match.state.data.frame.movement_speed = 1;
    match.state.data.frame.frame = 1;
    Worm& victim = match.worm(3, 1);
    match.record(3, 1).health = 10;
    match.call(match.worm_id(2, 1), [&](auto&, MatchDelivery& delivery) {
        send_to(delivery, match.worm_id(3, 1),
                Push{.kind = PushKind::PROD,
                     .x = victim.entity.block.x,
                     .y = victim.entity.block.y,
                     .damage = 10,
                     .team = 2});
    });
    CHECK(match.record(3, 1).health == 0);
    CHECK(match.record(2, 1).damage_to_enemies == 10u);
    CHECK(match.record(2, 1).kills == 1u);
    CHECK(match.record(3, 1).killer_team == 2u);
    CHECK(match.record(3, 1).killer_slot == 1u);
    CHECK(match.record(1, 1).damage_to_enemies == 0u);
    CHECK(match.record(1, 1).kills == 0u);
    CHECK(match.manager().turn.damage_dealt == 10u);
    CHECK(match.manager().turn.kills == 1u);
}

TEST_CASE("attack scopes keep the source through a chain and fall back to the team's active worm", "[realtime]") {
    TestMatch match = hidden();
    start(match, 1);
    CHECK(match.state.transient.attack_team == 0);
    CHECK(match.state.transient.attack_worm == 0);
    Fire fire{};
    fire.block.launch.team = 2;
    const ObjectId fire_id = match.state.objects.add(match.root, fire);
    OilDrum drum{};
    drum.block.set_off_by = 2;
    const ObjectId drum_id = match.state.objects.add(match.root, drum);
    {
        const AttackScope outer(match.state, fire_id);
        CHECK(match.state.transient.attack_team == 2);
        CHECK(match.state.transient.attack_worm == 1);
        {
            const AttackScope inner(match.state, drum_id);
            CHECK(match.state.transient.attack_team == 2);
            CHECK(match.state.transient.attack_worm == 1);
        }
        CHECK(match.state.transient.attack_team == 2);
        CHECK(match.state.transient.attack_worm == 1);
    }
    CHECK(match.state.transient.attack_team == 0);
    CHECK(match.state.transient.attack_worm == 0);

    // A team-only sender outside a scope uses the team's active worm.
    match.state.data.teams.teams[1].active_worm = 1;
    {
        const AttackScope scope(match.state, fire_id);
        CHECK(match.state.transient.attack_worm == 1);
    }
    // No active worm or an invalid team/worm leaves the source unset.
    match.state.data.teams.teams[1].active_worm = 0;
    {
        const AttackScope scope(match.state, fire_id);
        CHECK(match.state.transient.attack_worm == 0);
        CHECK(match.state.transient.attack_team == 0);
    }
    Projectile bad_team_shot{};
    bad_team_shot.block.launch.team = 7;
    bad_team_shot.block.launch.worm = 1;
    const ObjectId bad_team = match.state.objects.add(match.root, bad_team_shot);
    Projectile bad_worm_shot{};
    bad_worm_shot.block.launch.team = 2;
    bad_worm_shot.block.launch.worm = 9;
    const ObjectId bad_worm = match.state.objects.add(match.root, bad_worm_shot);
    {
        const AttackScope scope(match.state, bad_team);
        CHECK(match.state.transient.attack_team == 0);
    }
    {
        const AttackScope scope(match.state, bad_worm);
        CHECK(match.state.transient.attack_team == 0);
    }

    {
        const AttackScope scope(match.state, NO_OBJECT);
        CHECK(match.state.transient.attack_team == 0);
    }
    Fire bad_fire{};
    bad_fire.block.launch.team = 7;
    {
        const AttackScope scope(match.state, match.state.objects.add(match.root, bad_fire));
        CHECK(match.state.transient.attack_team == 0);
    }

    // Outside a realtime rule an attack scope changes nothing.
    TestMatch plain = teams({1, 1});
    const AttackScope scope(plain.state, plain.worm_id(1, 1));
    CHECK(plain.state.transient.attack_team == 0);
}

TEST_CASE("hidden damage without an attack source falls back to the turn's holder", "[realtime]") {
    TestMatch match = hidden();
    start(match, 1);
    match.record(3, 1).health = 100;
    tell(match, MessageId::HEALTH_LOST, {3, 1, 1, 1});
    CHECK(match.record(1, 1).damage_to_enemies == 1u);
    CHECK(match.record(2, 1).damage_to_enemies == 0u);

    match.state.transient.attack_team = 2;
    match.state.transient.attack_worm = 0;
    tell(match, MessageId::HEALTH_LOST, {3, 1, 1, 1});
    CHECK(match.record(1, 1).damage_to_enemies == 2u);
    CHECK(match.record(2, 1).damage_to_enemies == 0u);
}

TEST_CASE("a hidden crate bonus without a known collector falls back to the holder", "[realtime]") {
    TestMatch match = hidden();
    start(match, 1);
    const auto holder_before = match.state.data.teams.teams[0].hud_figure;
    match.deliver(match.root,
                  Message{.id = MessageId::CRATE_BONUS, .payload = payload_of({5, 0}), .size = PAYLOAD_SIZE});
    CHECK(match.state.data.teams.teams[0].hud_figure == holder_before + 5);

    Projectile bad_team{};
    bad_team.block.launch.team = 7;
    const ObjectId bad_team_id = match.state.objects.add(match.root, bad_team);
    match.deliver(
        match.root,
        Message{
            .id = MessageId::CRATE_BONUS, .sender = bad_team_id, .payload = payload_of({5, 0}), .size = PAYLOAD_SIZE});
    CHECK(match.state.data.teams.teams[0].hud_figure == holder_before + 10);
}

TEST_CASE("a hidden team's claimed crate credits that claimant's HUD, not the holder's", "[realtime]") {
    TestWorld world({1, 1});
    world.state.settings.fixed_wind = true;
    EventListener listener{};
    listener.keys = {.first = 0, .second = 25};
    static_cast<void>(world.state.objects.add(world.root, listener));
    world.state.data.handles.free_slots[0] = 9;
    world.state.data.handles.free_slot_count = 1;
    world.state.setup.shapes[5] = wh::sim::testing::solid_shape(1, 1);
    enable_realtime(world.state, KIND_A_RULE);
    start(world, 1);
    world.place_worm(2, 1, 20, 20);
    CrateContents contents{};
    contents.kind = CrateKind::HEALTH;
    contents.health = 10;
    contents.several_dropped = 7;
    contents.seconds = 1;
    contents.drop_x = px(20);
    contents.drop_y = px(20);
    ObjectId crate = NO_OBJECT;
    world.with_delivery([&](MatchDelivery& delivery) { crate = spawn_crate(delivery, contents, CrateEntry::PLACED); });
    REQUIRE(crate != NO_OBJECT);
    const auto holder_figure = world.state.data.teams.teams[0].hud_figure;
    const auto claimant_figure = world.state.data.teams.teams[1].hud_figure;
    world.call(world.worm_id(2, 1), [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            object.block.pickup_scan_pending = 1;
            CHECK(collect_crates(object, delivery) == 0);
        }
    });
    world.call(world.root, [](auto&, MatchDelivery& delivery) { give_claimed_crates(delivery); });
    CHECK(world.state.objects.at(crate).removed);
    CHECK(world.state.data.teams.teams[0].hud_figure == holder_figure);
    CHECK(static_cast<std::uint32_t>(world.state.data.teams.teams[1].hud_figure) ==
          static_cast<std::uint32_t>(claimant_figure) + 7u);
}

TEST_CASE("a pending pickup scan clears outside a hidden move's move phase", "[realtime]") {
    TestWorld world({1, 1});
    world.state.settings.fixed_wind = true;
    EventListener listener{};
    listener.keys = {.first = 0, .second = 25};
    static_cast<void>(world.state.objects.add(world.root, listener));
    world.state.data.handles.free_slots[0] = 9;
    world.state.data.handles.free_slot_count = 1;
    world.state.setup.shapes[5] = wh::sim::testing::solid_shape(1, 1);
    enable_realtime(world.state, KIND_A_RULE);
    start(world, 1);
    world.place_worm(1, 1, 20, 20);
    world.call(world.worm_id(1, 1), [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            object.block.pickup_scan_pending = 1;
            CHECK(collect_crates(object, delivery) == 0);
        }
    });
    world.manager().turn.turn_time_left_ms = FRAME_MS;
    update(world);
    REQUIRE(world.state.realtime.value().phase == HiddenPhase::LOOK);

    CrateContents contents{};
    contents.kind = CrateKind::HEALTH;
    contents.health = 10;
    contents.drop_x = px(20);
    contents.drop_y = px(20);
    ObjectId crate = NO_OBJECT;
    world.with_delivery([&](MatchDelivery& delivery) { crate = spawn_crate(delivery, contents, CrateEntry::PLACED); });
    REQUIRE(crate != NO_OBJECT);
    const auto health = world.record(1, 1).health;
    world.call(world.worm_id(1, 1), [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            CHECK(collect_crates(object, delivery) == 0);
            CHECK(object.block.pickup_scan_pending == 0);
        }
    });
    CHECK_FALSE(world.state.objects.at(crate).removed);
    CHECK(world.record(1, 1).health == health);
}

TEST_CASE("the aim's time running out starts the fire, which gives the held keys on their frames in team order",
          "[realtime]") {
    TestMatch match = kind_a();
    start(match, 1);
    ManagerTurnBlock& turn = match.manager().turn;
    RealtimeState& state = realtime(match);
    state.phase = HiddenPhase::AIM;
    state.held[1] = {{.id = MessageId::FIRE, .at = 0}, {.id = MessageId::FIRE_RELEASED, .at = 3}};
    state.held[0] = {{.id = MessageId::FIRE, .at = 0}};
    turn.turn_time_left_ms = FRAME_MS;
    HeardKeys ended(match.root);
    update(match, ended);
    CHECK(state.phase == HiddenPhase::FIRE);
    CHECK(state.phase_frames == 0u);
    CHECK(ended.keys.empty());

    // The fire's first frame: every press, in team order, each reaching its
    // team's worm as the player's key does.
    HeardKeys first(match.root);
    update(match, first);
    using Key = std::pair<MessageId, std::int32_t>;
    CHECK(first.keys == std::vector<Key>{{MessageId::FIRE, 1}, {MessageId::FIRE, 2}});
    CHECK(std::ranges::contains(first.targets, match.worm_id(1, 1)));
    CHECK(std::ranges::contains(first.targets, match.worm_id(2, 1)));
    CHECK(state.phase_frames == 1u);

    // The release three frames on; the fire runs no clock.
    HeardKeys later(match.root);
    update(match, later);
    update(match, later);
    CHECK(later.keys.empty());
    update(match, later);
    CHECK(later.keys == std::vector<Key>{{MessageId::FIRE_RELEASED, 2}});
    CHECK(turn.turn_time_left_ms == 0);
    CHECK(turn.team == 1u);
}

TEST_CASE(
    "the fire ends once its held keys are given, its shots are over and the match is still, or at fifteen "
    "seconds",
    "[realtime]") {
    TestMatch match = kind_a();
    start(match, 1);
    ManagerTurnBlock& turn = match.manager().turn;
    RealtimeState& state = realtime(match);
    state.phase = HiddenPhase::FIRE;
    state.held[0] = {{.id = MessageId::FIRE, .at = 0}, {.id = MessageId::FIRE_RELEASED, .at = 10}};

    for (std::uint32_t frame = 0; frame < 10 + FIRE_SETTLE_FRAMES; ++frame) {
        update(match);
    }

    CHECK(turn.team == 1u);

    // A team's shot under way, or the match moving, holds it.
    match.team(3).block.busy = 1;
    update(match);
    CHECK(turn.team == 1u);
    match.team(3).block.busy = 0;
    match.state.data.frame.physics_countdown = 5;
    update(match);
    CHECK(turn.team == 1u);
    match.state.data.frame.physics_countdown = 0;
    update(match);
    CHECK(turn.team == 0u);
    CHECK(turn.turn_end_phase == 1u);
    CHECK(playing(match) == 0);
    // The turn's end starts its phases over.
    CHECK(state.phase == HiddenPhase::MOVE);
    CHECK(state.phase_frames == 0u);
    CHECK(std::ranges::all_of(state.held, [](const std::vector<HeldKey>& keys) { return keys.empty(); }));

    // A team whose object has gone from the tree has no shot under way.
    TestMatch gone = kind_a();
    start(gone, 1);
    realtime(gone).phase = HiddenPhase::FIRE;
    gone.state.objects.remove(gone.teams[2]);

    for (std::uint32_t frame = 0; frame <= FIRE_SETTLE_FRAMES; ++frame) {
        update(gone);
    }

    CHECK(gone.manager().turn.team == 0u);

    // Fifteen seconds end it whatever: a fire with no held key.
    TestMatch held = kind_a();
    start(held, 1);
    realtime(held).phase = HiddenPhase::FIRE;
    held.team(2).block.busy = 1;

    for (std::uint32_t frame = 1; frame < FIRE_MOST_FRAMES; ++frame) {
        update(held);
    }

    CHECK(held.manager().turn.team == 1u);
    update(held);
    CHECK(held.manager().turn.team == 0u);
}

TEST_CASE("the aim holds a fire key that would use a weapon and its release, and turns a walking worm", "[realtime]") {
    TestMatch match = kind_a();
    start(match, 1);
    RealtimeState& state = realtime(match);
    state.phase = HiddenPhase::AIM;
    hold(match, 2, Weapon::BAZOOKA);
    Worm& worm = match.worm(2, 1);

    // A walk key turns the worm, and is neither kept nor walked.
    CHECK(step_with(match, {key(MessageId::WALK_LEFT, 2)}).empty());
    CHECK(worm.block.facing == -1);
    CHECK(worm.block.left_held == 0);
    CHECK(step_with(match, {key(MessageId::WALK_RIGHT, 2)}).empty());
    CHECK(worm.block.facing == 1);

    // The keys that aim go on; those that would move it, or do more, not.
    CHECK(step_with(match, {key(MessageId::AIM_UP, 2), key(MessageId::FACE_RIGHT, 2)}) ==
          std::vector{MessageId::AIM_UP, MessageId::FACE_RIGHT});
    for (const MessageId id : {MessageId::JUMP, MessageId::BACKFLIP, MessageId::NEXT_WORM, MessageId::DETONATE,
                               MessageId::STEER_LEFT, MessageId::SWIM}) {
        CAPTURE(id);
        CHECK(step_with(match, {key(id, 2)}).empty());
    }

    // The fire key is held with its frame, not kept; the release after it
    // with its frames counted from the press.
    CHECK(step_with(match, {key(MessageId::FIRE, 2)}).empty());
    const std::uint32_t pressed = state.held_from[1];
    CHECK(state.held[1] == std::vector<HeldKey>{{.id = MessageId::FIRE, .at = 0}});

    for (int frame = 0; frame < 6; ++frame) {
        static_cast<void>(step_with(match, {}));
    }

    CHECK(step_with(match, {key(MessageId::FIRE_RELEASED, 2)}).empty());
    CHECK(state.held[1] ==
          std::vector<HeldKey>{{.id = MessageId::FIRE, .at = 0}, {.id = MessageId::FIRE_RELEASED, .at = 7}});
    CHECK(state.held_from[1] == pressed);

    // Then nothing more of the team's: no aim, no press, no release.
    CHECK(step_with(match, {key(MessageId::AIM_UP, 2), key(MessageId::FIRE, 2), key(MessageId::FIRE_RELEASED, 2),
                            key(MessageId::WALK_LEFT, 2)})
              .empty());
    CHECK(state.held[1].size() == 2);
    CHECK(worm.block.facing == 1);

    // Another team's keys are its own: a release before a press, or the
    // moving tools' fire, holds nothing.
    hold(match, 3, Weapon::NINJA_ROPE);
    CHECK(step_with(match, {key(MessageId::FIRE_RELEASED, 3), key(MessageId::FIRE, 3)}).empty());
    CHECK(state.held[2].empty());
    CHECK(step_with(match, {key(MessageId::AIM_DOWN, 3)}) == std::vector{MessageId::AIM_DOWN});

    // A key of no team, or of a team past the six, does nothing; a team's
    // worm that is done turns not; what is no key goes on.
    CHECK(step_with(match, {Command{.id = MessageId::AIM_UP}, key(MessageId::AIM_UP, 7)}).empty());
    match.team(3).block.worm_done = 1;
    match.worm(3, 1).block.facing = 1;
    CHECK(step_with(match, {key(MessageId::WALK_LEFT, 3)}).empty());
    CHECK(match.worm(3, 1).block.facing == 1);
    CHECK(step_with(match, {key(MessageId::END_TURN, 3)}) == std::vector{MessageId::END_TURN});
    CHECK(match.manager().turn.team == 1u);

    // The instant replay's keys go on.
    match.state.transient.sync.replaying = 1;
    CHECK(step_with(match, {key(MessageId::JUMP, 2)}) == std::vector{MessageId::JUMP});
}

TEST_CASE("the look and the fire refuse every player's key, and the move refuses as the hidden move does",
          "[realtime]") {
    TestMatch match = kind_a();
    start(match, 1);
    RealtimeState& state = realtime(match);
    hold(match, 2, Weapon::BAZOOKA);

    for (const HiddenPhase phase : {HiddenPhase::LOOK, HiddenPhase::FIRE}) {
        CAPTURE(phase);
        state.phase = phase;
        CHECK(step_with(match, {key(MessageId::FIRE, 2), key(MessageId::AIM_UP, 2), key(MessageId::WALK_LEFT, 2),
                                key(MessageId::SELECT_WEAPON, 2), key(MessageId::SET_TARGET, 2)})
                  .empty());
        CHECK(step_with(match, {key(MessageId::END_TURN, 2)}) == std::vector{MessageId::END_TURN});
        CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    }

    CHECK(std::ranges::all_of(state.held, [](const std::vector<HeldKey>& keys) { return keys.empty(); }));

    state.phase = HiddenPhase::AIM;
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    state.phase = HiddenPhase::MOVE;
    CHECK(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    CHECK(step_with(match, {key(MessageId::FIRE, 2), key(MessageId::WALK_LEFT, 2)}) ==
          std::vector{MessageId::WALK_LEFT});
}

TEST_CASE("the checksum follows the turn's phase, its frames and the held keys", "[realtime]") {
    TestMatch match = kind_a();
    start(match, 1);
    RealtimeState& state = realtime(match);
    std::set<std::uint32_t> seen{realtime_checksum(match.state)};
    const auto changed = [&] { return seen.insert(realtime_checksum(match.state)).second; };
    state.phase = HiddenPhase::LOOK;
    CHECK(changed());
    state.phase_frames = 1;
    CHECK(changed());
    state.held_from[2] = 5;
    CHECK(changed());
    state.held[2].push_back({.id = MessageId::FIRE, .at = 0});
    CHECK(changed());
    state.held[2].back().at = 1;
    CHECK(changed());
    state.held[2].back().id = MessageId::FIRE_RELEASED;
    CHECK(changed());

    RealtimeState other = state;
    CHECK(other == state);
    other.held[2].back().at = 2;
    CHECK_FALSE(other == state);

    // A turn's start starts its phases over.
    state.phase = HiddenPhase::FIRE;
    start(match, 2);
    CHECK(state.phase == HiddenPhase::MOVE);
    CHECK(state.held[2].empty());
    CHECK(state.held_from[2] == 0u);
}

namespace {

constexpr RealtimeRule KIND_B_RULE{.mode = RealtimeMode::MOVE_AND_SHOOT, .finish = {}};

// Three teams under the move and shoot mode, a 3-second retreat.
TestMatch kind_b() {
    TestMatch match = teams({1, 1, 1});
    match.state.settings.retreat_seconds = 3;
    enable_realtime(match.state, KIND_B_RULE);
    return match;
}

// The messages delivered, and to whom.
class Deliveries final : public MatchObserver {
public:
    void delivered(ObjectId target, const Message& message) noexcept override { seen.emplace_back(target, message.id); }

    [[nodiscard]] bool reached(ObjectId target, MessageId id) const {
        return std::ranges::contains(seen, std::pair{target, id});
    }

    std::vector<std::pair<ObjectId, MessageId>> seen;
};

// The manager hears message `id` with these payload words, its messages
// watched.
void tell(TestMatch& match, MatchObserver& observer, MessageId id, std::initializer_list<std::int32_t> words) {
    MatchStage stage(match.state.objects, match.state, &observer);
    stage.deliver(match.root, Message{.id = id, .payload = payload_of(words), .size = PAYLOAD_SIZE});
}

// Team `team`'s weapon put away: weapon `weapon` of its worm 1.
void put_away(TestMatch& match, std::int32_t team, Weapon weapon) {
    tell(match, MessageId::WEAPON_PUT_AWAY, {team, 1, std::to_underlying(weapon)});
}

// A shot of team `team`'s at pixel (x, y), colliding with the lists in
// `collides_with`.
ObjectId add_shot(TestWorld& world, std::int32_t team, std::int32_t x, std::int32_t y, std::uint32_t collides_with) {
    Projectile projectile{};
    projectile.block.launch.team = team;
    EntityBlock& block = projectile.entity.block;
    block = new_entity_block(world.state, Layer::PROJECTILES, wh::sim::testing::PIXEL_SHAPE);
    block.collides_with = collides_with;
    block.targetable = 1;
    block.x = px(x);
    block.y = px(y);
    const ObjectId id = world.state.objects.add(world.root, std::move(projectile));
    world.state.world.entities.append(id);
    world.state.world.layers[std::to_underlying(Layer::PROJECTILES)].append(id);
    return id;
}

}  // namespace

TEST_CASE("the move and shoot mode's turn is all its hidden move, and its time's end ends it", "[realtime]") {
    TestMatch match = kind_b();
    CHECK(realtime_hidden(match.state));
    CHECK(hidden_shots(match.state));
    CHECK_FALSE(hidden_shots(kind_a().state));
    CHECK_FALSE(hidden_shots(hidden().state));
    CHECK_FALSE(hidden_shots(race().state));
    CHECK_FALSE(hidden_shots(teams({1, 1}).state));
    start(match, 1);
    CHECK(move_phase(match.state));
    CHECK(hidden_move(match.state));
    CHECK(realtime_keeps_turn(match.state));
    ManagerTurnBlock& turn = match.manager().turn;
    turn.turn_time_left_ms = FRAME_MS;
    update(match);
    CHECK(turn.team == 0u);
    CHECK(turn.turn_end_phase == 1u);
    CHECK(playing(match) == 0);
    CHECK(realtime(match).phase == HiddenPhase::MOVE);
}

TEST_CASE("the move and shoot mode's move refuses the steered sheep, the low gravity and the fast walk alone",
          "[realtime]") {
    TestMatch match = kind_b();
    start(match, 1);

    for (const Weapon weapon : {Weapon::SUPER_SHEEP, Weapon::AQUA_SHEEP, Weapon::LOWGRAVITY, Weapon::FASTWALK}) {
        CAPTURE(weapon);
        hold(match, 2, weapon);
        CHECK(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    }

    for (const Weapon weapon : {Weapon::BAZOOKA, Weapon::SHEEP, Weapon::AIR_STRIKE, Weapon::GIRDER, Weapon::LASERSIGHT,
                                Weapon::SKIP_GO, Weapon::NINJA_ROPE, Weapon::TELEPORT}) {
        CAPTURE(weapon);
        hold(match, 2, weapon);
        CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    }

    // A key that would use no weapon, and the instant replay, the move over.
    hold(match, 2, Weapon::SUPER_SHEEP);
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::WALK_LEFT, 2)));
    match.state.transient.sync.replaying = 1;
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
    match.state.transient.sync.replaying = 0;

    // The bazooka's fire key reaches the manager; the super sheep's does not.
    hold(match, 2, Weapon::BAZOOKA);
    CHECK(std::ranges::contains(step_with(match, {key(MessageId::FIRE, 2)}), MessageId::FIRE));
    hold(match, 2, Weapon::SUPER_SHEEP);
    CHECK_FALSE(std::ranges::contains(step_with(match, {key(MessageId::FIRE, 2)}), MessageId::FIRE));

    end(match);
    CHECK_FALSE(hidden_move_refuses(match.state, key(MessageId::FIRE, 2)));
}

TEST_CASE("in the move and shoot mode's move a team's shot runs into another team's worm and shot, the worms not",
          "[realtime]") {
    TestWorld world({1, 1});
    enable_realtime(world.state, KIND_B_RULE);
    world.manager().turn.team = 1;
    const std::uint32_t worms_and_shots = layer_bit(Layer::STANDING_WORMS) | layer_bit(Layer::PROJECTILES);
    world.place_worm(1, 1, 10, 10, worms_and_shots);
    world.place_worm(2, 1, 30, 10);
    const ObjectId shot = add_shot(world, 2, 50, 10, worms_and_shots);
    const ObjectId other = add_shot(world, 1, 70, 10, layer_bit(Layer::LANDSCAPE));
    const ObjectId self = world.worm_id(1, 1);
    // Team 1's worm passes through team 2's, and runs into its shot.
    CHECK(find_collision_at(world.state, self, px(30), px(10)) == NO_OBJECT);
    CHECK(find_collision_at(world.state, self, px(50), px(10)) == shot);
    // Team 2's shot runs into team 1's worm and team 1's shot.
    CHECK(find_collision_at(world.state, shot, px(10), px(10)) == self);
    CHECK(find_collision_at(world.state, shot, px(70), px(10)) == other);

    // Under the hidden move mode shots pass through other teams' worms.
    world.state.realtime.value().rule.mode = RealtimeMode::HIDDEN_MOVE;
    CHECK(find_collision_at(world.state, self, px(50), px(10)) == NO_OBJECT);
    CHECK(find_collision_at(world.state, shot, px(10), px(10)) == NO_OBJECT);
}

TEST_CASE("in the move and shoot mode's move a team's weapon put away starts its own retreat, as WA's turn's",
          "[realtime]") {
    TestMatch match = kind_b();
    start(match, 1);
    ManagerTurnBlock& turn = match.manager().turn;
    RealtimeState& state = realtime(match);
    WeaponDef& bazooka = match.state.setup.weapons[wh::ids::weapon_index(Weapon::BAZOOKA)];
    bazooka.starts_retreat = 1;
    bazooka.retreat_time = 0;
    match.record(2, 1).turn_running = 1;
    put_away(match, 2, Weapon::BAZOOKA);
    CHECK(state.retreats[1] == HiddenRetreat{.stage = RetreatStage::PENDING, .ms = 3000});
    CHECK(state.retreats[0] == HiddenRetreat{});
    CHECK(turn.retreat_active == 0u);

    // Its weapon choice is refused from now on; another team's is not.
    Deliveries refused;
    tell(match, refused, MessageId::SELECT_WEAPON, {2, 1, 1});
    CHECK_FALSE(refused.reached(match.teams[1], MessageId::SELECT_WEAPON));
    Deliveries heard;
    tell(match, heard, MessageId::SELECT_WEAPON, {3, 1, 1});
    CHECK(heard.reached(match.teams[2], MessageId::SELECT_WEAPON));
    Deliveries nobody;
    tell(match, nobody, MessageId::SELECT_WEAPON, {0, 1, 1});
    CHECK(nobody.reached(match.teams[1], MessageId::SELECT_WEAPON));

    // While its worm is busy with the shot the retreat waits; then it runs,
    // and the team's weapon choice closes.
    update(match);
    CHECK(state.retreats[1].stage == RetreatStage::PENDING);
    match.record(2, 1).turn_running = 0;
    match.team(2).block.weapon_choice_open = 1;
    update(match);
    CHECK(state.retreats[1] == HiddenRetreat{.stage = RetreatStage::RUNNING, .ms = 3000});
    CHECK(match.team(2).block.weapon_choice_open == 0);

    // Its frames run down; at its end its worm is done, and takes no key.
    for (int frame = 1; frame < 150; ++frame) {
        update(match);
    }

    CHECK(state.retreats[1] == HiddenRetreat{.stage = RetreatStage::RUNNING, .ms = FRAME_MS});
    CHECK(match.team(2).block.worm_done == 0);
    update(match);
    CHECK(state.retreats[1] == HiddenRetreat{.stage = RetreatStage::OVER, .ms = 0});
    CHECK(match.team(2).block.worm_done == 1);
    CHECK(hidden_retreat_begun(match.state, 2));
    CHECK_FALSE(hidden_retreat_begun(match.state, 1));

    // The turn goes on for the others; another weapon put away starts none.
    CHECK(turn.team == 1u);
    CHECK(playing(match) == 0b110);
    CHECK(turn.retreat_time_ms == 0u);
    put_away(match, 2, Weapon::BAZOOKA);
    CHECK(state.retreats[1] == HiddenRetreat{.stage = RetreatStage::OVER, .ms = 0});

    // The turn's end clears the retreats.
    end(match);
    CHECK(state.retreats[1] == HiddenRetreat{});
    CHECK_FALSE(hidden_retreat_begun(match.state, 2));
}

TEST_CASE("a team's retreat takes its weapon's time, and starts only in the move, once, for a weapon that starts one",
          "[realtime]") {
    TestMatch match = kind_b();
    start(match, 1);
    RealtimeState& state = realtime(match);
    Settings& settings = match.state.settings;
    WeaponDef& bazooka = match.state.setup.weapons[wh::ids::weapon_index(Weapon::BAZOOKA)];
    bazooka.starts_retreat = 1;

    // The weapon's own time past the scheme's; by the worm's state on the
    // jet pack at least the least retreat.
    bazooka.retreat_time = 5000;
    put_away(match, 2, Weapon::BAZOOKA);
    CHECK(state.retreats[1].ms == 5000u);
    settings.min_retreat_seconds = 8;
    match.record(3, 1).control_state = WormState::JET_PACK;
    put_away(match, 3, Weapon::BAZOOKA);
    CHECK(state.retreats[2].ms == 8000u);

    // A team with no worm in play: the scheme's floor, and the retreat runs
    // at once.
    match.state.data.teams.teams[0].active_worm = 0;
    bazooka.retreat_time = 0;
    put_away(match, 1, Weapon::BAZOOKA);
    CHECK(state.retreats[0] == HiddenRetreat{.stage = RetreatStage::PENDING, .ms = 3000});
    update(match);
    CHECK(state.retreats[0].stage == RetreatStage::RUNNING);

    // No retreat at all runs a frame.
    TestMatch none = kind_b();
    start(none, 1);
    WeaponDef& instant = none.state.setup.weapons[wh::ids::weapon_index(Weapon::BAZOOKA)];
    instant.starts_retreat = 1;
    instant.retreat_time = -1;
    put_away(none, 2, Weapon::BAZOOKA);
    CHECK(realtime(none).retreats[1] == HiddenRetreat{.stage = RetreatStage::PENDING, .ms = 0});
    update(none);
    CHECK(realtime(none).retreats[1] == HiddenRetreat{.stage = RetreatStage::RUNNING, .ms = 1});
    update(none);
    CHECK(realtime(none).retreats[1].stage == RetreatStage::OVER);

    // None for a weapon that starts no retreat, under shots that keep the
    // turn, for a team past the six or a weapon past the table.
    TestMatch other = kind_b();
    start(other, 1);
    other.state.setup.weapons[wh::ids::weapon_index(Weapon::NINJA_ROPE)].starts_retreat = 0;
    put_away(other, 2, Weapon::NINJA_ROPE);
    other.state.setup.weapons[wh::ids::weapon_index(Weapon::BAZOOKA)].starts_retreat = 1;
    other.state.settings.shots_keep_turn = true;
    put_away(other, 3, Weapon::BAZOOKA);
    other.state.settings.shots_keep_turn = false;
    tell(other, MessageId::WEAPON_PUT_AWAY, {7, 1, 1});
    tell(other, MessageId::WEAPON_PUT_AWAY, {2, 1, 71});
    tell(other, MessageId::WEAPON_PUT_AWAY, {2, 1, -1});
    CHECK(realtime(other).retreats == std::array<HiddenRetreat, REALTIME_TEAM_SLOTS>{});

    // Nor outside the move, nor under the hidden move mode.
    end(other);
    start_hidden_retreat(other.state, WeaponPutAway{.team = 2, .worm = 1, .weapon = Weapon::BAZOOKA});
    CHECK(realtime(other).retreats[1] == HiddenRetreat{});
    TestMatch moving = hidden();
    start(moving, 1);
    moving.state.setup.weapons[wh::ids::weapon_index(Weapon::BAZOOKA)].starts_retreat = 1;
    put_away(moving, 2, Weapon::BAZOOKA);
    CHECK(realtime(moving).retreats[1] == HiddenRetreat{});
}

TEST_CASE("the checksum follows each team's retreat, and a turn's start clears them", "[realtime]") {
    TestMatch match = kind_b();
    start(match, 1);
    RealtimeState& state = realtime(match);
    std::set<std::uint32_t> seen{realtime_checksum(match.state)};
    const auto changed = [&] { return seen.insert(realtime_checksum(match.state)).second; };
    state.retreats[2].stage = RetreatStage::PENDING;
    CHECK(changed());
    state.retreats[2].ms = 3000;
    CHECK(changed());
    state.retreats[2].stage = RetreatStage::RUNNING;
    CHECK(changed());

    RealtimeState other = state;
    CHECK(other == state);
    other.retreats[2].ms = 2980;
    CHECK_FALSE(other == state);

    state.retreats[0].stage = RetreatStage::OVER;
    start(match, 2);
    CHECK(state.retreats == std::array<HiddenRetreat, REALTIME_TEAM_SLOTS>{});
}
