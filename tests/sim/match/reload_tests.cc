// SPDX-License-Identifier: GPL-3.0-or-later
// The instant replay's reload on the match: the stream's state put back,
// the rest of the match kept, the teams with a worm in play counted again
// and the camera's level 14. Then its rewind, for a match by WORMHEAD's own
// rules: all of the match put back, but the replay's own state.
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/reload.hh>
#include <wh/sim/state/arrow.hh>
#include <wh/sim/state/crate.hh>
#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/simultaneous_turns.hh>
#include <wh/sim/state/state_stream.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <string_view>
#include <variant>
#include <vector>

using namespace wh::sim;
using wh::math::Fixed;
using wh::sim::testing::TestMatch;

TEST_CASE("a reload puts the stream's state back and keeps the rest of the match", "[reload]") {
    TestMatch match({1, 1});
    match.state.data.frame.frame = 300;
    match.worm(1, 1).entity.block.x = Fixed::from_int(40);
    const StateImage snapshot = write_state(match.state);

    match.state.data.frame.frame = 420;
    match.worm(1, 1).entity.block.x = Fixed::from_int(90);
    match.state.landscape.clip_right = 77;
    match.state.spawn_keys.entries = {{.key = 5, .weight = 1}};
    match.state.terrain_undo = {.used = 40, .armed = true, .full = false};
    match.state.transient.sync.replay_slowdown_over = 1;
    match.state.transient.replay_log.entries = {{.offset = 0, .command = Command{.id = MessageId::FRAME}}};
    match.state.setup.map_width = 1920;
    match.state.deviations.note(Deviation::STRIKE_NEVER_FALLS);

    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    CHECK(write_state(match.state) == snapshot);
    CHECK(match.state.data.frame.frame == 300u);
    CHECK(match.state.landscape.clip_right == 77);
    CHECK(match.state.spawn_keys.entries.size() == 1);
    CHECK(match.state.terrain_undo == TerrainUndo{.used = 40, .armed = true, .full = false});
    CHECK(match.state.transient.sync.replay_slowdown_over == 1u);
    CHECK(match.state.transient.replay_log.entries.size() == 1);
    CHECK(match.state.setup.map_width == 1920);
    CHECK(match.state.deviations.taken == std::vector{Deviation::STRIKE_NEVER_FALLS});
}

TEST_CASE("a reload counts the teams with a worm in play again and looks at the camera's level 14", "[reload]") {
    TestMatch match({1, 1, 1, 1});
    match.state.setup.local_player = 0;
    TeamRegion& teams = match.state.data.teams;
    teams.teams[0].active_worm = 1;
    teams.teams[0].player = 0;
    teams.teams[1].active_worm = 0;
    teams.teams[2].active_worm = 1;
    teams.teams[2].player = 1;
    // A team with no player counts, but not among the players' teams.
    teams.teams[3].active_worm = 1;
    teams.teams[3].player = -1;
    const StateImage snapshot = write_state(match.state);

    ActiveTeams& active = match.state.transient.active_teams;
    active = {.count = 9, .with_player = 9, .local = 9, .remote = 9, .last_team = 9, .last_player = 9};
    match.state.transient.camera_focus.level = 3;
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    const ActiveTeams& counted = match.state.transient.active_teams;
    CHECK(counted.count == 3);
    CHECK(counted.with_player == 2);
    CHECK(counted.local == 1);
    CHECK(counted.remote == 1);
    CHECK(counted.last_team == 4);
    CHECK(counted.last_player == -1);
    CHECK(match.state.transient.camera_focus.level == 14);
}

TEST_CASE("with no team in play the reload keeps the last team and player", "[reload]") {
    TestMatch match({1});
    match.state.data.teams.teams[0].active_worm = 0;
    match.state.data.teams.teams[0].player = -1;
    const StateImage snapshot = write_state(match.state);
    match.state.transient.active_teams = {
        .count = 1, .with_player = 1, .local = 1, .remote = 0, .last_team = 1, .last_player = 4};
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    const ActiveTeams& counted = match.state.transient.active_teams;
    CHECK(counted.count == 0);
    CHECK(counted.with_player == 0);
    CHECK(counted.local == 0);
    CHECK(counted.last_team == 1);
    CHECK(counted.last_player == 4);
}

