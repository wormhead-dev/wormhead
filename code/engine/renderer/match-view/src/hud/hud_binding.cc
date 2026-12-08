// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/hud_binding.hh>

#include <algorithm>
#include <string>
#include <variant>

namespace wh::renderer::match_view {

namespace {

constexpr std::int32_t HUNDREDTHS = 100;
constexpr std::int32_t THOUSANDTHS = 1000;
constexpr std::int32_t TWO_DIGITS = 2;
constexpr std::int32_t THREE_DIGITS = 3;
constexpr std::int32_t FOUR_DIGITS = 4;
// From 2 the panel shows no names.
constexpr std::int8_t NAMES_HIDDEN_FROM = 2;

// Whether `divisor` divides `whole` with `(divisor - 1) <= whole - 1` unsigned.
bool divides(std::int32_t divisor, std::int32_t whole) {
    return static_cast<std::uint32_t>(divisor) - 1U <= static_cast<std::uint32_t>(whole) - 1U && whole % divisor == 0;
}

std::int32_t palette_entry(const HudLook& look, std::size_t entry) {
    return entry < look.palette.size() ? look.palette[entry] : 0;
}

// The roster record of team `team` (1-based).
const sim::RosterRecord& roster_of(const sim::SettingsBlock& settings, std::int32_t team) {
    return settings.roster[static_cast<std::size_t>(team - 1)];
}

std::int32_t flames_of(const sim::RosterRecord& roster) { return roster.flames; }

// Whether (team, worm)'s turn is running, both 1-based. Worm 0 reads the four
// bytes just before the worms' records: the team's total health.
bool turn_running(const sim::MatchState& match, std::uint32_t team, std::uint32_t worm) {
    if (team == 0) {
        return false;
    }

    const sim::TeamRecord& record = match.data.teams.teams[team - 1];

    if (worm == 0) {
        return record.total_health != 0;
    }

    return record.worms[worm - 1].turn_running != 0;
}

std::string name_of(const decltype(sim::TeamRecord::name)& name) {
    std::string text;

    for (const std::uint8_t byte : name) {
        if (byte == 0) {
            break;
        }

        text.push_back(static_cast<char>(byte));
    }

    return text;
}

}  // namespace

std::int32_t hud_colour(const HudLook& look, HudColour colour) {
    return look.palette[static_cast<std::size_t>(colour)];
}

const sim::Manager* find_manager(const sim::MatchState& match) {
    for (const auto& node : match.objects) {
        if (const auto* manager = std::get_if<sim::Manager>(&node.kind); manager && !node.removed) {
            return manager;
        }
    }

    return nullptr;
}

// As the manager is built.
std::int32_t timer_resolution(std::int32_t step_divisor) {
    if (divides(step_divisor, HUNDREDTHS)) {
        return TWO_DIGITS;
    }

    if (divides(step_divisor, THOUSANDTHS)) {
        return THREE_DIGITS;
    }

    return FOUR_DIGITS;
}

std::int32_t team_colour(const sim::SettingsBlock& settings, std::int32_t team) {
    return roster_of(settings, team).speech_bank;
}

// What the turn clock's drawing reads.
TurnTimerScene turn_timer_scene(const sim::MatchState& match, const sim::Manager& manager,
                                const sim::SettingsBlock& settings, const HudLook& look) {
    const sim::ManagerTurnBlock& turn = manager.turn;
    const auto shown_team = static_cast<std::int32_t>(turn.last_team);
    return {.screen_width = look.view_width,
            .screen_height = look.last_view_height,
            .precise = look.precise && settings.plays_recording != 0,
            .lowered = settings.hud_lowered != 0,
            .sudden_death_clock = settings.sudden_death_clock != 0,
            .blink_held_turn = settings.timer_waits_for_worm != 0,
            .clock_limit = look.clock_limit,
            .clock_limit_off = look.step_divisor,
            .speed = settings.frame_time_scale,
            .turn_time = settings.turn_seconds,
            .background = hud_colour(look, HudColour::BACKGROUND),
            .limit_border = hud_colour(look, HudColour::FIRST_TEAM),
            .speed_border = hud_colour(look, HudColour::SECOND_TEAM),
            .clock_border = hud_colour(look, HudColour::TEXT_BORDER),
            .team_border = shown_team <= 0
                               ? 0
                               : palette_entry(look, static_cast<std::size_t>(team_colour(settings, shown_team)) + 1),
            .match_frames = static_cast<std::int32_t>(match.data.frame.frame),
            .between_frames = look.between_steps,
            .resolution = timer_resolution(look.step_divisor),
            .shown_team = shown_team,
            .slide = static_cast<std::int32_t>(turn.timer_shown),
            .slide_target = static_cast<std::int32_t>(turn.timer_target),
            .phase_value = turn.animated_value,
            .sudden_death_ms = static_cast<std::int32_t>(turn.round_time_left_ms),
            .turn_ms = static_cast<std::int32_t>(turn.smoothed_turn_time_ms),
            .retreating = turn.retreat_active != 0,
            .retreat_ms = static_cast<std::int32_t>(turn.retreat_time_ms),
            .current_team = static_cast<std::int32_t>(turn.team),
            .turn_ending = turn.turn_end_phase != 0,
            .turn_ended = turn.worm_turn_ended != 0,
            .held = turn.timer_frozen != 0,
            .worm_turn_active = turn_running(match, turn.team, turn.worm)};
}

// What the team panel's drawing reads.
TeamPanelScene team_panel_scene(const sim::MatchState& match, const sim::Manager& manager,
                                const sim::SettingsBlock& settings, const HudLook& look, const HudSlides& slides,
                                const std::array<std::optional<renderer::ImageId>, 6>& flags,
                                std::int32_t line_height) {
    TeamPanelScene scene;
    const auto teams = std::min<std::size_t>(match.data.teams.team_count, scene.teams.size());
    for (std::size_t at = 0; at < teams; ++at) {
        const auto team = static_cast<std::int32_t>(at + 1);
        const sim::RosterRecord& roster = roster_of(settings, team);
        const sim::TeamRecord& record = match.data.teams.teams[at];
        const std::int32_t colour = team_colour(settings, team);
        scene.teams[at] = {.name = name_of(record.name),
                           .name_hidden = roster.passive != 0,
                           .colour_slot = colour,
                           .fill = palette_entry(look, static_cast<std::size_t>(colour) + 1),
                           .active = record.active_worm != 0,
                           .health = match.data.random.health_bar_shown[at],
                           .flame = flames_of(roster),
                           .flag = flags[at]};
    }

    scene.line_height = line_height;
    scene.frame = look.frames_shown;
    scene.names_shown = settings.name_hiding < NAMES_HIDDEN_FROM;
    scene.outer = hud_colour(look, HudColour::BACKGROUND);
    scene.border = hud_colour(look, HudColour::TEXT_BORDER);
    scene.highlight = hud_colour(look, HudColour::HIGHLIGHT);
    scene.screen_height = look.last_view_height;
    scene.slide = manager.frame.panel_shown;
    scene.slide_low = slides.panel;
    scene.slide_high = slides.panel_out;
    return scene;
}

// What the board's box reads.
ReplayClockScene replay_clock_scene(const sim::MatchState& match, const HudLook& look, const HudSlides& slides) {
    return {.replay_slide = slides.replay,
            .screen_width = look.view_width,
            .screen_height = look.view_height,
            .blink = look.time_shown,
            .match_frames = static_cast<std::int32_t>(match.data.frame.frame),
            .replay_end = look.replay_end,
            .background = hud_colour(look, HudColour::BACKGROUND),
            .border = hud_colour(look, HudColour::FIRST_TEAM)};
}

}  // namespace wh::renderer::match_view
