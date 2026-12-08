// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_construct.hh>

#include <match/handles.hh>
#include <teams/team_construct.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <worms/idle_animations.hh>
#include <worms/worm.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_placement.hh>

#include <wh/math/wrapping.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstddef>
#include <iterator>
#include <span>
#include <utility>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_add;

constexpr std::uint32_t WORM_SHAPE = 3;
// The collision layers a worm is built with: while it is placed, the
// landscape's alone; afterwards these, with two bits that follow the
// match's control rules.
constexpr std::uint32_t PLACING_LAYERS = layer_bit(Layer::LANDSCAPE);
constexpr std::uint32_t WORM_LAYERS = 0x420CC6;
constexpr std::uint32_t WORM_PROBE_LAYERS = 0x21CCE;

std::uint32_t control_rule_layers(const MatchSetup& setup) {
    return (setup.control_rules >= 2 ? 0x20u : 0u) | (setup.control_rules >= 8 ? 0x10u : 0u);
}

// strncpy of the whole field: the text up to its terminator, zeros after.
void copy_text(std::span<const std::uint8_t> source, std::span<std::uint8_t> text) {
    const auto end = std::ranges::find(source.first(std::min(source.size(), text.size())), std::uint8_t{0});
    const auto copied = std::ranges::copy(source.begin(), end, text.begin()).out;
    std::ranges::fill(copied, text.end(), std::uint8_t{0});
}

// The roster record is copied whole into the worm's block.
void copy_roster_record(WormBlock& block, const RosterWorm& record) {
    const auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof(RosterWorm)>>(record);
    const auto rest = std::ranges::copy_n(bytes.begin(), std::ssize(block.roster_copy), block.roster_copy.begin()).in;
    block.cannot_walk = *rest;
    std::ranges::copy_n(rest + 1, std::ssize(block.roster_tail), block.roster_tail.begin());
}

// The health the worm's text shows, clamped to 0..9999 with an unsigned
// test first.
std::int32_t shown_health(std::int32_t health) {
    if (static_cast<std::uint32_t>(health) <= 9999u) {
        return health;
    }

    return health < 0 ? 0 : 9999;
}

// Its fields as the constructor sets them; the rest are zero (the object
// is cleared before it).
void set_worm_fields(WormBlock& block, const MatchState& match, const RosterRecord& roster, const RosterWorm& record,
                     std::int32_t team, std::int32_t slot, const WormPlacement& placement) {
    const MatchSetup& setup = match.setup;
    const std::uint32_t frame = match.data.frame.frame;
    block.poison = record.poison;
    block.team = static_cast<std::uint32_t>(team);
    block.slot = static_cast<std::uint32_t>(slot);
    block.speech_bank = roster.speech_bank;
    block.probe_ground = 1;
    block.walk_speed = Fixed::ONE_RAW;
    block.walk_start_frame = frame;
    // A plain number, not a position.
    block.bungee_rest_length = 0x800000;
    block.probe_layers = control_rule_layers(setup) | WORM_PROBE_LAYERS;
    block.facing_frame = static_cast<std::int32_t>(frame);
    // It faces the far half of the map.
    block.facing = placement.x.whole() < setup.map_width / 2 ? 1 : -1;
    block.smoothed_facing = Fixed::from_int(block.facing).raw();
    block.aim_angle = 0x8000;
    block.rope_max_reach = 420;
    block.shown_aim_angle = 0x8000;
    block.jump_direction = 1;
    block.shots = -1;
    block.shot_limit = -1;
    // 200..299 from where it starts.
    const std::int32_t mix = math::wrapping_mul(wrapping_add(placement.y.whole(), placement.x.whole()), 0x660D);
    block.idle_animation_cooldown = (mix & 0xFFFF) % 100 + 200;
    block.fuse_setting = 2;
    block.count_setting = 3;
    block.target_x = Fixed::from_int(setup.map_width).raw() / 2;
    block.target_y = Fixed::from_int(setup.map_height).raw() / 2;
    copy_text(record.name, block.name_text);
    copy_text(roster.name, block.team_name_text);
    block.shown_health = Fixed::from_int(record.health);
    block.health_target = Fixed::from_int(record.health).raw();
    block.saved_collides_with = control_rule_layers(setup) | WORM_LAYERS;
}

