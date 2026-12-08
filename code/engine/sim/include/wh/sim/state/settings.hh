// SPDX-License-Identifier: GPL-3.0-or-later
// The match settings the simulation reads. It starts with what the state
// stream's layout depends on and grows with each module that reads the
// scheme.
#pragma once

#include <wh/sim/state/rules.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

// One team's roster record (3000 bytes per team).
struct RosterTeam {
    std::int8_t player = -1;       // +0: its player; negative for none
    std::uint8_t speech_bank = 0;  // +1: its voice; with `passive`, also its sprites (245 + it, 451 + it)
    // +2: a passive team takes no turns, says no reactions, has its own
    // sprites and sorts just above the beaten teams in the panel; its
    // alliance loses with it.
    std::uint8_t passive = 0;
    std::int8_t alliance = 0;      // +3
    std::uint32_t worm_count = 0;
    // Per worm: the alliance loses when this worm dies.
    std::array<std::uint8_t, 8> must_survive{};

    friend bool operator==(const RosterTeam&, const RosterTeam&) = default;
};

// Where a worm meets the top of the map (SettingsBlock::roof_mode): nowhere,
// within the map's width, or everywhere (any value above 1).
enum class RoofMode : std::uint8_t {
    NONE,
    MAP_WIDTH,
    EVERYWHERE,
};

// How the scheme's wind field moves entities (SettingsBlock::wind_delivery):
// not at all, by the plain forces, or from 2 by a radial field that pulls with
// the same force everywhere or, at 3, with the force over the distance.
enum class WindDelivery : std::uint8_t {
    NONE,
    PLAIN,
    RADIAL,
    RADIAL_BY_DISTANCE,
};

// What a worm that skims the water does (SettingsBlock::skim_policy): it
// tumbles, or a flung worm keeps going.
enum class SkimPolicy : std::uint8_t {
    TUMBLES,
    KEEPS_GOING,
};

// How the turn's worm is picked (SettingsBlock::worm_select): the team's next
// in order, chosen by its player, or drawn.
enum class WormSelect : std::uint8_t {
    IN_ORDER,
    CHOSEN,
    RANDOM,
};

// How far allied or enemy worms phase through the other side
// (SettingsBlock::friendly_phasing and enemy_phasing), each level with the ones
// below it: through its worms, through all its entities, and out of its
// damage's reach (its explosions, strikes, poison and mines, and the wind on
// its turn). The levels are compared in order, so a scheme's value past DAMAGE
// acts as DAMAGE.
enum class Phasing : std::uint8_t {
    NONE,
    WORMS,
    ENTITIES,
    DAMAGE,
};

// The super weapons (SettingsBlock::super_weapons): off, on, or on and also
// used as in the air.
enum class SuperWeapons : std::uint8_t {
    OFF,
    ON,
    ALSO_IN_AIR,
};

// Whom a health crate cures of poison (SettingsBlock::cure_scope, the switch
// on the scope + 1): nobody, its taker, its team or its alliance. Any other
// value cures nobody too.
enum class CureScope : std::int8_t {
    NOBODY = -1,
    TAKER = 0,
    TEAM,
    ALLIANCE,
};

// Who wins a round (SettingsBlock::win_condition): the last alliance standing,
// as in a match set up in the front end; or by the missions' rules the players
// against the computer's teams, the round ending once either side is gone, or
// the players surviving, the round ending once they are gone. Any other value
// ends the round.
enum class WinCondition : std::int32_t {
    LAST_ALLIANCE = 1,
    PLAYERS_VS_COMPUTER = 2,
    PLAYERS_SURVIVE = 3,
};

// The local player of a match played back (SettingsBlock::local_player), which
// plays no team.
inline constexpr std::int32_t SPECTATOR_PLAYER = 12;

