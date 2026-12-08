// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/finalize.hh>

#include <manager/standings.hh>
#include <match/camera.hh>
#include <match/presence.hh>
#include <setup/match_bags.hh>
#include <teams/team_roster_build.hh>

#include <wh/sim/setup/map_border.hh>
#include <wh/sim/setup/participant_rules.hh>
#include <wh/sim/setup/weapon_table.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace wh::sim::setup {

namespace {

// 16.16 of a pixel count, wrapping as WA.exe's shift by 16 does.
constexpr std::int32_t fixed_of(std::int32_t pixels) { return math::Fixed::from_int(pixels).raw(); }

// Every slot free, from logic 60 1024 of them,
// 256 before; the slot-to-handle table is left as it is.
void init_handles(HandleRegistry& handles, Rules rules) {
    const auto capacity = static_cast<std::uint32_t>(rules.big_handle_registry() ? HANDLE_SLOTS : SMALL_REGISTRY_SLOTS);
    for (std::uint32_t slot = 0; slot < capacity; ++slot) {
        handles.handle_to_slot[slot] = 0xFFFFFFFF;
        handles.free_slots[slot] = slot;
    }

    handles.free_slot_count = capacity;
    handles.next_handle = 0;
    handles.capacity = capacity;
}

// Block I: the playable region, a bordered map's two pixels in below logic
// -1, an open map's reaching 2046 pixels past its sides and above it; how far
// from the middle a projectile may fly, and how high a rain of projectiles
// starts.
void set_map_bounds(const SettingsBlock& settings, MatchSetup& setup) {
    if (setup.has_border) {
        const std::int32_t inset = Rules{settings.logic_version}.border_not_inset() ? 0 : 0x20000;
        setup.map_left = math::Fixed::from_raw(inset);
        setup.map_top = math::Fixed::from_raw(0x20000);
        setup.map_right = math::Fixed::from_raw(fixed_of(setup.map_width) - inset);
    } else {
        constexpr auto OPEN_EDGE = static_cast<std::int32_t>(0xF8020000);
        setup.map_left = math::Fixed::from_raw(OPEN_EDGE);
        setup.map_top = math::Fixed::from_raw(OPEN_EDGE);
        setup.map_right = math::Fixed::from_raw(fixed_of(setup.map_width + 2046));
    }

    // Before the rules follow the map, the standard map's 12500 (1920 + 10580).
    const bool by_map = Rules{settings.logic_version}.projectile_limits_by_map();
    setup.side_limit = by_map ? setup.map_width + 10580 : 12500;
    setup.rain_height = by_map ? 696 : setup.map_height;
}

// How the worms are placed: by hand when the scheme says so, and on the
// spawn keys whatever their number when a team has no player (the roster's
// player byte compared signed).
void set_worm_placement(const SettingsBlock& settings, MatchSetup& setup) {
    setup.worm_placement = static_cast<PlacementRule>(settings.worm_placement);

    for (std::size_t team = 0; team < settings.team_count; ++team) {
        if (settings.roster[team].player < 0) {
            setup.worm_placement = PlacementRule::SPAWN_KEYS_ONLY;
            return;
        }
    }
}

// The water's surface: (100 - the land's water percent) of the map's height,
// a signed divide after a wrapping multiply, kept from going negative from
// logic 378.
std::int32_t water_level(const SettingsBlock& settings, const MatchSetup& setup) {
    const auto above = static_cast<std::int32_t>(100u - setup.water_bottom_percent);
    const auto product =
        static_cast<std::int32_t>(static_cast<std::uint32_t>(above) * static_cast<std::uint32_t>(setup.map_height));
    const std::int32_t level = product / 100;
    return level < 0 && Rules{settings.logic_version}.water_level_floored() ? 0 : level;
}

// The lowest a worm may be placed: the camera's floor, 160 pixels below
// the water but no higher than 768 pixels under the map's top, saturated
// from logic 287; then its signed whole part plus 40.
std::int32_t lowest_spawn_y(const SettingsBlock& settings, const MatchSetup& setup, std::int32_t water) {
    const auto least = static_cast<std::int32_t>(static_cast<std::uint32_t>(setup.map_top.raw()) + 0x3000000u);
    std::int32_t floor = std::max(fixed_of(water + 160), least);
    if (Rules{settings.logic_version}.spawn_floor_capped() && (floor >> 16) + 40 >= 0x8000) {
        floor = 0x7FD70000;
    }

    return static_cast<std::int16_t>(floor >> 16) + 40;
}

// Block L after the roster: the frame block, the two generators of the random
// block from the match seed, and three scheme bytes copied in a crossed order
// (SettingsBlock::drop_excludes_super_sheep,
// SettingsBlock::score_spending_blocked,
// SettingsBlock::particle_event_variant).
void start_clocks(const SettingsBlock& settings, MatchState& match) {
    FrameBlock& frame = match.data.frame;
    RandomBlock& random = match.data.random;
    frame.unknown_1 = Rules{settings.logic_version}.frame_unknown_1_wide() ? 2048 : 1792;
    random.match_random = settings.match_seed;
    random.secondary_random = settings.match_seed;
    frame.frame = 0;
    frame.stepping = 0;
    frame.match_time_ms = 0;
    frame.turn_time_ms = 0;
    frame.physics_countdown = 0;
    match.transient.lose_control_timer = 0;
    random.quake_shake = 0;
    random.active_team = 0;
    random.event_this_turn = 0;
    frame.water_level = water_level(settings, match.setup);
    frame.lowest_spawn_y = lowest_spawn_y(settings, match.setup, frame.water_level);
    frame.most_team_health = 0;
    frame.water_level_copy = frame.water_level;
    frame.worm_select = 0;
    random.excluded_drop_kind_shift = settings.drop_excludes_super_sheep;
    random.score_spending_blocked = settings.score_spending_blocked;
    random.particle_event_variant = settings.particle_event_variant;
    frame.movement_speed = 1;
    frame.gravity_percent = 100;
    frame.turn_team = 0;
}

// The match's reset, what the simulation keeps of it: the transient counters
// cleared, the placement generator seeded with the match seed (the effects'
// generator too), the participant rules, and whether explosions leave the
// landscape whole (with SettingsBlock::indestructible_terrain), the cursor in
// the map's middle, and every player in the match.
void reset_match_state(const SettingsBlock& settings, MatchState& match) {
    MatchTransient& transient = match.transient;
    transient.replay_wanted = 0;
    transient.crate_count = 0;
    transient.placement_random = math::Lcg(settings.match_seed);
    transient.drowning_worms = 0;
    classify_participants(settings, match.setup);
    transient.announce_pending = 0;
    transient.queued_team_reaction = 0;
    transient.sudden_death_begun = 0;
    transient.cursor = {.x = half_of_pixels(match.setup.map_width), .y = half_of_pixels(match.setup.map_height)};
    match.landscape.indestructible = settings.indestructible_terrain != 0;
    // With the team's turn reset: the players' presence.
    reset_presence(match);
}

}  // namespace

void finalize_match_data(BuiltMatch& match) {
    MatchState& state = match.state;
    SettingsBlock& settings = match.settings;
    state.settings = settings_of(settings);
    init_handles(state.data.handles, Rules{settings.logic_version});
    // A new the world (0x264 bytes, 0x244 of them zeroed): its stream blocks, its
    // lists and the collision test's cache start empty.
    state.world = World{};
    state.transient.collision_cache = CollisionCache{};
    apply_map_border(settings, state.setup, state.landscape);
    set_map_bounds(settings, state.setup);
    set_worm_placement(settings, state.setup);
    state.data.random.game_state = GameState::PLAYING;

    // The weapon table's build.
    if (const auto built = build_weapon_table(settings, state); !built) {
        state.unported.note(built.error().detail);
    }

    build_team_roster(settings, state);
    start_clocks(settings, state);
    fill_starting_bags(settings, state.data.random);
    reset_match_state(settings, state);
    fill_weapon_bag(settings, state);
    // Block Q: the turn's hand-shake with the sync points cleared, then the
    // standings.
    state.transient.sync = TurnSync{};
    build_standings(state);
}

}  // namespace wh::sim::setup