TEST_CASE("a reload keeps the WORMHEAD rules, logic version and checksum beside the stream", "[reload]") {
    TestMatch match({1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    const StateImage snapshot = write_state(match.state);
    const std::uint32_t without_rules = match_checksum(match.state);
    const WormheadRules rules{
        .turn_mode = WormheadTurnMode::SIMULTANEOUS,
        .ghost_worms = true,
        .fog_of_war = WormheadFogOfWarRule{.radius = 100, .cell_size = 4, .line_of_sight = false},
        .rising_water = WormheadRisingWaterRule{.first_turn = 3, .interval = 2, .rise_pixels = 8}};
    match.state.wormhead_rules = rules;
    const std::uint32_t with_rules = match_checksum(match.state);
    REQUIRE(with_rules != without_rules);

    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    REQUIRE(match.state.wormhead_rules.has_value());
    CHECK(match.state.wormhead_rules.value() == rules);
    CHECK(match.state.settings.logic_version == WORMHEAD_LOGIC_VERSION);
    CHECK(match.state.settings.rules().wormhead());
    CHECK(match_checksum(match.state) == with_rules);

    // A match without rules reloads without them, and its checksum is the
    // WORMHEAD state's without the rules' contribution.
    match.state.wormhead_rules.reset();
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    CHECK_FALSE(match.state.wormhead_rules.has_value());
    CHECK(match.state.settings.logic_version == WORMHEAD_LOGIC_VERSION);
    CHECK(match_checksum(match.state) == without_rules);
}

TEST_CASE("a reload goes back to the rises of the scheme's water that the match had had", "[reload]") {
    TestMatch match({1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    match.state.wormhead_rules = WormheadRules{.rising_water = WormheadRisingWaterRule{}};
    match.state.scheduled_rises = 2;
    const StateImage snapshot = write_state(match.state);
    const std::uint32_t checksum = match_checksum(match.state);
    match.state.scheduled_rises = 5;
    CHECK_FALSE(write_state(match.state) == snapshot);
    CHECK(match_checksum(match.state) != checksum);

    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    CHECK(match.state.scheduled_rises == 2);
    CHECK(match_checksum(match.state) == checksum);
}

TEST_CASE("a reload forgets what pointed at the old entities", "[reload]") {
    TestMatch match({1});
    const StateImage snapshot = write_state(match.state);
    match.state.transient.collision_cache.entity = match.worm_id(1, 1);
    match.state.transient.collision_cache.shape = 3;
    match.state.transient.mines = {match.worm_id(1, 1)};
    match.state.transient.fires = {match.worm_id(1, 1)};
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    CHECK(match.state.transient.collision_cache == CollisionCache{});
    CHECK(match.state.transient.mines.empty());
    CHECK(match.state.transient.fires.empty());
}

TEST_CASE("an image that does not read leaves the match as it was", "[reload]") {
    TestMatch match({1});
    StateImage snapshot = write_state(match.state);
    snapshot.hashed.resize(snapshot.hashed.size() / 2);
    match.state.data.frame.frame = 55;
    const StateImage before = write_state(match.state);
    const auto error = reload(match.state, snapshot);
    REQUIRE(error.has_value());
    CHECK(error.value().error == StateError::TRUNCATED);
    CHECK(write_state(match.state) == before);
}

namespace {

Projectile shot_with_loop(std::int32_t flight_sound, std::int32_t x) {
    Projectile projectile{};
    projectile.block.shot.flight_sound = flight_sound;
    projectile.entity.block.x = Fixed::from_int(x);
    projectile.entity.block.y = Fixed::from_int(10);
    return projectile;
}

// The ids of the reloaded objects of kind T, in creation (stream) order.
template <typename T>
std::vector<ObjectId> ids_of(const MatchState& state) {
    std::vector<ObjectId> ids;

    for (const auto& node : state.objects) {
        if (std::holds_alternative<T>(node.kind)) {
            ids.push_back(node.id);
        }
    }

    return ids;
}

}  // namespace

TEST_CASE("the reloaded shots start their loops in flight again, each after its children", "[reload]") {
    TestMatch match({1});
    // A shot with a shot of its own, one with no loop, and one more.
    const ObjectId owner = match.state.objects.add(match.root, shot_with_loop(0x10027, 20));
    match.state.objects.add(owner, shot_with_loop(0x10031, 30));
    match.state.objects.add(match.root, shot_with_loop(0, 40));
    match.state.objects.add(match.root, shot_with_loop(0x2C, 50));
    const StateImage snapshot = write_state(match.state);
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    // The reload itself tells nothing.
    REQUIRE(match.events.told<SoundStarted>().empty());

    restart_reloaded_sounds(match.state, &match.events);
    const std::vector<ObjectId> shots = ids_of<Projectile>(match.state);
    REQUIRE(shots.size() == 4);
    const auto started = match.events.told<SoundStarted>();
    REQUIRE(started.size() == 3);
    // The owner's child first (it builds the children inside the
    // owner's base constructor, before).
    CHECK(started[0].slot == SoundSlot{.owner = shots[1], .field = 1});
    CHECK(started[0].sound == wh::ids::Sound{wh::ids::EffectSample{0x31}});
    CHECK(started[1].slot == SoundSlot{.owner = shots[0], .field = 1});
    CHECK(started[1].sound == wh::ids::Sound{wh::ids::EffectSample{0x27}});
    CHECK(started[2].slot == SoundSlot{.owner = shots[3], .field = 1});
    CHECK(started[2].sound == wh::ids::Sound{wh::ids::EffectSample{0x2C}});
    // As starts them: priority 4, unit volume, from the shot, kept through
    // a silence; the table's bit 16 makes a loop.
    CHECK(started[1].loop);
    CHECK_FALSE(started[2].loop);

    for (const SoundStarted& sound : started) {
        CHECK(sound.priority == 4);
        CHECK(sound.volume == Fixed::from_int(1));
        CHECK(sound.retry_while_silent);
        CHECK_FALSE(sound.full_volume);
        CHECK(sound.source.object == sound.slot.owner);
    }

    CHECK(started[0].source.x == Fixed::from_int(30));
    CHECK(started[2].source.y == Fixed::from_int(10));
}

TEST_CASE("a shot taken out of the tree starts no loop, and a match with no tree restarts nothing", "[reload]") {
    TestMatch match({1});
    const ObjectId gone = match.state.objects.add(match.root, shot_with_loop(0x10027, 20));
    const ObjectId kept = match.state.objects.add(match.root, shot_with_loop(0x2C, 50));
    // Removed and not yet swept: its owner's slot is empty.
    match.state.objects.remove(gone);
    restart_reloaded_sounds(match.state, &match.events);
    const auto started = match.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(started[0].slot.owner == kept);

    MatchState empty{};
    restart_reloaded_sounds(empty, nullptr);
    CHECK(empty.objects.root() == NO_OBJECT);
}

TEST_CASE("a reload uncounts the old worms' drowning and counts the new ones'", "[reload]") {
    TestMatch match({1, 1});
    match.worm(1, 1).block.drowning_counted = 1;
    match.state.transient.drowning_worms = 1;
    const StateImage snapshot = write_state(match.state);
    // Since the snapshot: the drowned worm gone, another one drowning.
    match.worm(1, 1).block.drowning_counted = 0;
    match.worm(2, 1).block.drowning_counted = 1;
    match.state.transient.drowning_worms = 3;
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    CHECK(match.state.transient.drowning_worms == 3);
    match.state.transient.drowning_worms = 1;
    match.worm(1, 1).block.drowning_counted = 0;
    match.worm(2, 1).block.drowning_counted = 1;
    const StateImage none = write_state(match.state);
    match.worm(2, 1).block.drowning_counted = 0;
    REQUIRE_FALSE(reload(match.state, none).has_value());
    CHECK(match.state.transient.drowning_worms == 2);
}

TEST_CASE("a reload counts the crates on the map and the shots in flight again", "[reload]") {
    // What the match counts for its objects: a projectile weighs 7, an arrow 2.
    const auto counts_are = [](const MatchState& state, std::int32_t crates, std::int32_t weapon_load) {
        CHECK(state.transient.crate_count == crates);
        CHECK(state.transient.weapon_load == weapon_load);
    };
    TestMatch match({1});
    MatchTransient& transient = match.state.transient;
    const ObjectId collected = match.state.objects.add(match.root, Crate{});
    match.state.objects.add(match.root, Crate{});
    const ObjectId landed = match.state.objects.add(match.root, Projectile{});
    transient.crate_count = 2;
    transient.weapon_load = 7;
    const StateImage snapshot = write_state(match.state);

    // The turn goes on: a crate is collected, the shot explodes, and two arrows
    // and another shot fly.
    match.state.objects.remove(collected);
    match.state.objects.remove(landed);
    match.state.objects.sweep();
    match.state.objects.add(match.root, Arrow{});
    match.state.objects.add(match.root, Arrow{});
    match.state.objects.add(match.root, Projectile{});
    transient.crate_count = 1;
    transient.weapon_load = 11;
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    counts_are(match.state, 2, 7);

    // A snapshot with arrows in the air and another crate counts those.
    match.state.objects.add(match.root, Arrow{});
    match.state.objects.add(match.root, Crate{});
    const StateImage later = write_state(match.state);
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    transient.crate_count = 2;
    transient.weapon_load = 7;
    REQUIRE_FALSE(reload(match.state, later).has_value());
    counts_are(match.state, 3, 9);
}

TEST_CASE("a rewind puts back what the stream leaves out too", "[reload]") {
    TestMatch match({2, 1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    match.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    enable_simultaneous_turns(match.state);
    MatchTransient& transient = match.state.transient;
    transient.lose_control_timer = 7;
    transient.weapon_load = 14;
    transient.standings.alliances.swap_index = 0;
    transient.standings.alliances.swap_progress = 0x8000;
    transient.lines.head = 3;
    transient.mines = {match.worm_id(1, 1)};
    match.worm(1, 1).shown.aim_fade.value = 0x4000;
    match.state.landscape.clip_right = 77;
    match.state.terrain_undo = {.armed = true};
    match.state.scheduled_rises = 2;
    const auto snapshot = std::make_unique<const MatchState>(match.state);

    transient.lose_control_timer = 12;
    transient.weapon_load = 0;
    transient.standings = {};
    transient.lines.head = 5;
    transient.mines.clear();
    match.worm(1, 1).shown = {};
    match.state.data.frame.frame += 100;
    match.state.landscape.clip_right = 90;
    match.state.terrain_undo = {.used = 40, .armed = true};
    match.state.scheduled_rises = 3;
    match.state.objects.remove(match.worm_id(1, 2));
    match.state.objects.sweep();
    REQUIRE_FALSE(write_state(match.state) == write_state(*snapshot));

    rewind(match.state, *snapshot);
    CHECK(write_state(match.state) == write_state(*snapshot));
    CHECK(match_checksum(match.state) == match_checksum(*snapshot));
    CHECK(transient.lose_control_timer == 7);
    CHECK(transient.weapon_load == 14);
    CHECK(transient.standings == snapshot->transient.standings);
    CHECK(transient.lines == snapshot->transient.lines);
    CHECK(match.state.landscape.clip_right == 77);
    CHECK(match.state.terrain_undo == TerrainUndo{.armed = true});
    CHECK(match.state.scheduled_rises == 2);
    // The objects have the numbers they had.
    CHECK(transient.mines == std::vector{match.worm_id(1, 1)});
    CHECK(match.worm(1, 1).shown.aim_fade.value == 0x4000);
    CHECK(match.state.objects.find(match.worm_id(1, 2)) != nullptr);
}

TEST_CASE("a rewind keeps the replay's own state and what was noted of the match", "[reload]") {
    TestMatch match({1, 1});
    const auto snapshot = std::make_unique<const MatchState>(match.state);

    match.state.transient.sync.replaying = 1;
    match.state.transient.sync.replay_slowdown_over = 1;
    match.state.transient.replay_log.entries = {{.offset = 0, .command = Command{.id = MessageId::FRAME}}};
    match.state.transient.camera_focus.level = 3;
    match.state.unported.note("a part");
    match.state.deviations.note(Deviation::STRIKE_NEVER_FALLS);

    rewind(match.state, *snapshot);
    CHECK(match.state.transient.sync == TurnSync{.replaying = 1, .replay_slowdown_over = 1});
    CHECK(match.state.transient.replay_log.entries.size() == 1);
    CHECK(match.state.transient.camera_focus.level == 14);
    CHECK(match.state.unported.parts == std::vector<std::string_view>{"a part"});
    CHECK(match.state.deviations.taken == std::vector{Deviation::STRIKE_NEVER_FALLS});
}
