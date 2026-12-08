// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/worms/worm_binding.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <variant>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_sub;

// The smoothers' step: 3276/65536 of the way, at least 524; the icon's
// 6553/65536, at least 6553.
constexpr std::int64_t EASE_PART = 3276;
constexpr std::int32_t EASE_FLOOR = 524;
constexpr std::int64_t POP_PART = 6553;
constexpr std::int32_t POP_FLOOR = 6553;
// Message PRESENTATION's idle re-arm waits 500 frames of the worm idling.
constexpr std::int32_t IDLE_FRAMES = 500;
// Its line changes every 31 of the match's frames.
constexpr std::int32_t IDLE_LINE_FRAMES = 31;
constexpr std::int32_t LEAN_WITH_TURN = 100;
constexpr std::int32_t LEAN_WITHOUT_TURN = 1;
// The team's flags.
constexpr std::uint32_t LASER_SIGHT_FLAG = 4;
constexpr std::uint32_t INVISIBLE_FLAG = 8;
// The UI palette's entries the worm reads: a sick worm's border.
constexpr std::size_t SICK_BORDER_ENTRY = 3;
// The damage figure starts nine bytes into the health text.
constexpr std::size_t DAMAGE_AT = 9;
// The snapped nudge: a half step either way rounds to none, and both ways at
// once scale by 3/5.
constexpr std::int32_t HALF = 0x8000;
constexpr std::int32_t DIAGONAL_NUMERATOR = 3;
constexpr std::int32_t DIAGONAL_DENOMINATOR = 5;
constexpr std::int32_t NUDGE_SPEED = 4;  // the part is taken 16 times

// One of the 3276/65536 smoothers.
void ease(sim::EasedValue& eased) {
    const std::int32_t difference = wrapping_sub(eased.target, eased.value);
    std::int32_t step = static_cast<std::int32_t>((EASE_PART * difference) >> Fixed::WHOLE_SHIFT);
    if (std::abs(static_cast<std::int64_t>(difference)) <= EASE_FLOOR) {
        eased.value = eased.target;
        return;
    }

    if (std::abs(step) < EASE_FLOOR) {
        step = step >= 0 ? EASE_FLOOR : -EASE_FLOOR;
    }

    eased.value = math::wrapping_add(step, eased.value);
}

// The easing with a floor of 6553.
void approach(sim::EasedValue& eased) {
    const std::int32_t difference = wrapping_sub(eased.target, eased.value);
    const std::int32_t proportional =
        std::abs(static_cast<std::int32_t>((POP_PART * difference) >> Fixed::WHOLE_SHIFT));
    const std::int32_t step = std::max(proportional, POP_FLOOR);
    if (std::abs(static_cast<std::int64_t>(difference)) <= step) {
        eased.value = eased.target;
        return;
    }

    eased.value = math::wrapping_add(eased.value, eased.target < eased.value ? -step : step);
}

// Takes the match's write of one eased value: its value or its target, each
// that the step wrote (its count moved on), even to what it was.
void take_write(sim::EasedValue& view, const sim::EasedValue& now, bool value_written, bool target_written) {
    if (value_written) {
        view.value = now.value;
    }

    if (target_written) {
        view.target = now.target;
    }
}

// Whether the worm is still moving.
bool physically_active(const sim::EntityBlock& block) {
    return block.speed_x.raw() != 0 || block.speed_y.raw() != 0 || block.drowned != 0 || block.active_this_tick != 0 ||
           block.accelerated != 0;
}

// The team's record (1-based; team 0 wraps past the end).
const sim::TeamRecord* team_of(const sim::MatchState& match, std::uint32_t team) {
    if (team - 1 >= match.data.teams.teams.size()) {
        return nullptr;
    }

    return &match.data.teams.teams.at(team - 1);
}

// The worm's record in its team's, or nothing past the teams or the slots
// (the slot is 1-based; 0 wraps past the end).
const sim::WormRecord* worm_record_of(const sim::MatchState& match, const sim::WormBlock& block) {
    const sim::TeamRecord* team = team_of(match, block.team);
    if (team == nullptr || block.slot - 1 >= team->worms.size()) {
        return nullptr;
    }

    return &team->worms.at(block.slot - 1);
}

