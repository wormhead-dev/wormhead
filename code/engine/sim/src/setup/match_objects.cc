// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/match_objects.hh>

#include <effects/decor_construct.hh>
#include <manager/event_listener_construct.hh>
#include <manager/manager_construct.hh>
#include <match/handlers.hh>
#include <objects/placed_objects.hh>
#include <teams/team_construct.hh>
#include <world/landscape_entity_construct.hh>

#include <cassert>

namespace wh::sim::setup {

namespace {

std::expected<void, SetupStop> refusal(const BuiltMatch& built) {
    const SettingsBlock& settings = built.settings;

    // The rules' legacy manager is built over a shim.
    if (Rules{settings.logic_version}.legacy_manager()) {
        return std::unexpected(
            SetupStop{.blocker = SetupBlocker::LEGACY_MANAGER, .detail = "logic version -2's derived manager"});
    }

    if (!Rules{settings.logic_version}.current_stream_layouts()) {
        return std::unexpected(SetupStop{.blocker = SetupBlocker::STREAM_LAYOUT,
                                         .detail = "a logic version older than the stream layouts wh-sim reads"});
    }

    return {};
}

}  // namespace

std::expected<void, SetupStop> construct_objects(BuiltMatch& built) {
    if (auto refused = refusal(built); !refused) {
        return refused;
    }

    MatchState& match = built.state;
    const SettingsBlock& settings = built.settings;
    assert(match.objects.size() == 0);
    assert(settings.team_count <= settings.roster.size());
    MatchStage stage(match.objects, match);

    // The manager's construction, in its order.
    const ObjectId manager = construct_manager_base(match, settings);
    construct_landscape_entity(match, manager);
    construct_projectile_listener(match, manager);
    seed_spawns(match, settings);

    if (auto teams = construct_teams(stage, manager, settings); !teams) {
        return teams;
    }

    construct_effect_listener(match, manager);
    construct_fire_listener(match, manager);

    if (!match.setup.has_border) {
        construct_decor(match, manager);
    }

    measure_team_health(match, match.objects.get<Manager>(manager));

    // The manager's construction.
    construct_manager(match, manager, settings);

    // The start state's writer ends the hashed record with the scheme's frame-time
    // scale, which the state keeps; the tracked-object table it writes to the
    // other record lives in a global that nothing fills before the
    // first turn.
    match.frame_time_scale = settings.frame_time_scale;

    if (match.settings.tracked_objects) {
        match.tracked = std::array<TrackedPair, TRACKED_PAIR_COUNT>{};
    }

    return {};
}

}  // namespace wh::sim::setup
