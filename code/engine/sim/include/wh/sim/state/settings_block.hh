// SPDX-License-Identifier: GPL-3.0-or-later
// The match settings block, 0xDC00 bytes, in the layout the recordings carry
// it in. The pre-match steps write it, the construction reads it, and the game
// compares it byte for byte. A field is named where the game's use of it is
// known, with the width and signedness the game reads it at (the comment says
// so where that is not a plain read of the field's type); the bytes nothing
// reads are unused_<n> runs. Every field sits at its natural alignment, so the
// struct has no padding and is the block's bytes.
#pragma once

#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/alliance_row.hh>
#include <wh/sim/state/participant.hh>
#include <wh/sim/state/roster_record.hh>
#include <wh/sim/state/settings.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace wh::sim {

// What the start places on its spawn keys: mines, oil drums, or
// both by turns, as any other value does too.
enum class PlacedObjects : std::uint8_t {
    MINES,
    DRUMS,
    BOTH,
};

// A map descriptor's kind (its first dword, compared signed):
// above 0 a theme file's type, from 0 down a seed, with a name for NAMED and
// a number for a mission's or training's map (NUMBER_3, NUMBER_4). Any other
// value is kept as it is.
enum class MapKind : std::int32_t {
    NUMBER_4 = -4,
    NUMBER_3 = -3,
    NAMED = -2,
    SEEDED = -1,
};

[[nodiscard]] constexpr bool theme_file(MapKind kind) { return std::to_underlying(kind) > 0; }

[[nodiscard]] constexpr bool numbered_map(MapKind kind) {
    return kind == MapKind::NUMBER_3 || kind == MapKind::NUMBER_4;
}

struct SettingsBlock {
    // How many participant records follow, read unsigned; the bound
    // of the participants' traits' loop. The match's teams and scheme setup
    // copies it from the front end's count.
    std::uint8_t participant_count = 0;
    std::array<std::uint8_t, 3> unused_1{};
    std::array<Participant, 13> participants{};
    // The player slot each participant came from, a dword
    // store; no match code reads it.
    std::array<std::int32_t, 13> participant_slots{};
    // Set when the first participant's version record allows it
    // and cleared by any later record that does not; read as a byte.
    std::uint8_t standard_participants = 0;
    // Launch flags the front ends test;
    // the team flags' last pass writes them.
    std::array<std::uint8_t, 2> launch_flags{};
    // While set, the weapon-drop flags are left out of the stream.
    std::uint8_t weapon_drop_flags_hidden = 0;
    std::uint8_t team_count = 0;
    std::array<std::uint8_t, 3> unused_2{};
    std::array<RosterRecord, 6> roster{};
    // The team selector each roster record came from.
    std::array<std::int32_t, 6> roster_selectors{};
    std::uint16_t event_queue_count = 0;
    std::uint16_t setup_queue_count = 0;
    // The missions' event and setup queues, which the match does not read.
    std::array<std::uint8_t, 0x8600> mission_queues{};
    std::uint8_t alliance_count = 0;
    std::uint8_t unused_3 = 0;
    std::array<AllianceRow, 6> alliances{};
    std::int8_t first_alliance = 0;  // the alliance before the first turn's
    std::uint8_t unused_4 = 0;
    // The match seed (the dword store), which
    // the match's reset gives the match's generators.
    std::uint32_t match_seed = 0;
    std::int32_t logic_version = 0;