// Its turn, not ending, its record's turn not running and nothing moving it.
bool idling(const sim::MatchState& match, const sim::Worm& worm) {
    if (worm.block.has_turn == 0 || worm.block.turn_ending != 0) {
        return false;
    }

    if (const sim::WormRecord* record = worm_record_of(match, worm.block);
        record != nullptr && record->turn_running != 0) {
        return false;
    }

    return !physically_active(worm.entity.block);
}

// The idle worm's line: its team's HELLO while the match's frame / 31 is even,
// COME_ON_THEN while it is odd.
ids::SpeechCategory idle_line(const sim::MatchState& match) {
    const auto frame = static_cast<std::int32_t>(match.data.frame.frame);
    return frame / IDLE_LINE_FRAMES % 2 == 0 ? ids::SpeechCategory::HELLO : ids::SpeechCategory::COME_ON_THEN;
}

std::uint32_t team_flags(const sim::MatchState& match, std::uint32_t team) {
    const sim::TeamRecord* record = team_of(match, team);
    return record != nullptr ? record->flags : 0;
}

bool seen(std::span<const bool> team_seen, std::uint32_t team) { return team < team_seen.size() && team_seen[team]; }

std::int32_t snapped(std::int32_t speed) {
    if (speed < -HALF) {
        return -Fixed::ONE_RAW;
    }

    return speed <= HALF ? 0 : Fixed::ONE_RAW;
}

// The text from `from` up to its terminator or the field's end.
std::string text_of(std::span<const std::uint8_t> bytes, std::size_t from = 0) {
    const std::span<const std::uint8_t> field = bytes.subspan(from);
    std::string text;
    std::ranges::transform(field.begin(), std::ranges::find(field, std::uint8_t{0}), std::back_inserter(text),
                           [](std::uint8_t byte) { return static_cast<char>(byte); });
    return text;
}

}  // namespace

WormLook start_worm_look(const sim::Worm& worm, std::int32_t tags_left_off) {
    return {.shown = worm.shown,
            .written = worm.shown,
            .tags_seen = tags_left_off,
            .idle_from = 0,
            .crosshair = {},
            .ramp_before = worm.block.aim_ease_ramp,
            .angle_before = worm.block.shown_aim_angle,
            .icon_box = {}};
}

void after_worm_step(WormLook& look, const sim::Worm& worm) {
    const sim::WormShown& now = worm.shown;
    if (now.icon_weapon != look.written.icon_weapon) {
        look.shown.icon_weapon = now.icon_weapon;
    }

    const auto take = [&](sim::EasedValue& view, const sim::EasedValue& eased, sim::ShownValue which) {
        const auto at = static_cast<std::size_t>(which);
        take_write(view, eased, now.value_writes.at(at) != look.written.value_writes.at(at),
                   now.target_writes.at(at) != look.written.target_writes.at(at));
    };
    take(look.shown.aim_fade, now.aim_fade, sim::ShownValue::AIM_FADE);
    take(look.shown.aim_grow, now.aim_grow, sim::ShownValue::AIM_GROW);
    take(look.shown.tag_fade, now.tag_fade, sim::ShownValue::TAG_FADE);
    take(look.shown.tag_grow, now.tag_grow, sim::ShownValue::TAG_GROW);
    take(look.shown.icon_pop, now.icon_pop, sim::ShownValue::ICON_POP);
    look.written = now;

    // The step keeps the crosshair's last ramp, angle and facing before it
    // eases them, while the worm aims with a weapon.
    if (worm.block.aim_shown != 0 && worm.block.weapon != 0) {
        keep_crosshair_look(look.crosshair, look.ramp_before, look.angle_before, worm.block.facing,
                            worm.block.facing_right);
    }

    look.ramp_before = worm.block.aim_ease_ramp;
    look.angle_before = worm.block.shown_aim_angle;
}