struct Settings {
    // The logic version both sides play by (SettingsBlock::logic_version). The
    // stream layout changes at many versions; wh-sim reads and writes the
    // layout of first_stream_version and later.
    std::int32_t logic_version = 0;
    // SettingsBlock::weapon_drop_flags_hidden: while set, the weapon-drop
    // flags are left out of the stream.
    bool weapon_drop_flags_hidden = false;
    // The tracked-object table goes to the unhashed record when
    // SettingsBlock::bounce is set and the emulation bucket, signed, minus 2 is
    // 0x21 or more unsigned.
    bool tracked_objects = false;
    // SettingsBlock::timer_waits_for_worm: the turn timer waits while the
    // turn's worm still has its turn running.
    bool timer_waits_for_worm = false;
    // SettingsBlock::no_team_draw_after_delay: when the sudden-death delay runs
    // out, no random team is drawn for the next worm countdown.
    bool no_team_draw_after_delay = false;
    // SettingsBlock::menu_without_draw and
    // SettingsBlock::menu_without_sudden_death: the Escape menu offers no draw,
    // no forced sudden death.
    bool menu_without_draw = false;
    bool menu_without_sudden_death = false;

    // The scheme's extended options (WA.exe 3.8) the physics reads, each from
    // its field in the settings block.
    // SettingsBlock::fall_damage: the fall damage a worm takes, as a factor; 0
    // for none.
    std::uint8_t fall_damage = 0;
    // SettingsBlock::fall_damage_shown_whole: a worm's damage figure counts the
    // whole fall, not just the health it had left.
    bool fall_damage_shown_whole = false;
    // SettingsBlock::hit_refreshes_fall_damage: an explosion that hits a worm
    // gives it back the scheme's fall damage.
    bool hit_refreshes_fall_damage = false;
    // SettingsBlock::hit_particles: a worm an explosion hits throws 2 * (hit *
    // this / 500) + 1 particles, each drawn from the match's generator.
    std::uint8_t hit_particles = 0;
    // SettingsBlock::indestructible_border: the top of the map blocks worms on
    // maps without a border too.
    bool roof_without_border = false;
    // SettingsBlock::worm_push_percent: how much of a sliding worm's push
    // another worm takes, percent.
    std::uint8_t worm_push_percent = 0;
    // SettingsBlock::girder_reach: how far from the worm, in pixels across plus
    // down, a girder may go; 0 for anywhere.
    std::uint16_t girder_reach = 0;
    // SettingsBlock::girders_overlap: a girder may go where the landscape or an
    // object already is.
    bool girders_overlap = false;
    // SettingsBlock::girder_cursor_kept_close: the girder's cursor keeps 8
    // pixels inside a bordered map and within the girder's reach of the worm.
    bool girder_cursor_kept_close = false;
    // SettingsBlock::pixel_bug: a build 165 recording plays with the pixel bug;
    // the landscape's pixel test then asks a second mask too.
    bool pixel_bug = false;
    // SettingsBlock::friendly_phasing and enemy_phasing.
    Phasing friendly_phasing = Phasing::NONE;
    Phasing enemy_phasing = Phasing::NONE;
    // SettingsBlock::roof_mode: the top of the map blocks worms.
    RoofMode roof_mode = RoofMode::NONE;
    // SettingsBlock::terrain_overlap_phasing: an entity that overlaps the
    // landscape passes through it.
    bool terrain_overlap_phasing = false;
    // SettingsBlock::walk_pause (signed): below 0, a worm that turns back
    // pauses for a time that grows with how far it walked.
    std::int8_t walk_pause = 0;
    // SettingsBlock::max_speed: both speed axes are clamped to this after the
    // physics; 0 for no limit.
    std::int32_t max_speed = 0;
    // SettingsBlock::max_rope_speed: when nonzero, the most a worm swings on
    // its rope (a signed clamp), and a key's push on a rope's bounce happens
    // once.
    std::int32_t max_rope_speed = 0;
    // SettingsBlock::rope_aim_unlimited: the rope's aim keeps no limits when it
    // is thrown.
    bool rope_aim_unlimited = false;
    // SettingsBlock::emulation_bucket (signed): the playback's emulation
    // bucket, the older build a recording's rules are played as (the scheme's
    // expansion sets it from the version record's family); 0 plays the plain
    // rules.
    std::int8_t emulation_bucket = 0;
    // SettingsBlock::bounce: when nonzero, every hit bounces a worm by this
    // much.
    std::int32_t bounce = 0;
    // SettingsBlock::air_drag, SettingsBlock::air_drag_on_worms: air drag taken
    // off every entity's speed scale, worms only when the second is set.
    std::uint32_t air_drag = 0;
    bool air_drag_on_worms = false;
    // SettingsBlock::wind_push, SettingsBlock::wind_push_on_worms: the wind's
    // push on every entity, worms only when the second is set.
    std::uint32_t wind_push = 0;
    bool wind_push_on_worms = false;
    // SettingsBlock::wind_delivery: how the wind field moves entities.
    WindDelivery wind_delivery = WindDelivery::NONE;
    // SettingsBlock::centre_pushes: at the radial field's centre, where it has
    // no direction, the field counts as pushing rather than pulling.
    bool centre_pushes = false;
    // SettingsBlock::field_gravity: the field's gravity; with the plain forces,
    // three quarters of it, times the world's gravity, is the push a bounce
    // weighs.
    std::int32_t field_gravity = 0;
    // SettingsBlock::early_emulation: the bucket is one of the early families'
    // (3 and 4): speeds are scaled with a floor shift rather than a truncating
    // division, and several rules check it.
    bool early_emulation = false;
    // SettingsBlock::capture_idle_position: a worm remembers where it stood
    // idle and goes back there, once, instead of drowning.
    bool capture_idle_position = false;
    // SettingsBlock::replay_damage, SettingsBlock::replay_kills: the instant
    // replay follows a turn with this much damage or this many kills; below 20
    // kills, a worm skimming the water asks for one too.
    std::uint16_t replay_damage = 0;
    std::uint8_t replay_kills = 0;
    // SettingsBlock::impact_slide_threshold (signed): from 0 a worm knocked
    // fast enough flies instead of sliding.
    std::int8_t impact_slide_threshold = 0;
    // SettingsBlock::impact_on_floor: a knocked worm's state is reconsidered on
    // floor hits too.
    bool impact_on_floor = false;
    // SettingsBlock::skim_policy: what a worm that skims the water does.
    SkimPolicy skim_policy = SkimPolicy::TUMBLES;
    // SettingsBlock::bounce_probe: a falling worm that lands where it could
    // drop a pixel more goes on falling.
    bool bounce_probe = false;
    // SettingsBlock::periodic_weapon_drops: every 250 frames, while nothing
    // flies, the next team gets a weapon.
    bool periodic_weapon_drops = false;
    // SettingsBlock::weapon_options: weapon option bits; bit 1 forces three
    // weapon values each step.
    std::uint8_t weapon_options = 0;
    // SettingsBlock::entity_friction: the friction every new entity starts
    // with.
    std::int32_t entity_friction = 0;
    // SettingsBlock::friction_from_percent: a bouncing projectile's friction
    // scales the byte at SettingsBlock::friction_percent instead of
    // SettingsBlock::entity_friction.
    bool friction_from_percent = false;
    std::uint8_t friction_percent = 0;  // SettingsBlock::friction_percent
    // SettingsBlock::projectiles_start_awake: a new projectile starts awake;
    // otherwise it starts resting.
    bool projectiles_start_awake = false;
    // SettingsBlock::explosions_push_projectiles: explosions push every
    // projectile, not only those the wind moves; below logic version 78, the
    // switch for any push.
    bool explosions_push_projectiles = false;

