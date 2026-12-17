// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/wormhead_hud.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/realtime.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/team.hh>
#include <wh/sim/state/zone.hh>

#include <algorithm>
#include <cstddef>
#include <format>
#include <string_view>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;

constexpr std::int32_t OPAQUE = 0x10000;
constexpr std::int32_t TOP_MARGIN = 0x220000;
constexpr std::int32_t LINE_GAP = 0x20000;
constexpr std::int32_t SLOT = 0;
constexpr renderer::SortKey TEXT_KEY{0};

std::int32_t half_of(std::int32_t pixels) { return Fixed::from_int(pixels).raw() / 2; }

std::string team_name(const sim::MatchState& match, std::uint32_t team) {
    if (team > match.data.teams.teams.size()) {
        return std::format("Team {}", team);
    }

    const auto& name = match.data.teams.teams[team - 1].name;
    std::string text;
    for (const std::uint8_t byte : name) {
        if (byte == 0) {
            break;
        }

        text.push_back(static_cast<char>(byte));
    }

    if (text.empty()) {
        return std::format("Team {}", team);
    }

    return text;
}

std::string clock_text(std::string_view label, std::int32_t ms) {
    ms = std::max(ms, 0);
    return std::format("{} {}.{}s", label, ms / 1000, (ms % 1000) / 100);
}

std::string turns_text(std::uint32_t turns) { return turns == 1 ? "1 turn" : std::format("{} turns", turns); }

}  // namespace

std::string wormhead_phase_text(const sim::MatchState& match, bool waiting_for_others) {
    if (!match.settings.rules().wormhead()) {
        return {};
    }

    if (waiting_for_others) {
        return "Waiting for others";
    }

    if (!match.realtime.has_value()) {
        return {};
    }

    const sim::RealtimeState& state = match.realtime.value();
    if (state.rule.mode == sim::RealtimeMode::RACE) {
        if (state.winner != 0) {
            return std::format("Winner: {}", team_name(match, state.winner));
        }

        return "Race";
    }

    const sim::Manager* const manager = find_manager(match);
    if (manager == nullptr) {
        return {};
    }

    const sim::ManagerTurnBlock& turn = manager->turn;
    if (turn.team == 0 || turn.cursors.placing_worms != 0) {
        return {};
    }

    switch (state.phase) {
    case sim::HiddenPhase::MOVE:
        return clock_text("Move", turn.turn_time_left_ms);
    case sim::HiddenPhase::LOOK:
        return clock_text("Look", std::max<std::int32_t>(0, static_cast<std::int32_t>(sim::LOOK_FRAMES) -
                                                                static_cast<std::int32_t>(state.phase_frames)) *
                                      sim::FRAME_MS);
    case sim::HiddenPhase::AIM:
        return clock_text("Aim", turn.turn_time_left_ms);
    case sim::HiddenPhase::FIRE:
        return "Fire";
    }

    return {};
}

std::string wormhead_zone_text(const sim::MatchState& match) {
    if (!match.settings.rules().wormhead()) {
        return {};
    }

    const std::optional<sim::ZoneView> view = sim::zone_of(match);
    if (!view) {
        return {};
    }

    if (view->next) {
        if (view->turns_to_next == 0) {
            return "Zone closes now";
        }

        return std::format("Zone closes in {}", turns_text(view->turns_to_next));
    }

    if (view->turns_to_water) {
        if (*view->turns_to_water == 0) {
            return "Water rises now";
        }

        return std::format("Water rises in {}", turns_text(*view->turns_to_water));
    }

    return "Zone final";
}

WormheadHudScene wormhead_hud_scene(const sim::MatchState& match, const HudLook& look, bool waiting_for_others) {
    return {.phase = wormhead_phase_text(match, waiting_for_others),
            .zone = wormhead_zone_text(match),
            .screen_width = look.view_width,
            .screen_height = look.last_view_height != 0 ? look.last_view_height : look.view_height,
            .background = hud_colour(look, HudColour::BACKGROUND),
            .border = hud_colour(look, HudColour::TEXT_BORDER)};
}

std::expected<void, TextImageError> draw_wormhead_hud(const WormheadHudScene& scene, BoardPictures& pictures,
                                                      renderer::DrawList& list) {
    std::int32_t y = wrapping_add(wrapping_mul(-1, half_of(scene.screen_height)), TOP_MARGIN);

    const auto line = [&](LineText which, std::string_view text) -> std::expected<void, TextImageError> {
        if (text.empty()) {
            return {};
        }

        const auto drawn = pictures.render(
            which,
            {.text = text, .slot = SLOT, .background = scene.background, .border = scene.border, .alpha = OPAQUE});
        if (!drawn) {
            return std::unexpected(drawn.error());
        }

        const std::int32_t x = wrapping_mul(-1, half_of(drawn->width));
        const std::int32_t top = wrapping_add(y, half_of(drawn->height));
        static_cast<void>(list.push(renderer::ScreenImage{.key = TEXT_KEY,
                                                          .x = Fixed::from_raw(x),
                                                          .y = Fixed::from_raw(top),
                                                          .image = drawn->image,
                                                          .source_top = 0,
                                                          .source_right = drawn->width,
                                                          .source_bottom = drawn->height,
                                                          .blit_flags = 0}));
        y = wrapping_add(y, wrapping_add(Fixed::from_int(drawn->height).raw(), LINE_GAP));
        return {};
    };

    if (const auto done = line(LineText::WORMHEAD_PHASE, scene.phase); !done) {
        return done;
    }

    return line(LineText::WORMHEAD_ZONE, scene.zone);
}

}  // namespace wh::renderer::match_view