std::optional<ids::SpeechCategory> ease_worm(WormLook& look, const sim::Worm& worm, const sim::MatchState& match,
                                             std::int32_t tags_left_off) {
    sim::WormShown& shown = look.shown;
    std::optional<ids::SpeechCategory> said;
    ease(shown.tag_fade);
    ease(shown.tag_grow);
    approach(shown.icon_pop);

    if (shown.icon_pop.value != 0 && worm.block.has_turn != 0) {
        shown.tag_fade.target = 0;
        shown.tag_grow.target = 0;
    }

    ease(shown.aim_fade);
    ease(shown.aim_grow);

    if (worm.block.idle_ticks < look.idle_from) {
        look.idle_from = 0;
    }

    if (idling(match, worm) && worm.block.idle_ticks - look.idle_from >= IDLE_FRAMES &&
        (shown.aim_fade.value == 0 || shown.tag_fade.value == 0)) {
        // The worm says its line and WA.exe zeroes the count, unless the worm's
        // turn is ending (which idling() already rules out) or its charge is
        // held.
        if (worm.block.charge_suspended == 0) {
            said = idle_line(match);
            look.idle_from = worm.block.idle_ticks;
        }

        shown.tag_fade.target = Fixed::ONE_RAW;
        shown.tag_grow.target = Fixed::ONE_RAW;
        shown.aim_fade.target = Fixed::ONE_RAW;
        shown.aim_grow.target = Fixed::ONE_RAW;
    }

    if (worm.block.has_turn != 0 && tags_left_off != look.tags_seen) {
        shown.tag_grow.target = Fixed::ONE_RAW;
        shown.aim_fade.target = Fixed::ONE_RAW;
        look.tags_seen = tags_left_off;
    }

    return said;
}

std::int32_t worm_lean(const sim::Worm& worm, Fixed view_x) {
    const std::int32_t lean = worm.block.has_turn != 0 ? LEAN_WITH_TURN : LEAN_WITHOUT_TURN;
    return worm.entity.block.x.raw() < view_x.raw() ? lean : -lean;
}

bool worm_drawn(const sim::MatchState& match, const sim::Worm& worm, std::span<const bool> team_seen) {
    if (static_cast<sim::WormState>(worm.entity.block.state) == sim::WormState::AWAITING_SPAWN) {
        return false;
    }

    const std::uint32_t team = worm.block.team;
    const sim::TeamRecord* record = team_of(match, team);
    const bool hidden = worm.block.lost_control == 0 && !seen(team_seen, team) &&
                        (record == nullptr || record->eliminated == 0) &&
                        (team_flags(match, team) & INVISIBLE_FLAG) != 0;
    return !hidden;
}

sim::EntityBase worm_drawn_at(const sim::Worm& worm, sim::ObjectId id, sim::LookAhead& ahead,
                              std::int32_t between_steps) {
    const sim::EntityBlock& block = worm.entity.block;
    if (block.settle_hold != 0 && static_cast<sim::WormState>(block.state) == sim::WormState::KAMIKAZE) {
        std::int32_t dx = snapped(block.speed_x.raw());
        std::int32_t dy = snapped(block.speed_y.raw());
        if (dx != 0 && dy != 0) {
            dx = DIAGONAL_NUMERATOR * dx / DIAGONAL_DENOMINATOR;
            dy = DIAGONAL_NUMERATOR * dy / DIAGONAL_DENOMINATOR;
        }

        // The part times 16 in 32 bits, then the 64-bit product.
        const auto scale = static_cast<std::int32_t>(static_cast<std::uint32_t>(between_steps) << NUDGE_SPEED);
        const auto moved = [&](std::int32_t way) {
            return static_cast<std::int32_t>((static_cast<std::int64_t>(way) * scale) >> Fixed::WHOLE_SHIFT);
        };
        sim::EntityBase nudged = worm.entity;
        nudged.block.x = Fixed::from_raw(math::wrapping_add(block.x.raw(), moved(dx)));
        nudged.block.y = Fixed::from_raw(math::wrapping_add(block.y.raw(), moved(dy)));
        return nudged;
    }

    if (block.targetable != 0 && block.settle_hold == 0) {
        return ahead.advance(id, Fixed::from_raw(between_steps)).value().entity;
    }

    return worm.entity;
}

WormStrings worm_strings(const sim::Worm& worm) {
    return {.name = text_of(worm.block.name_text),
            .team = text_of(worm.block.team_name_text),
            .health = text_of(worm.block.health_text),
            .damage = text_of(worm.block.health_text, DAMAGE_AT)};
}

