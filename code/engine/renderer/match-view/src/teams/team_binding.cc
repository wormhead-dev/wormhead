// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/teams/team_binding.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_sub;

// The arrow's resting way for a weapon without a direction, and its way near
// the map's right edge.
constexpr std::int32_t ARROW_REST = 0x9FFB;
constexpr std::int32_t ARROW_AT_RIGHT = 0x6800;
constexpr std::int32_t RIGHT_MARGIN = 4 * Fixed::ONE_RAW;
// A way of 1 or -1 is an eighth of a turn (shifted up 13).
constexpr std::uint32_t WAY_SHIFT = 13;
// Message PRESENTATION: the mark's phase, and the arrow's turn.
constexpr std::int32_t MARK_PHASE_STEP = 0xCCC;
constexpr std::int64_t ARROW_PART = 0x3333;
constexpr std::int32_t ARROW_FLOOR = 0x400;
constexpr std::uint32_t UTILITIES = 0xFF;  // the flags' low byte
constexpr std::uint32_t INVISIBLE_FLAG = 8;

// The 32-bit absolute value as WA.exe computes it, INT_MIN staying negative.

const sim::TeamRecord* record_of(const sim::MatchState& match, std::int32_t team) {
    // 1-based; team 0 wraps past the end.
    const auto index = static_cast<std::size_t>(static_cast<std::uint32_t>(team) - 1);
    return index < match.data.teams.teams.size() ? &match.data.teams.teams.at(index) : nullptr;
}

std::uint32_t flags_of(const sim::MatchState& match, std::int32_t team) {
    const sim::TeamRecord* record = record_of(match, team);
    return record != nullptr ? record->flags : 0;
}

bool seen(std::span<const bool> team_seen, std::int32_t team) {
    const auto index = static_cast<std::size_t>(static_cast<std::uint32_t>(team));
    return index < team_seen.size() && team_seen[index];
}

bool aims_with_direction(const sim::Team& team) { return team.transient.weapon_traits.aims_with_direction != 0; }

// A team still in the match with a worm still to place.
bool worm_awaiting_spawn(const sim::MatchState& match, std::int32_t team) {
    const sim::TeamRecord* record = record_of(match, team);
    if (record == nullptr || record->eliminated != 0) {
        return false;
    }

    const auto count = static_cast<std::size_t>(
        std::clamp<std::int32_t>(record->worm_count, 0, static_cast<std::int32_t>(record->worms.size())));
    return std::ranges::any_of(std::span(record->worms).first(count), [](const sim::WormRecord& worm) {
        return worm.control_state == sim::WormState::AWAITING_SPAWN;
    });
}

}  // namespace

void cursor_taken(TeamLook& look, const sim::Team& team, const sim::MatchState& match) {
    if (aims_with_direction(team)) {
        look.angle_target =
            static_cast<std::int32_t>(static_cast<std::uint32_t>(team.unhashed.cursor_way) << WAY_SHIFT);
        look.angle = look.angle_target;
    } else {
        look.angle_target = ARROW_REST;
        look.angle = 0;
    }

    if (match.settings.local_player == team.block.player) {
        look.aiming = true;
    } else {
        look.placing = true;
    }
}

void cursor_released(TeamLook& look) {
    look.aiming = false;
    look.placing = false;
}

void cursor_placed(TeamLook& look, const sim::Team& team, const sim::MatchState& match,
                   const sim::CursorPlaced& placed) {
    if (placed.from_aim) {
        cursor_moved(look, team, match, placed.x);
    }
}

void cursor_moved(TeamLook& look, const sim::Team& team, const sim::MatchState& match, std::int32_t x) {
    if (aims_with_direction(team)) {
        return;
    }

    look.angle_target = x > wrapping_sub(match.setup.map_right.raw(), RIGHT_MARGIN) ? ARROW_AT_RIGHT : ARROW_REST;
}

void cursor_turned(TeamLook& look, std::int32_t way) {
    look.angle_target = static_cast<std::int32_t>(static_cast<std::uint32_t>(way) << WAY_SHIFT);
}

