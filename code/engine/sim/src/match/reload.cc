// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/reload.hh>

#include <match/camera.hh>
#include <match/handlers.hh>
#include <teams/team_records.hh>
#include <weapons/projectile_sound.hh>
#include <weapons/weapon_load.hh>

#include <wh/sim/state/arrow.hh>
#include <wh/sim/state/crate.hh>
#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/worm.hh>

#include <cstdint>
#include <type_traits>
#include <utility>
#include <variant>

namespace wh::sim {

namespace {

// The team region's reader's tail: the teams with a worm in play
// counted again over the region the stream put back. The last team and its
// player stay as they were when no team has a worm in play.
void count_active_teams(MatchState& match) {
    ActiveTeams& active = match.transient.active_teams;
    active.count = 0;
    active.with_player = 0;
    active.local = 0;
    active.remote = 0;

    for (std::uint32_t team = 1; team <= match.data.teams.team_count; ++team) {
        const TeamRecord& record = team_record(match, team);
        if (record.active_worm == 0) {
            continue;
        }

        ++active.count;
        active.last_team = static_cast<std::int32_t>(team);
        active.last_player = record.player;

        if (record.player < 0) {
            continue;
        }

        ++active.with_player;

        if (record.player == match.setup.local_player) {
            ++active.local;
        } else {
            ++active.remote;
        }
    }
}

// What the match counts of its objects outside the stream: the worms whose
// drowning is counted, the crates on the map and the weight of the shots in
// flight. The removal of each of the old tree's objects takes it out of its
// count, and the new tree's are counted as they are built. Between the steps no
// object is removed and still in the tree (finish_step sweeps them).
struct ObjectCounts {
    std::int32_t drowning_worms = 0;
    std::int32_t crates = 0;
    std::int32_t weapon_load = 0;
};

ObjectCounts count_objects(const MatchState& match) {
    ObjectCounts counts;

    for (const auto& node : match.objects) {
        if (const auto* const worm = std::get_if<Worm>(&node.kind)) {
            counts.drowning_worms += worm->block.drowning_counted != 0 ? 1 : 0;
        } else if (std::holds_alternative<Crate>(node.kind)) {
            ++counts.crates;
        } else if (std::holds_alternative<Projectile>(node.kind)) {
            counts.weapon_load += PROJECTILE_WEIGHT;
        } else if (std::holds_alternative<Arrow>(node.kind)) {
            counts.weapon_load += ARROW_WEIGHT;
        }
    }

    return counts;
}

// An object's children built first, then the object (it through each
// kind's constructor from the stream).
void restart_after_children(MatchStage& stage, MatchState& match, ObjectId id) {
    for (const ObjectId child : match.objects.at(id).children.slots()) {
        if (child != NO_OBJECT) {
            restart_after_children(stage, match, child);
        }
    }

    stage.call(id, [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Projectile>) {
            if (object.block.shot.flight_sound != 0) {
                start_flight_sound(delivery, object.entity.block, object.block.shot.flight_sound);
            }
        }
    });
}

}  // namespace

std::optional<StateLoadError> reload(MatchState& match, const StateImage& snapshot) {
    auto read = read_state(snapshot, match.settings);
    if (!read) {
        return read.error();
    }

    MatchState& reloaded = *read;
    const ObjectCounts gone = count_objects(match);
    const ObjectCounts built = count_objects(reloaded);
    reloaded.setup = std::move(match.setup);
    reloaded.landscape = std::move(match.landscape);
    reloaded.terrain_undo = match.terrain_undo;
    reloaded.spawn_keys = std::move(match.spawn_keys);
    reloaded.transient = std::move(match.transient);
    reloaded.unported = std::move(match.unported);
    reloaded.deviations = std::move(match.deviations);
    reloaded.wormhead_rules = match.wormhead_rules;
    reloaded.simultaneous_turns = snapshot.simultaneous_turns;
    // What pointed at the old entities: the new ones are not in them.
    reloaded.transient.collision_cache = {};
    reloaded.transient.mines.clear();
    reloaded.transient.fires.clear();
    reloaded.transient.drowning_worms += built.drowning_worms - gone.drowning_worms;
    reloaded.transient.crate_count += built.crates - gone.crates;
    reloaded.transient.weapon_load += built.weapon_load - gone.weapon_load;
    match = std::move(reloaded);
    count_active_teams(match);
    match.transient.camera_focus.level = ALL_FOCUS_REASONS;
    return std::nullopt;
}

void rewind(MatchState& match, const MatchState& snapshot) {
    const TurnSync sync = match.transient.sync;
    ReplayLog log = std::move(match.transient.replay_log);
    Unported unported = std::move(match.unported);
    Deviations deviations = std::move(match.deviations);
    match = snapshot;
    match.transient.sync = sync;
    match.transient.replay_log = std::move(log);
    match.unported = std::move(unported);
    match.deviations = std::move(deviations);
    match.transient.camera_focus.level = ALL_FOCUS_REASONS;
}

void restart_reloaded_sounds(MatchState& match, MatchObserver* observer) {
    const ObjectId root = match.objects.root();
    if (root == NO_OBJECT) {
        return;
    }

    MatchStage stage(match.objects, match, observer);
    restart_after_children(stage, match, root);
}

}  // namespace wh::sim