    // Aiming and firing.
    // SettingsBlock::aim_wraps: an aim turned past straight up or down turns
    // the worm round.
    bool aim_wraps = false;
    // SettingsBlock::aim_snap_after_shot (signed): the worm keeps it from its
    // shot; from 2 or 3 its aim snaps to a quarter after the shot.
    std::int8_t aim_snap_after_shot = 0;
    // SettingsBlock::charge_falls_back: a charge that reaches full power falls
    // back to nothing before it fires.
    bool charge_falls_back = false;
    // SettingsBlock::aim_limits_off: the aim limits some weapons have are off.
    bool aim_limits_off = false;
    // SettingsBlock::long_fuses, its low byte: fuses up to 9 seconds and counts
    // up to 9 or 10.
    bool long_fuses = false;
    // SettingsBlock::anti_lock_aim: between turns every worm's aim goes back to
    // level, once.
    bool anti_lock_aim = false;

    // The roster and the turn order.
    std::uint8_t team_count = 0;      // SettingsBlock::team_count
    std::uint8_t alliance_count = 0;  // SettingsBlock::alliance_count
    std::int8_t first_alliance = 0;   // SettingsBlock::first_alliance: the alliance before the first turn's
    // Per alliance row: which of the alliance's teams, counted in roster
    // order, takes its first turn.
    std::array<std::int8_t, 6> alliance_opening_team{};
    std::array<RosterTeam, 6> roster{};
    std::int8_t local_player = 0;     // SettingsBlock::local_player: the player this machine plays