    // The scheme as the scheme's expansion and
    // the version overrides expand it; settings.hh says what each
    // field does in the match.
    std::int16_t max_wind = 0;  // read signed
    std::uint8_t fixed_wind = 0;
    std::uint8_t unused_5 = 0;
    std::int32_t entity_friction = 0;
    std::uint8_t friction_percent = 0;
    std::uint8_t friction_from_percent = 0;
    std::array<std::uint8_t, 2> unused_6{};
    // In seconds (the scheme's expansion writes 150 each): what a network
    // match waits on a peer (the team's turn reset reads them unsigned).
    std::uint16_t start_wait_seconds = 0;
    std::uint16_t lag_wait_seconds = 0;
    // The weapons' parameters, as the scheme's expansion writes them; the
    // weapon table copies them into the weapon definitions (as unsigned and
    // signed bytes and unsigned words), and makes the divisors at 0xF2 and
    // 0x138 in it at least 1 in place.
    std::array<std::uint8_t, 0x198> weapon_parameters{};
    // The worms are placed by hand (read unsigned, then stored as a dword).
    std::uint8_t worm_placement = 0;
    WormSelect worm_select = WormSelect::IN_ORDER;
    std::uint8_t fall_damage = 0;
    // The turn clock's top texts sit 10 pixels lower and its phase
    // readout shows.
    std::uint8_t hud_lowered = 0;
    // The turn clock shows the sudden-death clock.
    std::uint8_t sudden_death_clock = 0;
    // Some mines are duds (the scheme's byte 0x13).
    std::uint8_t dud_mines = 0;
    std::uint16_t replay_damage = 0;
    std::uint8_t replay_kills = 0;
    std::uint8_t min_retreat_seconds = 0;
    std::uint8_t retreat_seconds = 0;
    std::uint8_t unused_7 = 0;
    // The round's length in seconds; the manager starts the round
    // clock from it (an unsigned word, times 1000).
    std::uint16_t round_seconds = 0;
    std::uint16_t turn_seconds = 0;
    // The placed mines' fuse in seconds; negative draws one (the
    // scheme's byte 0x12).
    std::int8_t placed_mine_fuse = 0;
    // Mines or oil drums placed at the start.
    std::uint8_t placed_objects = 0;
    // What is placed.
    PlacedObjects placed_object_kind = PlacedObjects::MINES;
    // The spawn keys are taken in order instead of drawn: a team
    // whose alliance is odd takes the last, the others the first.
    std::uint8_t spawn_keys_in_order = 0;
    // The chances of a weapon, a health and a utility crate,
    // in percent. The setup's last pass cuts them to 100 in total, in
    // place.
    std::uint8_t crate_weapon_percent = 0;
    std::uint8_t crate_health_percent = 0;
    std::uint8_t crate_utility_percent = 0;
    std::uint8_t crate_health = 0;
    // While clear, the super weapons are not available.
    std::uint8_t super_weapons_available = 0;
    std::uint8_t water_rise_per_turn = 0;
    // A signed word, compared signed.
    std::int16_t sudden_death_health_drop = 0;
    std::uint8_t worm_select_until_sudden_death = 0;
    std::uint8_t no_team_draw_after_delay = 0;
    std::uint8_t sudden_death_ends_round = 0;
    std::uint8_t timer_waits_for_worm = 0;
    std::uint8_t hurt_keeps_turn = 0;
    std::uint8_t round_ends_with_turn = 0;
    std::uint8_t shots_keep_turn = 0;
    // What the Escape menu leaves out: the draw, the
    // forced sudden death, and the title with the teams' wins. The
    // launches clear them and a mission sets them.
    std::uint8_t menu_without_draw = 0;
    std::uint8_t menu_without_sudden_death = 0;
    std::uint8_t menu_without_wins = 0;
    std::uint8_t fall_damage_shown_whole = 0;
    // The map has an indestructible border; the map stage stores it
    // and the map border paints it. Settings calls it roof_without_border
    // after its physics use.
    std::uint8_t indestructible_border = 0;
    // Explosions leave the landscape whole, and the Donkey is
    // not available.
    std::uint8_t indestructible_terrain = 0;
    std::uint8_t last_worm_leaves_weapons = 0;
    std::uint8_t ready_seconds = 0;
    // The rounds to win; the Escape menu's title shows it
    // (GAME_ROUNDS_TO_WIN).
    std::uint8_t rounds_to_win = 0;
    // How far from the worm, in pixels across plus down, a girder may
    // go; 0 for anywhere.
    std::uint16_t girder_reach = 0;
    std::uint8_t worm_push_percent = 0;
    std::uint8_t hit_particles = 0;
    std::uint8_t unused_8 = 0;
    // This, score_spending_blocked and particle_event_variant are copied into
    // the match's data in that crossed order.
    std::uint8_t drop_excludes_super_sheep = 0;
    // The participant rule withholds the Super Sheep rather than the
    // Aqua Sheep.
    std::uint8_t withholds_super_sheep = 0;
    std::uint8_t particle_event_variant = 0;
    std::uint8_t score_spending_blocked = 0;
    // From logic 42 a weapon the scheme leaves undefined on a bordered
    // map is cleared rather than removed.
    std::uint8_t undefined_weapons_cleared = 0;
    // How the teams of an alliance stock its weapons
    // (the alliances' weapon rows, compared signed): below 0 each
    // team starts the row afresh, 0 only the first team adds the scheme's
    // ammunition, above 0 each team adds it.
    // The version overrides give -1 below logic 14, 1 to 17, 0
    // from 18.
    std::int8_t teams_stock_alliance = 0;
    std::uint8_t hit_refreshes_fall_damage = 0;
    Phasing friendly_phasing = Phasing::NONE;
    Phasing enemy_phasing = Phasing::NONE;
    std::uint8_t aim_wraps = 0;
    // Copied to the worm, which compares it signed.
    std::int8_t aim_snap_after_shot = 0;
    std::uint8_t charge_falls_back = 0;
    std::uint8_t worm_choice_keeps_wait = 0;
    std::uint8_t worm_select_after_moving = 0;
    // What the match's worm control rules start from (a byte).
    std::uint8_t control_rules = 0;
    SuperWeapons super_weapons = SuperWeapons::OFF;
    std::int8_t impact_slide_threshold = 0;
    std::uint8_t impact_on_floor = 0;
    SkimPolicy skim_policy = SkimPolicy::TUMBLES;
    std::uint16_t crate_limit = 0;
    // The chance of the fourth crate kind, in percent; the setup's last
    // pass gives it what the other three leave unless
    // crate_other_percent_kept keeps it.
    std::uint8_t crate_other_percent = 0;
    std::uint8_t crate_other_percent_kept = 0;
    std::uint8_t rope_aim_unlimited = 0;
    // A burst of placed weapons dropped from a rope or the air may go
    // past the turn's shot limit.
    std::uint8_t drops_past_shot_limit = 0;
    std::uint8_t jet_pack_release_stands = 0;
    std::uint8_t aim_limits_off = 0;
    // Read as a byte; the scheme's expansion stores it with walk_pause as one
    // word.
    std::uint8_t bounce_probe = 0;
    std::int8_t walk_pause = 0;
    // A byte read; a word store with projectiles_start_awake.
    RoofMode roof_mode = RoofMode::NONE;
    std::uint8_t projectiles_start_awake = 0;
    // Only tested against 0, so its sign is not decided; signed as
    // wh-sim has always read it.
    std::int8_t terrain_overlap_phasing = 0;
    std::array<std::uint8_t, 3> unused_9{};
    std::int32_t max_speed = 0;  // a signed clamp
    std::int32_t max_rope_speed = 0;  // a signed clamp
    // The most a worm on the jet pack moves a frame each way, raw
    // 16.16; 0 for no limit (a byte written, a dword read).
    std::uint32_t jet_pack_speed_limit = 0;
    // The Pneumatic Drill's push carries the worm's own speed across
    // (a byte the drill's frame reads).
    std::uint8_t drill_push_carries_speed = 0;
    std::array<std::uint8_t, 3> unused_10{};
    // The frame-time scale the hashed record ends with from logic
    // version 497 (a dword read).
    std::int32_t frame_time_scale = 0;
    // The girder's cursor keeps 8 pixels inside a bordered map and
    // within the girder's reach of the worm; the logic version's
    // compatibility modes set it from version 39.
    std::uint8_t girder_cursor_kept_close = 0;
    std::array<std::uint8_t, 3> unused_11{};
    // How many mines the match keeps; a new one past it takes the
    // place of the oldest, which goes (dword).
    std::uint32_t max_mines = 0;
    // How many fires the match keeps; a new one past it takes the
    // place of the oldest, which goes out (a dword).
    std::uint32_t max_fires = 0;
    // What a lasting fire's heat loses at each turn's end (a
    // dword).
    std::int32_t fire_turn_cooling = 0;
    // A lasting fire's heat loses its cooling this many times over
    // for each thing it burns (a byte).
    std::uint8_t fire_burn_cooling = 0;
    // How many of the names show: the worms' tags change at 1 and the team
    // panel shows none from 2.
    std::int8_t name_hiding = 0;
    // A girder may go where the landscape or an object already
    // is.
    std::uint8_t girders_overlap = 0;
    std::uint8_t explosions_push_projectiles = 0;
    // A dropped crate's weapon is drawn only when it is taken or
    // seen.
    std::uint8_t hidden_crates = 0;
    // With win condition 1, a placed mine's random fuse is drawn
    // when it is set off instead of at the start.
    std::uint8_t late_mine_fuse = 0;
    // The Earthquake, the Nuclear Bomb and Armageddon stay available
    // while shots_keep_turn is set.
    std::uint8_t world_weapons_kept = 0;
    std::uint8_t retreat_on_timeout = 0;
    CureScope cure_scope = CureScope::TAKER;
    std::uint8_t weapon_options = 0;  // bits
    std::uint8_t wind_bias = 0;
    std::uint8_t unused_12 = 0;
    // Read as a dword; the version overrides store
    // only its low word.
    std::int32_t gravity = 0;
    std::uint8_t round_time_exact = 0;
    std::uint8_t utilities_stack = 0;
    // The Damage x2, the Crate Spy, the Double Time and the Crate
    // Shower act as they are taken from a crate.
    std::uint8_t instant_utilities = 0;
    std::uint8_t utility_turn_limit = 0;
    // The pixel-bug emulation, set when a build 165 recording
    // plays.
    std::uint8_t pixel_bug = 0;
    std::int8_t emulation_bucket = 0;
    // The bucket's logic version was taken from the scheme.
    std::uint8_t version_from_scheme = 0;
    std::uint8_t early_emulation = 0;
    // Read as a dword; stored as a byte.
    std::int32_t bounce = 0;
    std::uint32_t air_drag = 0;  // 0x10000 - it
    // Read as a byte, though the overrides store and add to
    // it as a dword.
    std::uint8_t air_drag_on_worms = 0;
    std::array<std::uint8_t, 3> unused_13{};
    std::uint32_t wind_push = 0;
    std::uint8_t wind_push_on_worms = 0;
    WindDelivery wind_delivery = WindDelivery::NONE;
    // At the radial field's centre the field counts as
    // pushing.
    std::uint8_t centre_pushes = 0;
    std::uint8_t unused_14 = 0;
    // The gravity of the scheme's wind field.
    std::int32_t field_gravity = 0;
    std::uint8_t drops_after_shot = 0;
    std::uint8_t periodic_weapon_drops = 0;
    std::uint8_t capture_idle_position = 0;
    // Every weapon stays the worm's weapon for its next turn.
    std::uint8_t weapons_kept = 0;
    // Read as a byte everywhere; the overrides store a dword.
    std::uint8_t long_fuses = 0;
    // Between turns every worm's aim goes back to level, once (the
    // scheme's RubberWorm anti-lock aim).
    std::uint8_t anti_lock_aim = 0;
    // The round rules the scheme's extended options pick, plus 1; 0 for
    // none (compat_overrides.cc).
    std::uint8_t round_rules = 0;
    std::uint8_t unused_15 = 0;
    WinCondition win_condition{};
    std::array<std::uint8_t, 4> unused_16{};