// The buoyancy follows where it starts.
Fixed buoyancy_at(const WormPlacement& placement) {
    const std::int32_t sum = wrapping_add(placement.x.raw(), placement.y.raw());
    return Fixed::from_raw(((sum / 256) & 0xFFFF) / 20 + 0xC000);
}

// Down a pixel at a time until something is below, or the water.
void drop_to_ground(MatchState& match, ObjectId id, const WormPlacement& placement) {
    const std::int32_t water_level = match.data.frame.water_level;
    Fixed y = placement.y;
    if (y.whole() >= water_level) {
        return;
    }

    do {
        const EntityBlock& entity = match.objects.get<Worm>(id).entity.block;
        if (find_collision(match, id, placement.x, y, entity.shape, entity.collides_with) != NO_OBJECT) {
            return;
        }

        EntityBlock& moved = match.objects.get<Worm>(id).entity.block;
        moved.x = placement.x;
        moved.y = y;
        // WA.exe clears a positive rest count here; a worm being built has
        // none.
        assert(moved.resting <= 0);
        y += Fixed::from_int(1);
    } while (y.whole() < water_level);
}

}  // namespace

std::expected<ObjectId, setup::SetupStop> construct_worm(MatchStage& stage, ObjectId team_object,
                                                         const SettingsBlock& settings, std::int32_t team,
                                                         std::int32_t slot) {
    MatchState& match = stage.context();
    assert(team >= 1 && static_cast<std::size_t>(team) <= settings.roster.size());
    const RosterRecord& roster = settings.roster[static_cast<std::size_t>(team - 1)];
    assert(slot >= 1 && static_cast<std::size_t>(slot) <= roster.worms.size());
    const RosterWorm& record = roster.worms[static_cast<std::size_t>(slot - 1)];
    // Where it starts draws nothing from the world, so it is decided before
    // the worm joins it; WA.exe joins first.
    const auto placement = place_worm(match, settings, team, record);
    if (!placement) {
        return std::unexpected(placement.error());
    }

    Worm worm{};
    worm.keys = {.first = static_cast<std::uint8_t>(16 * team + slot),
                 .second = static_cast<std::uint8_t>(std::to_underlying(RegistryKind::WORM))};
    worm.entity.block = new_entity_block(match, Layer::STANDING_WORMS, WORM_SHAPE);
    worm.block.no_player = roster.player < 0 ? 1 : 0;
    copy_roster_record(worm.block, record);
    set_worm_fields(worm.block, match, roster, record, team, slot, *placement);
    // The idle position starts unset and not yet used.
    worm.unhashed.captured = -1;
    const ObjectId id = match.objects.add(team_object, std::move(worm));
    join_world(match, id, Layer::STANDING_WORMS);

    const std::int32_t handle = take_handle(match);
    match.objects.get<Worm>(id).block.handle_slot = handle;
    touch_handle(match, handle);
    WormRecord& own_record =
        match.data.teams.teams[static_cast<std::size_t>(team - 1)].worms[static_cast<std::size_t>(slot - 1)];
    own_record.turn_running = 0;
    write_decimal(shown_health(own_record.health), match.objects.get<Worm>(id).block.health_text);

    {
        EntityBlock& entity = match.objects.get<Worm>(id).entity.block;
        entity.collides_with = PLACING_LAYERS;
    }

    move_to(match, id, placement->x, placement->y);
    {
        Worm& placed = match.objects.get<Worm>(id);
        EntityBlock& entity = placed.entity.block;
        entity.collides_with = placed.block.saved_collides_with;
        entity.buoyancy = buoyancy_at(*placement);
        entity.bounce_x = Fixed::from_raw(0x9999);
        entity.bounce_y = {};
        entity.splash_factor = Fixed::from_int(2);
        entity.steps_past_walls = 1;
        entity.targetable = 1;
    }

    if (!placement->by_hand) {
        drop_to_ground(match, id, *placement);
    }

    Worm& placed = match.objects.get<Worm>(id);
    MatchDelivery delivery(stage, id);

    if (placement->by_hand) {
        set_state(placed, WormState::AWAITING_SPAWN, delivery);
        placed.block.placement_owed = 1;
        placed.entity.block.settle_hold = 1;
    } else {
        set_state(placed, WormState::IDLE, delivery);
        keep_idle_animation(placed, match);
        placed.block.placement_owed = 0;
    }

    if (match.settings.rules().team_worm_bags()) {
        append_to_worm_bag(match.objects.get<Team>(team_object).block, slot);
    }

    return id;
}

}  // namespace wh::sim