WormScene worm_scene(const sim::MatchState& match, const sim::Worm& worm, const sim::EntityBlock& drawn,
                     const WormLook& view, const WormStrings& strings, const WormFrame& frame) {
    const sim::WormBlock& block = worm.block;
    const std::uint32_t team = block.team;
    const sim::TeamRecord* record = team_of(match, team);
    // 1-based; team 0 wraps past the roster's end.
    const bool passive = team - 1 < frame.settings.roster.size() && frame.settings.roster.at(team - 1).passive != 0;
    return {.state = static_cast<sim::WormState>(drawn.state),
            .x = drawn.x,
            .y = drawn.y,
            .angle = drawn.angle,
            .speed_x = drawn.speed_x,
            .speed_y = drawn.speed_y,
            .roll_factor = drawn.roll_factor,
            .team_colour = block.speech_bank,
            .poisoned = block.poison != 0,
            .handle = object_handle(match, block.handle_slot),
            .teleport_progress = block.teleport_progress,
            .facing = block.facing,
            .slope_direction = block.slope_direction,
            .lock_state = block.position_lock_state,
            .lock_progress = block.position_lock_progress,
            .lock_x = Fixed::from_raw(block.position_lock_x),
            .lock_y = Fixed::from_raw(block.position_lock_y),
            .walk_phase = block.walk_phase,
            .walk_start_x = Fixed::from_raw(block.walk_start_x),
            .jet_pack_lean = block.jet_pack_lean,
            .thrust_x = block.thrust_x,
            .thrust_y = block.thrust_y,
            .aim_angle = block.aim_angle,
            .walk_direction = block.walk_direction,
            .animation_glyph = worm.animation.glyph,
            .animation_value = worm.animation.value,
            .arrow_factor = view.shown.aim_grow.value,
            .arrow_target = view.shown.aim_grow.target,
            .has_turn = block.has_turn != 0,
            .turn_ending = block.turn_ending != 0,
            .charge_held = block.charge_suspended != 0,
            .jet_pack_fuel = block.jet_pack_fuel,
            .damage_showing = block.health_popup_active != 0,
            .damage_progress = block.health_popup_progress,
            .name = strings.name,
            .team_name = strings.team,
            .health = strings.health,
            .damage = strings.damage,
            .tag_factor = view.shown.tag_grow.value,
            .tag_target = view.shown.tag_grow.target,
            .map_left = match.setup.map_left,
            .map_right = match.setup.map_right,
            .map_top = match.setup.map_top,
            .tag_background = hud_colour(frame.look, HudColour::BACKGROUND),
            .tag_border = hud_colour(frame.look, HudColour::TEXT_BORDER),
            .sick_border = frame.look.palette.at(SICK_BORDER_ENTRY),
            .tags_see_through = frame.switches.tags_see_through,
            .tags_left_off = frame.switches.tags_left_off,
            .compact_tags = match.data.random.score_spending_blocked != 0,
            .team_names_hidden = record != nullptr && record->eliminated != 0,
            .team_passive = passive,
            .wide_tag_rows = frame.look.large_text,
            .names_hidden = frame.settings.name_hiding,
            .invisible = (team_flags(match, team) & INVISIBLE_FLAG) != 0,
            .logic_version = match.settings.logic_version,
            .step_fraction = frame.look.between_steps,
            .between_steps = frame.drawn_part,
            .frame_count = frame.look.frames_shown,
            .shadowed_arrows = match.data.frame.worm_select != 0};
}

CrosshairScene crosshair_scene(const sim::MatchState& match, const sim::Worm& worm, const sim::EntityBlock& drawn,
                               const HudLook& look, std::span<const bool> team_seen) {
    const sim::WormBlock& block = worm.block;
    const std::uint32_t team = block.team;
    const sim::WormRecord* record = worm_record_of(match, block);
    const bool turn_running = record != nullptr && record->turn_running != 0;
    const bool laser_sight = (team_flags(match, team) & LASER_SIGHT_FLAG) != 0;
    CrosshairScene scene{.x = drawn.x,
                         .y = drawn.y,
                         .holds_weapon = block.weapon != 0,
                         .aiming = block.aim_shown != 0,
                         .state = static_cast<sim::WormState>(drawn.state),
                         .turn_active = turn_running,
                         .ramp = block.aim_ease_ramp,
                         .shown_angle = block.shown_aim_angle,
                         .aim_angle = block.aim_angle,
                         .facing = block.facing,
                         .facing_right = block.facing_right,
                         .power = block.weapon_power.raw(),
                         .colour = block.speech_bank,
                         .laser_sight_held_off = block.turn_ending != 0,
                         .weapon = {},
                         .between_frames = look.between_steps,
                         .logic_version = match.settings.logic_version,
                         .laser_sight = laser_sight,
                         .team_shown = seen(team_seen, team),
                         .frame = match.data.frame.frame,
                         .water_level = match.data.frame.water_level,
                         .dot_fill = hud_colour(look, HudColour::HIGHLIGHT),
                         .dot_outline = hud_colour(look, HudColour::TEXT_BORDER)};

    // The weapon is read only where the laser sight is.
    if (laser_sight && block.weapon < match.setup.weapons.size()) {
        const sim::WeaponDef& weapon = match.setup.weapons.at(block.weapon);
        scene.weapon = {.aim_style = weapon.aim_style, .type = weapon.type, .options = weapon.options};
    }

    return scene;
}