    // The worker clears the block up to here; what follows is the
    // process's, or the worker's own stores.
    std::int8_t local_player = 0;  // read signed; 12 in playback
    std::int8_t local_participant = 0;
    // The host's own stores, which the match does not read
    // (settings_field.cc).
    std::array<std::uint8_t, 2> unused_17{};
    std::array<std::uint8_t, 0x84> streams_path{};  // the game folder's path
    std::array<std::uint8_t, 0x40> music_picks{};   // a random track for each
    // This machine's own options and the land.dat path.
    std::array<std::uint8_t, 0x38> host_options{};
    // The map descriptor's kind.
    MapKind map_descriptor_kind{};
    std::uint32_t map_seed = 0;  // the descriptor's second dword
    // For NAMED the map's name, up to 32 bytes and a terminator; for
    // NUMBER_3 and NUMBER_4 the map's number in its first four bytes; see
    // map_number.
    std::array<std::uint8_t, 0x21> map_name{};
    // A seeded map's settings argument's low byte, or whether a named map is
    // a cavern.
    std::uint8_t map_flag = 0;
    std::array<std::uint8_t, 2> unused_18{};
    std::uint8_t plays_recording = 0;  // the worker stores 1; Settings::plays_recording
    std::uint8_t records_game = 0;
    std::uint8_t recorded_online = 0;  // Settings::recorded_online
    std::uint8_t recorded_online_copy = 0;  // read signed
    std::uint8_t peers = 0;
    std::array<std::uint8_t, 3> unused_19{};
    std::uint32_t container_format = 0;
    std::uint32_t header_format = 0;
    // The recording's build, -1 below header format 16; compared
    // signed, though twice unsigned.
    std::int32_t build = 0;
    std::uint32_t header_value = 0;  // a dword the worker stores from the header
    std::array<std::uint8_t, 0xE0> playback_path{};  // the /play argument

