// SPDX-License-Identifier: GPL-3.0-or-later
// The whole simulation state of a match: what WA.exe's instant replay
// restores when it rewinds a turn, held as values. See docs/design/sim.md.
#pragma once

#include <wh/sim/stage/object_tree.hh>
#include <wh/sim/state/air_strike.hh>
#include <wh/sim/state/arrow.hh>
#include <wh/sim/state/crate.hh>
#include <wh/sim/state/decor.hh>
#include <wh/sim/state/deviations.hh>
#include <wh/sim/state/dragon_ball.hh>
#include <wh/sim/state/event_listener.hh>
#include <wh/sim/state/fire.hh>
#include <wh/sim/state/gas_cloud.hh>
#include <wh/sim/state/gravestone.hh>
#include <wh/sim/state/immediate_shots.hh>
#include <wh/sim/state/landscape.hh>
#include <wh/sim/state/landscape_entity.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/match_data.hh>
#include <wh/sim/state/match_setup.hh>
#include <wh/sim/state/match_transient.hh>
#include <wh/sim/state/mine.hh>
#include <wh/sim/state/oil_drum.hh>
#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/settings.hh>
#include <wh/sim/state/simultaneous_turns.hh>
#include <wh/sim/state/spawn_keys.hh>
#include <wh/sim/state/strike_worm.hh>
#include <wh/sim/state/team.hh>
#include <wh/sim/state/timed_charge.hh>
#include <wh/sim/state/unported.hh>
#include <wh/sim/state/world.hh>
#include <wh/sim/state/worm.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <variant>

namespace wh::sim {

// Every kind of object the stream carries so far.
using Kind = std::variant<Manager, EventListener, Team, Worm, LandscapeEntity, Decor, Gravestone, Projectile, Crate,
                          Mine, OilDrum, Fire, Arrow, GasCloud, AirStrike, DragonBall, TimedCharge, StrikeWorm>;

// One entry of the tracked-object table the unhashed record ends with when
// the scheme turns it on: two worms by registry key and a value.
struct TrackedPair {
    std::uint16_t first_worm;
    std::uint16_t second_worm;
    std::uint32_t value;
};

inline constexpr std::size_t TRACKED_PAIR_COUNT = 50;

struct MatchState {
    Settings settings;
    MatchSetup setup;
    MatchData data{};
    World world;
    ObjectTree<Kind> objects;
    // The scheme's frame-time scale denominator: written last in the hashed
    // record, and written back into the settings by the reload.
    std::int32_t frame_time_scale = 0;
    std::optional<std::array<TrackedPair, TRACKED_PAIR_COUNT>> tracked;
    // Not in the stream: the reload keeps the landscape it has (an explosion
    // since the last sync point is undone separately).
    Landscape landscape;
    // Not in the stream either, and kept by the reload like the landscape.
    SpawnKeys spawn_keys;
    // The landscape's, outside the stream; only a live engine arms it.
    TerrainUndo terrain_undo;
    MatchTransient transient;
    // The step in progress's local input (step() sets it for the step).
    LocalInput local_input;
    Unported unported;
    // Where it went on past a fault of WA.exe's (deviations.hh).
    Deviations deviations;
    // WORMHEAD's own rules (wormhead_rules.hh): not in the stream, kept by the
    // reload, and in the checksum from the WORMHEAD logic version on.
    std::optional<WormheadRules> wormhead_rules;
    // WORMHEAD's simultaneous turn state (simultaneous_turns.hh): outside the stream as
    // well, kept by the reload, and in the checksum only under the WORMHEAD
    // active-rules predicate.
    std::optional<SimultaneousTurnState> simultaneous_turns;
    ImmediateShots immediate_shots;
    // The gate between an online Immediate match's turns (round_gate.hh): outside
    // the stream, kept by the reload, and in that match's checksum.
    RoundGate round_gate;
    // How many rises of the scheme's rising water (WormheadRisingWaterRule)
    // the match has had: outside the stream, kept by the reload, and in the
    // checksum of a match with that rule.
    std::uint32_t scheduled_rises = 0;
    // Set only while delivering a launch or an attack.
    std::uint32_t immediate_shot_in_scope = 0;
    // Set only while an object of a match that waits between its rounds is
    // handled (round_gate.hh).
    ObjectId handled_object = NO_OBJECT;
};

[[nodiscard]] constexpr bool over_network(const MatchState& match) {
    return over_network(match.setup, match.settings.plays_recording, match.settings.participant_count);
}

// Whether `match` plays by any rule of WORMHEAD's own, so that the original
// game can't play it.
[[nodiscard]] constexpr bool plays_wormhead_rules(const MatchState& match) {
    return match.settings.rules().wormhead() && match.wormhead_rules && any_rule(match.wormhead_rules.value());
}

}  // namespace wh::sim
