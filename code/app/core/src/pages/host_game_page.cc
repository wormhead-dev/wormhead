// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/host_game_page.hh>

#include <online/host_place.hh>
#include <pages/field_text.hh>

#include <spdlog/spdlog.h>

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
// The Rules switch's.
constexpr std::string_view RULES_WA = "host:rules:wa";
constexpr std::string_view RULES_WORMHEAD = "host:rules:wormhead";
// The Turn mode switch's, shown under WORMHEAD rules.
constexpr std::string_view TURN_MODE_SEQUENTIAL = "host:turn-mode:sequential";
constexpr std::string_view TURN_MODE_SIMULTANEOUS = "host:turn-mode:simultaneous";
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

}  // namespace

rmlui::PageValues host_game_values(const HostGameShown& shown) {
    const bool opening = shown.opening && wormnet::is_opening(shown.opening->status);
    return {
        {"room", std::string(shown.room.value_or(LOCAL_NETWORK_NAME))},
        {"local", !shown.room},
        {"name", std::string(shown.name)},
        {"password", std::string(shown.password)},
        {"wormnat2", shown.wormnat2},
        {"port", std::to_string(shown.port)},
        {"wormhead_rules", shown.wormhead_rules},
        {"turn_mode_simultaneous", shown.turn_mode == assets::WormheadTurnMode::SIMULTANEOUS},
        {"opening", opening},
        {"opening_name", std::string(opening ? shown.opening->name : std::string_view{})},
        {"opening_status", opening_status(shown)},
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
    ui.set_page_class(HOST_WORMHEAD_RULES_CLASS, shown.wormhead_rules);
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

std::optional<bool> host_rules_chosen(std::string_view action) {
    if (action == RULES_WA || action == RULES_WORMHEAD) {
        return action == RULES_WORMHEAD;
    }

    return std::nullopt;
}

std::optional<assets::WormheadTurnMode> turn_mode_chosen(std::string_view action) {
    if (action == TURN_MODE_SEQUENTIAL) {
        return assets::WormheadTurnMode::SEQUENTIAL;
    }

    if (action == TURN_MODE_SIMULTANEOUS) {
        return assets::WormheadTurnMode::SIMULTANEOUS;
    }

    return std::nullopt;
}

}  // namespace wh::app