    friend bool operator==(const SettingsBlock&, const SettingsBlock&) = default;
};

static_assert(sizeof(SettingsBlock) == 0xDC00);
static_assert(StreamBlock<SettingsBlock>);
static_assert(offsetof(SettingsBlock, participant_count) == 0x0000);
static_assert(offsetof(SettingsBlock, participants) == 0x0004);
static_assert(offsetof(SettingsBlock, participant_slots) == 0x0414);
static_assert(offsetof(SettingsBlock, standard_participants) == 0x0448);
static_assert(offsetof(SettingsBlock, launch_flags) == 0x0449);
static_assert(offsetof(SettingsBlock, weapon_drop_flags_hidden) == 0x044B);
static_assert(offsetof(SettingsBlock, team_count) == 0x044C);
static_assert(offsetof(SettingsBlock, roster) == 0x0450);
static_assert(offsetof(SettingsBlock, roster_selectors) == 0x4AA0);
static_assert(offsetof(SettingsBlock, event_queue_count) == 0x4AB8);
static_assert(offsetof(SettingsBlock, setup_queue_count) == 0x4ABA);
static_assert(offsetof(SettingsBlock, alliance_count) == 0xD0BC);
static_assert(offsetof(SettingsBlock, alliances) == 0xD0BE);
static_assert(offsetof(SettingsBlock, first_alliance) == 0xD772);
static_assert(offsetof(SettingsBlock, match_seed) == 0xD774);
static_assert(offsetof(SettingsBlock, logic_version) == 0xD778);
static_assert(offsetof(SettingsBlock, max_wind) == 0xD77C);
static_assert(offsetof(SettingsBlock, fixed_wind) == 0xD77E);
static_assert(offsetof(SettingsBlock, entity_friction) == 0xD780);
static_assert(offsetof(SettingsBlock, friction_percent) == 0xD784);
static_assert(offsetof(SettingsBlock, friction_from_percent) == 0xD785);
static_assert(offsetof(SettingsBlock, start_wait_seconds) == 0xD788);
static_assert(offsetof(SettingsBlock, lag_wait_seconds) == 0xD78A);
static_assert(offsetof(SettingsBlock, weapon_parameters) == 0xD78C);
static_assert(offsetof(SettingsBlock, worm_placement) == 0xD924);
static_assert(offsetof(SettingsBlock, worm_select) == 0xD925);
static_assert(offsetof(SettingsBlock, fall_damage) == 0xD926);
static_assert(offsetof(SettingsBlock, hud_lowered) == 0xD927);
static_assert(offsetof(SettingsBlock, sudden_death_clock) == 0xD928);
static_assert(offsetof(SettingsBlock, replay_damage) == 0xD92A);
static_assert(offsetof(SettingsBlock, replay_kills) == 0xD92C);
static_assert(offsetof(SettingsBlock, min_retreat_seconds) == 0xD92D);
static_assert(offsetof(SettingsBlock, retreat_seconds) == 0xD92E);
static_assert(offsetof(SettingsBlock, round_seconds) == 0xD930);
static_assert(offsetof(SettingsBlock, turn_seconds) == 0xD932);
static_assert(offsetof(SettingsBlock, dud_mines) == 0xD929);
static_assert(offsetof(SettingsBlock, placed_mine_fuse) == 0xD934);
static_assert(offsetof(SettingsBlock, placed_objects) == 0xD935);
static_assert(offsetof(SettingsBlock, placed_object_kind) == 0xD936);
static_assert(offsetof(SettingsBlock, spawn_keys_in_order) == 0xD937);
static_assert(offsetof(SettingsBlock, crate_weapon_percent) == 0xD938);
static_assert(offsetof(SettingsBlock, crate_health_percent) == 0xD939);
static_assert(offsetof(SettingsBlock, crate_utility_percent) == 0xD93A);
static_assert(offsetof(SettingsBlock, crate_health) == 0xD93B);
static_assert(offsetof(SettingsBlock, super_weapons_available) == 0xD93C);
static_assert(offsetof(SettingsBlock, water_rise_per_turn) == 0xD93D);
static_assert(offsetof(SettingsBlock, sudden_death_health_drop) == 0xD93E);
static_assert(offsetof(SettingsBlock, worm_select_until_sudden_death) == 0xD940);
static_assert(offsetof(SettingsBlock, no_team_draw_after_delay) == 0xD941);
static_assert(offsetof(SettingsBlock, sudden_death_ends_round) == 0xD942);
static_assert(offsetof(SettingsBlock, timer_waits_for_worm) == 0xD943);
static_assert(offsetof(SettingsBlock, hurt_keeps_turn) == 0xD944);
static_assert(offsetof(SettingsBlock, round_ends_with_turn) == 0xD945);
static_assert(offsetof(SettingsBlock, shots_keep_turn) == 0xD946);
static_assert(offsetof(SettingsBlock, menu_without_draw) == 0xD947);
static_assert(offsetof(SettingsBlock, menu_without_sudden_death) == 0xD948);
static_assert(offsetof(SettingsBlock, menu_without_wins) == 0xD949);
static_assert(offsetof(SettingsBlock, fall_damage_shown_whole) == 0xD94A);
static_assert(offsetof(SettingsBlock, indestructible_border) == 0xD94B);
static_assert(offsetof(SettingsBlock, indestructible_terrain) == 0xD94C);
static_assert(offsetof(SettingsBlock, last_worm_leaves_weapons) == 0xD94D);
static_assert(offsetof(SettingsBlock, ready_seconds) == 0xD94E);
static_assert(offsetof(SettingsBlock, rounds_to_win) == 0xD94F);
static_assert(offsetof(SettingsBlock, girder_reach) == 0xD950);
static_assert(offsetof(SettingsBlock, worm_push_percent) == 0xD952);
static_assert(offsetof(SettingsBlock, hit_particles) == 0xD953);
static_assert(offsetof(SettingsBlock, drop_excludes_super_sheep) == 0xD955);
static_assert(offsetof(SettingsBlock, withholds_super_sheep) == 0xD956);
static_assert(offsetof(SettingsBlock, particle_event_variant) == 0xD957);
static_assert(offsetof(SettingsBlock, score_spending_blocked) == 0xD958);
static_assert(offsetof(SettingsBlock, undefined_weapons_cleared) == 0xD959);
static_assert(offsetof(SettingsBlock, teams_stock_alliance) == 0xD95A);
static_assert(offsetof(SettingsBlock, hit_refreshes_fall_damage) == 0xD95B);
static_assert(offsetof(SettingsBlock, friendly_phasing) == 0xD95C);
static_assert(offsetof(SettingsBlock, enemy_phasing) == 0xD95D);
static_assert(offsetof(SettingsBlock, aim_wraps) == 0xD95E);
static_assert(offsetof(SettingsBlock, aim_snap_after_shot) == 0xD95F);
static_assert(offsetof(SettingsBlock, charge_falls_back) == 0xD960);
static_assert(offsetof(SettingsBlock, worm_choice_keeps_wait) == 0xD961);
static_assert(offsetof(SettingsBlock, worm_select_after_moving) == 0xD962);
static_assert(offsetof(SettingsBlock, control_rules) == 0xD963);
static_assert(offsetof(SettingsBlock, super_weapons) == 0xD964);
static_assert(offsetof(SettingsBlock, impact_slide_threshold) == 0xD965);
static_assert(offsetof(SettingsBlock, impact_on_floor) == 0xD966);
static_assert(offsetof(SettingsBlock, skim_policy) == 0xD967);
static_assert(offsetof(SettingsBlock, crate_limit) == 0xD968);
static_assert(offsetof(SettingsBlock, crate_other_percent) == 0xD96A);
static_assert(offsetof(SettingsBlock, crate_other_percent_kept) == 0xD96B);
static_assert(offsetof(SettingsBlock, jet_pack_release_stands) == 0xD96E);
static_assert(offsetof(SettingsBlock, aim_limits_off) == 0xD96F);
static_assert(offsetof(SettingsBlock, bounce_probe) == 0xD970);
static_assert(offsetof(SettingsBlock, walk_pause) == 0xD971);
static_assert(offsetof(SettingsBlock, roof_mode) == 0xD972);
static_assert(offsetof(SettingsBlock, projectiles_start_awake) == 0xD973);
static_assert(offsetof(SettingsBlock, terrain_overlap_phasing) == 0xD974);
static_assert(offsetof(SettingsBlock, max_speed) == 0xD978);
static_assert(offsetof(SettingsBlock, max_rope_speed) == 0xD97C);
static_assert(offsetof(SettingsBlock, drill_push_carries_speed) == 0xD984);
static_assert(offsetof(SettingsBlock, frame_time_scale) == 0xD988);
static_assert(offsetof(SettingsBlock, girder_cursor_kept_close) == 0xD98C);
static_assert(offsetof(SettingsBlock, name_hiding) == 0xD99D);
static_assert(offsetof(SettingsBlock, girders_overlap) == 0xD99E);
static_assert(offsetof(SettingsBlock, explosions_push_projectiles) == 0xD99F);
static_assert(offsetof(SettingsBlock, hidden_crates) == 0xD9A0);
static_assert(offsetof(SettingsBlock, world_weapons_kept) == 0xD9A2);
static_assert(offsetof(SettingsBlock, instant_utilities) == 0xD9AE);
static_assert(offsetof(SettingsBlock, retreat_on_timeout) == 0xD9A3);
static_assert(offsetof(SettingsBlock, cure_scope) == 0xD9A4);
static_assert(offsetof(SettingsBlock, weapon_options) == 0xD9A5);
static_assert(offsetof(SettingsBlock, wind_bias) == 0xD9A6);
static_assert(offsetof(SettingsBlock, gravity) == 0xD9A8);
static_assert(offsetof(SettingsBlock, round_time_exact) == 0xD9AC);
static_assert(offsetof(SettingsBlock, utilities_stack) == 0xD9AD);
static_assert(offsetof(SettingsBlock, utility_turn_limit) == 0xD9AF);
static_assert(offsetof(SettingsBlock, emulation_bucket) == 0xD9B1);
static_assert(offsetof(SettingsBlock, early_emulation) == 0xD9B3);
static_assert(offsetof(SettingsBlock, bounce) == 0xD9B4);
static_assert(offsetof(SettingsBlock, air_drag) == 0xD9B8);
static_assert(offsetof(SettingsBlock, air_drag_on_worms) == 0xD9BC);
static_assert(offsetof(SettingsBlock, wind_push) == 0xD9C0);
static_assert(offsetof(SettingsBlock, wind_push_on_worms) == 0xD9C4);
static_assert(offsetof(SettingsBlock, wind_delivery) == 0xD9C5);
static_assert(offsetof(SettingsBlock, centre_pushes) == 0xD9C6);
static_assert(offsetof(SettingsBlock, field_gravity) == 0xD9C8);
static_assert(offsetof(SettingsBlock, drops_after_shot) == 0xD9CC);
static_assert(offsetof(SettingsBlock, periodic_weapon_drops) == 0xD9CD);
static_assert(offsetof(SettingsBlock, capture_idle_position) == 0xD9CE);
static_assert(offsetof(SettingsBlock, weapons_kept) == 0xD9CF);
static_assert(offsetof(SettingsBlock, long_fuses) == 0xD9D0);
static_assert(offsetof(SettingsBlock, anti_lock_aim) == 0xD9D1);
static_assert(offsetof(SettingsBlock, win_condition) == 0xD9D4);
static_assert(offsetof(SettingsBlock, local_player) == 0xD9DC);
static_assert(offsetof(SettingsBlock, local_participant) == 0xD9DD);
static_assert(offsetof(SettingsBlock, streams_path) == 0xD9E0);
static_assert(offsetof(SettingsBlock, music_picks) == 0xDA64);
static_assert(offsetof(SettingsBlock, host_options) == 0xDAA4);
static_assert(offsetof(SettingsBlock, map_descriptor_kind) == 0xDADC);
static_assert(offsetof(SettingsBlock, map_seed) == 0xDAE0);
static_assert(offsetof(SettingsBlock, map_name) == 0xDAE4);
static_assert(offsetof(SettingsBlock, map_flag) == 0xDB05);
static_assert(offsetof(SettingsBlock, plays_recording) == 0xDB08);
static_assert(offsetof(SettingsBlock, records_game) == 0xDB09);
static_assert(offsetof(SettingsBlock, recorded_online) == 0xDB0A);
static_assert(offsetof(SettingsBlock, recorded_online_copy) == 0xDB0B);
static_assert(offsetof(SettingsBlock, peers) == 0xDB0C);
static_assert(offsetof(SettingsBlock, container_format) == 0xDB10);
static_assert(offsetof(SettingsBlock, header_format) == 0xDB14);
static_assert(offsetof(SettingsBlock, build) == 0xDB18);
static_assert(offsetof(SettingsBlock, header_value) == 0xDB1C);
static_assert(offsetof(SettingsBlock, playback_path) == 0xDB20);

// The block from its bytes, and back: bytes_of(settings_block_of(b)) == b.
[[nodiscard]] SettingsBlock settings_block_of(std::span<const std::uint8_t, sizeof(SettingsBlock)> bytes);
[[nodiscard]] std::array<std::uint8_t, sizeof(SettingsBlock)> bytes_of(const SettingsBlock& block);

// The settings the simulation reads, from the block's fields.
[[nodiscard]] Settings settings_of(const SettingsBlock& block);

// The map's number for descriptor kinds -3 and -4: the first four bytes of
// map_name, little-endian (the dword store).
[[nodiscard]] std::int32_t map_number(const SettingsBlock& block);

}  // namespace wh::sim
