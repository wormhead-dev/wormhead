// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/host_game_page.hh>

#include <online/host_place.hh>
#include <pages/field_text.hh>

#include <spdlog/spdlog.h>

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
constexpr std::string_view ABOUT = "about";

}  // namespace

rmlui::PageValues host_game_values(const HostGameShown& shown) {
    return {
        {"room", std::string(shown.room.value_or(LOCAL_NETWORK_NAME))},
        {"local", !shown.room},
        {"name", std::string(shown.name)},
        {"password", std::string(shown.password)},
        {"wormnat2", shown.wormnat2},
        {"port", std::to_string(shown.port)},
    };
}

std::expected<void, std::string> add_host_game_model(rmlui::UI& ui) {
    rmlui::PageValues values = host_game_values({});
    values.emplace(ABOUT, std::string());
    return ui.add_model(HOST_GAME_MODEL, values);
}

void show_host_game(rmlui::UI& ui, const HostGameShown& shown) {
    for (const auto& [name, value] : host_game_values(shown)) {
        if (const auto set = ui.set_value(HOST_GAME_MODEL, name, value); !set) {
            spdlog::error("Host a game can't show {}: {}", name, set.error());
        }
    }

    ui.set_page_class(HOST_LOCAL_CLASS, !shown.room);
}

std::optional<std::string> game_name_typed(std::string_view action) { return field_text(action, NAME_ACTION); }

std::optional<std::string> password_typed(std::string_view action) { return field_text(action, PASSWORD_ACTION); }

std::optional<bool> wormnat2_chosen(std::string_view action) {
    if (action == WORMNAT2_ON || action == WORMNAT2_OFF) {
        return action == WORMNAT2_ON;
    }

    return std::nullopt;
}

}  // namespace wh::app