    // A network match's waits, in seconds: on a peer that has not started
    // (SettingsBlock::start_wait_seconds, command 10's countdown) and on a peer
    // that lags behind or holds its turn (SettingsBlock::lag_wait_seconds).
    std::uint16_t start_wait_seconds = 0;
    std::uint16_t lag_wait_seconds = 0;

    // The turn.
    std::uint16_t turn_seconds = 0;        // SettingsBlock::turn_seconds
    std::uint8_t retreat_seconds = 0;      // SettingsBlock::retreat_seconds
    std::uint8_t min_retreat_seconds = 0;  // SettingsBlock::min_retreat_seconds
    // SettingsBlock::retreat_on_timeout: when the turn's time runs out the worm
    // still gets its retreat.
    bool retreat_on_timeout = false;
    // SettingsBlock::shots_keep_turn: firing does not end the turn.
    bool shots_keep_turn = false;
    // SettingsBlock::hurt_keeps_turn: the turn goes on after its worm is hurt
    // or loses control.
    bool hurt_keeps_turn = false;
    // SettingsBlock::ready_seconds: seconds the team waits before its turn
    // starts; 0 for none.
    std::uint8_t ready_seconds = 0;
    // SettingsBlock::worm_select: how the turn's worm is picked; when it is
    // chosen, SettingsBlock::worm_select_until_sudden_death: not once sudden
    // death has begun; SettingsBlock::worm_select_after_moving: still after the
    // worm has moved.
    WormSelect worm_select = WormSelect::IN_ORDER;
    bool worm_select_until_sudden_death = false;
    bool worm_select_after_moving = false;
    // SettingsBlock::worm_choice_keeps_wait: choosing the turn's next worm
    // (message NEXT_WORM) does not cut a team's wait short.
    bool worm_choice_keeps_wait = false;
    // SettingsBlock::round_ends_with_turn: the round ends with the turn.
    bool round_ends_with_turn = false;
    // SettingsBlock::jet_pack_release_stands: a worm that lets go of its jet
    // pack stands where it is instead of falling.
    bool jet_pack_release_stands = false;
    // SettingsBlock::cure_scope (signed): whom a health crate cures of poison.
    CureScope cure_scope = CureScope::TAKER;
    // SettingsBlock::super_weapons: super weapons; a flung worm keeps the
    // longer retreat, and its jump key uses the weapon in hand as from a rope.
    SuperWeapons super_weapons = SuperWeapons::OFF;
    // SettingsBlock::win_condition: who wins.
    WinCondition win_condition{};

    // Sudden death.
    // SettingsBlock::round_time_exact: the round's time is kept to the
    // millisecond; otherwise each turn rounds it up to the second.
    bool round_time_exact = false;
    // SettingsBlock::sudden_death_ends_round: sudden death ends the round at
    // once (the water rises to the top) instead of raising the water each turn.
    bool sudden_death_ends_round = false;
    std::uint8_t water_rise_per_turn = 0;  // SettingsBlock::water_rise_per_turn, in pixels
    // SettingsBlock::sudden_death_health_drop: health every worm loses at each
    // turn's end in sudden death; negative: down to 1 at once when sudden death
    // begins.
    std::int16_t sudden_death_health_drop = 0;

