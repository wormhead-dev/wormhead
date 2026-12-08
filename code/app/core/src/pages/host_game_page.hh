// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

// The data model the Host a game page (pages/host-game.rml) reads.
inline constexpr std::string_view HOST_GAME_MODEL = "host";
// What the page's HOST GAME asks for: the game opened.
inline constexpr std::string_view OPEN_GAME_ACTION = "host:open";
// The page class of a game on the local network.
inline constexpr std::string_view HOST_LOCAL_CLASS = "host-local";

// What the page shows: the room the game is hosted in, as "#AnythingGoes",
// or none on the local network; its fields' texts; whether a game in a room
// goes through WormNAT2; and the port players connect to.
struct HostGameShown {
    std::optional<std::string_view> room;
    std::string_view name;
    std::string_view password;
    bool wormnat2 = true;
    std::uint16_t port = 0;
};

// The page's values: `room`, the room's name or LOCAL_NETWORK_NAME;
// `local`, whether the game is hosted on the local network; `name`,
// `password`, `wormnat2` and `port`.
[[nodiscard]] rmlui::PageValues host_game_values(const HostGameShown& shown);

// The page's model, with nothing chosen, and `about`, the text that names
// the lit control, empty: the page sets it itself as the focus moves. Made
// once, before the page shows.
[[nodiscard]] std::expected<void, std::string> add_host_game_model(rmlui::UI& ui);

// The page shows `shown`. On the local network, where there is no WormNAT2
// switch, every page has the class HOST_LOCAL_CLASS, so the keys go past it.
void show_host_game(rmlui::UI& ui, const HostGameShown& shown);

// What the game's name's field says as it is typed in, from its action; none
// for any other action.
[[nodiscard]] std::optional<std::string> game_name_typed(std::string_view action);

// What the password's field says as it is typed in, from its action; none
// for any other action.
[[nodiscard]] std::optional<std::string> password_typed(std::string_view action);

// Whether the WormNAT2 switch was set on or off, from its action; none for
// any other action.
[[nodiscard]] std::optional<bool> wormnat2_chosen(std::string_view action);

}  // namespace wh::app
