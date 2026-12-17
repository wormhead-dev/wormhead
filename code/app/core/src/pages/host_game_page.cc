// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/host_game_page.hh>

#include <online/host_place.hh>
#include <pages/field_text.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

namespace {

// The fields' actions, as they report what they say (pages/host-game.rml).
constexpr std::string_view NAME_ACTION = "host:name:";
constexpr std::string_view PASSWORD_ACTION = "host:password:";
// The WormNAT2 switch's.
constexpr std::string_view WORMNAT2_ON = "host:wormnat2:on";
constexpr std::string_view WORMNAT2_OFF = "host:wormnat2:off";
constexpr std::string_view MODE_ACTION = "host:mode:";
constexpr std::string_view ZONE_ON = "host:zone:on";
constexpr std::string_view ZONE_OFF = "host:zone:off";
constexpr std::string_view ABOUT = "about";

std::string opening_status(const HostGameShown& shown) {
    if (!shown.opening || !wormnet::is_opening(shown.opening->status)) {
        return {};
    }

    if (shown.opening->status == wormnet::HostedStatus::REACHING_PROXY) {
        return "Reaching the WormNAT2 proxy…";
    }

    return shown.room ? std::format("Listing the game in {}…", *shown.room) : std::string("Listing the game…");
}

std::string mode_action(HostMode mode) { return std::format("{}{}", MODE_ACTION, host_mode_key(mode)); }

}  // namespace

std::string_view host_mode_name(HostMode mode) {
    switch (mode) {
    case HostMode::TURN_BY_TURN:
        return "Turn by turn";
    case HostMode::RACE:
        return "Race";
    case HostMode::BATTLE_ROYALE_A:
        return "Battle royale A";
    case HostMode::BATTLE_ROYALE_B:
        return "Battle royale B";
    }

    return "Turn by turn";
}

std::string_view host_mode_key(HostMode mode) {
    switch (mode) {
    case HostMode::TURN_BY_TURN:
        return "turn";
    case HostMode::RACE:
        return "race";
    case HostMode::BATTLE_ROYALE_A:
        return "battle-a";
    case HostMode::BATTLE_ROYALE_B:
        return "battle-b";
    }

    return "turn";
}

rmlui::PageValues host_game_values(const HostGameShown& shown) {
    const bool opening = shown.opening && wormnet::is_opening(shown.opening->status);
    const auto place = static_cast<std::size_t>(std::ranges::find(HOST_MODES, shown.mode) - HOST_MODES.begin());
    const bool last = place + 1 == HOST_MODES.size();
    return {
        {"room", std::string(shown.room.value_or(LOCAL_NETWORK_NAME))},
        {"local", !shown.room},
        {"name", std::string(shown.name)},
        {"password", std::string(shown.password)},
        {"wormnat2", shown.wormnat2},
        {"port", std::to_string(shown.port)},
        {"opening", opening},
        {"opening_name", std::string(opening ? shown.opening->name : std::string_view{})},
        {"opening_status", opening_status(shown)},
        {"mode", std::string(host_mode_name(shown.mode))},
        {"mode_less", place == 0 ? std::string() : mode_action(HOST_MODES.at(place - 1))},
        {"mode_more", last ? std::string() : mode_action(HOST_MODES.at(place + 1))},
        {"mode_next", mode_action(HOST_MODES.at(last ? 0 : place + 1))},
        {"zone", shown.zone},
    };
}

std::expected<void, std::string> add_host_game_model(rmlui::UI& ui) {
    rmlui::PageValues values = host_game_values({});
    values.emplace(ABOUT, std::string());
    return ui.add_model(HOST_GAME_MODEL, values);
}

void show_host_game(rmlui::UI& ui, const HostGameShown& shown) {
    const rmlui::PageValues values = host_game_values(shown);
    for (const auto& [name, value] : values) {
        if (const auto set = ui.set_value(HOST_GAME_MODEL, name, value); !set) {
            spdlog::error("Host a game can't show {}: {}", name, set.error());
        }
    }

    ui.set_page_class(HOST_LOCAL_CLASS, !shown.room);
    ui.set_page_class(HOST_OPENING_CLASS, std::get<bool>(values.at("opening")));
}

std::optional<std::string> game_name_typed(std::string_view action) { return field_text(action, NAME_ACTION); }

std::optional<std::string> password_typed(std::string_view action) { return field_text(action, PASSWORD_ACTION); }

std::optional<bool> wormnat2_chosen(std::string_view action) {
    if (action == WORMNAT2_ON || action == WORMNAT2_OFF) {
        return action == WORMNAT2_ON;
    }

    return std::nullopt;
}

std::optional<HostMode> host_mode_chosen(std::string_view action) {
    if (!action.starts_with(MODE_ACTION)) {
        return std::nullopt;
    }

    const std::string_view key = action.substr(MODE_ACTION.size());
    const auto found = std::ranges::find(HOST_MODES, key, [](HostMode mode) { return host_mode_key(mode); });
    if (found == HOST_MODES.end()) {
        return std::nullopt;
    }

    return *found;
}

std::optional<bool> host_zone_chosen(std::string_view action) {
    if (action == ZONE_ON || action == ZONE_OFF) {
        return action == ZONE_ON;
    }

    return std::nullopt;
}

}  // namespace wh::app