    // Utilities and crates.
    std::int32_t gravity = 0;          // SettingsBlock::gravity: 16.16 a frame at 100 percent
    std::uint8_t utility_turn_limit = 0;  // SettingsBlock::utility_turn_limit: the most turn-time doublings a turn
    bool utilities_stack = false;  // SettingsBlock::utilities_stack: a utility counts down instead of being used up
    std::uint16_t crate_limit =
        0;  // SettingsBlock::crate_limit: the most crates on the map; also a crate shower's count
    std::uint8_t drops_after_shot = 0;  // SettingsBlock::drops_after_shot: weapon drops after a shot, 0 for one
    std::uint8_t crate_health = 0;  // SettingsBlock::crate_health: what a health crate heals
    // SettingsBlock::super_weapons_available: the super weapons are available,
    // and fall now and then as crates.
    bool super_weapons_available = false;
    // SettingsBlock::withholds_super_sheep: the Super Sheep, not the Aqua
    // Sheep, is withheld (from the participant rule and from crates).
    bool withholds_super_sheep = false;
    // SettingsBlock::hidden_crates: a crate's weapon is drawn when it is taken
    // or seen.
    bool hidden_crates = false;
    // SettingsBlock::dud_mines: a mine whose fuse runs out may be a dud (one
    // draw in six).
    bool dud_mines = false;
    // SettingsBlock::drops_past_shot_limit: a burst of placed weapons dropped
    // in flight may pass the turn's shot limit.
    bool drops_past_shot_limit = false;
    // SettingsBlock::max_mines: how many mines the match keeps at once.
    std::uint32_t max_mines = 0;
    // SettingsBlock::max_fires: how many fires the match keeps at once.
    std::uint32_t max_fires = 0;
    // SettingsBlock::fire_turn_cooling: a lasting fire's heat lost at each
    // turn's end.
    std::int32_t fire_turn_cooling = 0;
    // SettingsBlock::fire_burn_cooling: a lasting fire loses its cooling this
    // many times over for each thing it burns.
    std::uint8_t fire_burn_cooling = 0;
    // SettingsBlock::jet_pack_speed_limit: the jet pack's speed limit each way,
    // raw 16.16; 0 for none.
    std::int32_t jet_pack_speed_limit = 0;
    // SettingsBlock::drill_push_carries_speed: the Pneumatic Drill's push
    // across adds the worm's own speed.
    bool drill_push_carries_speed = false;
    // SettingsBlock::instant_utilities: some utilities act as they are taken
    // from a crate.
    bool instant_utilities = false;
    // SettingsBlock::last_worm_leaves_weapons: the last worm of an alliance to
    // die leaves a crate of its alliance's weapons instead of a gravestone.
    bool last_worm_leaves_weapons = false;

    // The wind.
    std::uint16_t max_wind = 0;  // SettingsBlock::max_wind
    bool fixed_wind = false;  // SettingsBlock::fixed_wind
    std::uint8_t wind_bias =
        0;  // SettingsBlock::wind_bias: the wind leans toward the side the turn's worm is away from

    // SettingsBlock::control_rules: the worm control rules as the scheme has
    // them (the match's own, MatchSetup::control_rules, may be one less for
    // some older peers).
    std::uint8_t control_rules = 0;

    // A played recording and its players.
    bool plays_recording = false;  // SettingsBlock::plays_recording
    bool recorded_online = false;  // SettingsBlock::recorded_online
    bool peers = false;  // SettingsBlock::peers: the match has peers (a recording: it was made with them)
    // SettingsBlock::container_format, SettingsBlock::header_format: the
    // recording's container and header formats (the engine's too while it plays
    // one).
    std::uint32_t container_format = 0;
    std::uint32_t header_format = 0;
    std::uint8_t participant_count = 0;
    // The participant this machine is, negative for none; while a recording
    // plays, the host its players' leaving elects (PlayerPresence::host).
    std::int8_t local_participant = 0;
    // Per participant record: the version it names.
    std::array<std::int32_t, 13> participant_versions{};

    // Missions.
    std::uint16_t event_queue_count = 0;
    std::uint16_t setup_queue_count = 0;

    // The rules logic_version plays by.
    [[nodiscard]] constexpr Rules rules() const noexcept { return Rules{logic_version}; }

    friend bool operator==(const Settings&, const Settings&) = default;
};

// The handle registry's slots before
// Rules::big_handle_registry.
inline constexpr std::size_t SMALL_REGISTRY_SLOTS = 256;

}  // namespace wh::sim