std::optional<WeaponIconScene> weapon_icon_scene(const sim::MatchState& match, const sim::Worm& worm,
                                                 const sim::EntityBlock& drawn, const WormLook& view,
                                                 std::span<const std::optional<renderer::ImageView>> icons,
                                                 const HudLook& look, std::int32_t drawn_part,
                                                 renderer::ImageId box_image) {
    const auto kind = std::to_underlying(view.shown.icon_weapon);
    if (view.shown.icon_pop.value == 0 || kind <= 0 || static_cast<std::size_t>(kind) >= icons.size() ||
        !icons[static_cast<std::size_t>(kind)] || worm.block.active == 0) {
        return std::nullopt;
    }

    return WeaponIconScene{.x = drawn.x,
                           .y = drawn.y,
                           .handle = object_handle(match, worm.block.handle_slot),
                           .active = true,
                           .icon = icons[static_cast<std::size_t>(kind)],
                           .icon_key = static_cast<std::uintptr_t>(kind),
                           .popped = view.shown.icon_pop.value,
                           .popped_target = view.shown.icon_pop.target,
                           .sway = worm.block.smoothed_facing,
                           .facing = worm.block.facing,
                           .between_steps = drawn_part,
                           .frame_count = look.frames_shown,
                           .border = hud_colour(look, HudColour::TEXT_BORDER),
                           .highlight = hud_colour(look, HudColour::HIGHLIGHT),
                           .inside = hud_colour(look, HudColour::BACKGROUND),
                           .box_image = box_image};
}

RopeShotScene rope_shot_scene(const sim::MatchState& match, const sim::Worm& worm, const sim::EntityBlock& drawn,
                              const HudLook& look) {
    return {.x = drawn.x,
            .y = drawn.y,
            .flying = worm.block.rope_flying != 0,
            .angle = worm.block.rope_angle,
            .length = worm.block.rope_reach_fixed,
            .between_frames = look.between_steps,
            .logic_version = match.settings.logic_version,
            .colour_a = hud_colour(look, HudColour::HIGHLIGHT),
            .colour_b = hud_colour(look, HudColour::TEXT_BORDER)};
}

std::optional<RopeScene> rope_scene(const sim::EntityBase& drawn, const HudLook& look,
                                    std::vector<std::int32_t>& turns) {
    const sim::EntityBlock& block = drawn.block;
    if (block.projectile_physics == 0) {
        return std::nullopt;
    }

    // The first link's turn is read for the cuff even with no links.
    turns.assign(std::max<std::size_t>(drawn.arc.size(), 1), 0);

    for (std::size_t link = 0; link < drawn.arc.size(); ++link) {
        turns.at(link) = drawn.arc.at(link).angle_change;
    }

    return RopeScene{.holding = true,
                     .anchor_x = block.arc_a,
                     .anchor_y = block.arc_b,
                     .turns = turns,
                     .links = block.arc_steps,
                     .x = block.x,
                     .y = block.y,
                     .colour_a = hud_colour(look, HudColour::HIGHLIGHT),
                     .colour_b = hud_colour(look, HudColour::TEXT_BORDER)};
}

std::int32_t MatchLand::solid_at(std::int32_t x, std::int32_t y) const {
    constexpr std::int32_t BITS_A_BYTE = 8;
    constexpr std::int32_t BIT_OF = 7;
    const sim::CollisionMask& mask = match_.landscape.mask;
    if (x < 0 || x >= mask.width || y < 0 || y >= mask.height) {
        return 0;
    }

    const std::size_t at = (static_cast<std::size_t>(y) * mask.stride) + static_cast<std::size_t>(x / BITS_A_BYTE);
    if (at >= mask.rows.size()) {
        return 0;
    }

    return (mask.rows.at(at) >> (x & BIT_OF)) & 1;
}

}  // namespace wh::renderer::match_view