void ease_team(TeamLook& look) {
    look.mark_phase = wrapping_add(look.mark_phase, MARK_PHASE_STEP);
    const std::int32_t difference = wrapping_sub(look.angle_target, look.angle);
    if (difference == 0) {
        return;
    }

    const auto step = static_cast<std::int32_t>((ARROW_PART * difference) >> Fixed::WHOLE_SHIFT);
    if (wrapping_abs(step) >= ARROW_FLOOR) {
        look.angle = wrapping_add(look.angle, step);
    } else if (wrapping_abs(difference) >= ARROW_FLOOR) {
        look.angle = wrapping_add(look.angle, difference > 0 ? ARROW_FLOOR : -ARROW_FLOOR);
    } else {
        look.angle = look.angle_target;
    }
}

void slide_team_strip(TeamLook& look, const sim::Team& team, const sim::MatchState& match,
                      std::span<const bool> team_seen, std::int32_t panel_slide_target, std::int32_t speed) {
    const std::int32_t index = team.block.team;
    const bool shown = team.block.has_turn != 0 && panel_slide_target == 0 &&
                       (flags_of(match, index) & UTILITIES) != 0 && seen(team_seen, index) &&
                       match.transient.sync.replaying == 0;
    const std::int32_t target = shown ? Fixed::ONE_RAW : 0;
    if (wrapping_abs(wrapping_sub(target, look.strip_slide)) <= speed) {
        look.strip_slide = target;
    } else {
        look.strip_slide = wrapping_add(look.strip_slide, target < look.strip_slide ? -speed : speed);
    }
}

TeamStripScene team_strip_scene(const sim::MatchState& match, const sim::Team& team, const TeamLook& view,
                                const HudLook& look, renderer::ImageId image) {
    return {.slide = view.strip_slide,
            .flags = flags_of(match, team.block.team),
            .screen_width = look.view_width,
            .screen_height = look.last_view_height,
            .image = image};
}

TeamCursorScene team_cursor_scene(const sim::MatchState& match, const sim::Team& team, const TeamLook& view,
                                  std::span<const bool> team_seen, const CursorInput& cursor, Fixed view_x,
                                  std::span<const TargetPicture> targets) {
    const sim::TeamBlock& block = team.block;
    const sim::TeamUnhashed& unhashed = team.unhashed;
    const auto handle = static_cast<std::size_t>(static_cast<std::uint32_t>(unhashed.target_handle));
    return {.hidden = !seen(team_seen, block.team) && (flags_of(match, block.team) & INVISIBLE_FLAG) != 0,
            .marked = unhashed.marked != 0,
            .mark_x = Fixed::from_raw(unhashed.mark_x),
            .mark_y = Fixed::from_raw(unhashed.mark_y),
            .mark_phase = view.mark_phase,
            .colour = block.speech_bank,
            .aiming = view.aiming,
            .placing = view.placing,
            .sound_held = cursor.faded,
            .cursor_x = cursor.x,
            .cursor_y = cursor.y,
            .view_x = view_x,
            .weapon = block.weapon,
            .worm_awaiting_spawn = worm_awaiting_spawn(match, block.team),
            .logic_version = match.settings.logic_version,
            .preview = unhashed.target_handle,
            .picture = handle < targets.size() ? targets[handle] : TargetPicture{},
            .angle = view.angle};
}

std::string team_name(const sim::SettingsBlock& settings, std::int32_t team) {
    const auto index = static_cast<std::size_t>(static_cast<std::uint32_t>(team) - 1);
    if (index >= settings.roster.size()) {
        return {};
    }

    const auto& name = settings.roster.at(index).name;
    std::string text;
    std::ranges::transform(name.begin(), std::ranges::find(name, std::uint8_t{0}), std::back_inserter(text),
                           [](std::uint8_t byte) { return static_cast<char>(byte); });
    return text;
}

ReadyPromptScene ready_prompt_scene(const sim::Team& team, const HudLook& look, std::string_view name,
                                    std::string_view ready_label) {
    return {.countdown_ms = team.block.ready_countdown_ms,
            .frame_count = look.frames_shown,
            .colour = team.block.speech_bank,
            .team_name = name,
            .ready_label = ready_label,
            .background = hud_colour(look, HudColour::BACKGROUND),
            .border = hud_colour(look, HudColour::TEXT_BORDER),
            .screen_height = look.view_height};
}

}  // namespace wh::renderer::match_view
