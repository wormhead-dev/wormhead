// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>
#include <wh/wormnet/hosted_game.hh>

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
// What the opening window's CANCEL asks for: closing the opening game.
inline constexpr std::string_view CANCEL_OPEN_ACTION = "host:cancel";
inline constexpr std::string_view HOST_RULES_ID = "host-rules";
inline constexpr std::string_view HOST_TURN_MODE_ID = "host-turn-mode";
inline constexpr std::string_view HOST_OPEN_ID = "host-open";
inline constexpr std::string_view HOST_OPENING_CANCEL_ID = "host-opening-cancel";
// The page class of a game on the local network, with WORMHEAD rules chosen,
// and while a game is opening.
inline constexpr std::string_view HOST_LOCAL_CLASS = "host-local";
inline constexpr std::string_view HOST_WORMHEAD_RULES_CLASS = "host-wormhead-rules";
inline constexpr std::string_view HOST_OPENING_CLASS = "host-opening";

// What Host a game's opening window shows while a WormNET game connects.
struct HostOpening {
    std::string_view name;
    wormnet::HostedStatus status = wormnet::HostedStatus::REACHING_PROXY;
};

// What the page shows: the room the game is hosted in, as "#AnythingGoes",
// or none on the local network; its fields' texts; whether a game in a room
// goes through WormNAT2; the port players connect to; whether WORMHEAD rules
// are chosen instead of WA compatibility; the turn mode used under WORMHEAD
// rules; and `opening` while a hosted game is reaching WormNAT2 or listing on
// WormNET.
struct HostGameShown {
    std::optional<std::string_view> room;
    std::string_view name;
    std::string_view password;
    bool wormnat2 = true;
    std::uint16_t port = 0;
    bool wormhead_rules = false;
    assets::WormheadTurnMode turn_mode = assets::WormheadTurnMode::SIMULTANEOUS;
    std::optional<HostOpening> opening;
};

// The page's values: `room`, the room's name or LOCAL_NETWORK_NAME;
// `local`, whether the game is hosted on the local network; `name`,
// `password`, `wormnat2`, `port`, `wormhead_rules`, `turn_mode_simultaneous`,
// `opening`, `opening_name` and `opening_status`.
[[nodiscard]] rmlui::PageValues host_game_values(const HostGameShown& shown);

// The page's model, with nothing chosen, and `about`, the text that names
// the lit control, empty: the page sets it itself as the focus moves. Made
// once, before the page shows.
[[nodiscard]] std::expected<void, std::string> add_host_game_model(rmlui::UI& ui);

// The page shows `shown`. On the local network, where there is no WormNAT2
// switch, every page has the class HOST_LOCAL_CLASS, so the keys go past it;
// under WORMHEAD rules, every page has HOST_WORMHEAD_RULES_CLASS so the keys
// stop at Turn mode; while opening, every page has HOST_OPENING_CLASS so
// controls behind the opening window stay out of focus.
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

// Whether the Rules switch chose WORMHEAD rules (true) or WA compatibility
// (false), from its action; none for any other action.
[[nodiscard]] std::optional<bool> host_rules_chosen(std::string_view action);

// Which turn mode the Turn mode switch chose, from its action; none for any
// other action.
[[nodiscard]] std::optional<assets::WormheadTurnMode> turn_mode_chosen(std::string_view action);

}  // namespace wh::app
