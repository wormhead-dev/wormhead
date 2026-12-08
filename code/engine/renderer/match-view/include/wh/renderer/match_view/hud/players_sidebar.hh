// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's players' sidebar beside the chat panel (redrawn
// every 150 frames into its own picture): a slot for each player, in columns,
// with its name in a font for its state, a square for each of its teams, and in
// a network game or a played-back recording its frame label ("F%d:") and a bar
// for how far behind it runs; then labelled squares for the slots past the
// players.
#pragma once

#include <wh/renderer/raster/indexed_surface.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>

namespace wh::renderer::match_view {

// The display driver's string drawing into the sidebar within
// its clip, as the chat panel's line box asks it; it fails on a font outside
// the driver's table.
class SidebarText {
public:
    struct Size {
        std::int32_t width = 0;
        std::int32_t height = 0;
    };

    virtual ~SidebarText() = default;

    [[nodiscard]] virtual std::optional<Size> draw(std::int32_t font, renderer::IndexedSurface& sidebar, std::int32_t x,
                                                   std::int32_t y, std::string_view text) = 0;

protected:
    SidebarText() = default;
    SidebarText(const SidebarText&) = default;
    SidebarText(SidebarText&&) = default;
    SidebarText& operator=(const SidebarText&) = default;
    SidebarText& operator=(SidebarText&&) = default;
};

// One player (the settings' participants, 80 bytes a player, and what the
// engine keeps for each player).
struct SidebarPlayer {
    std::string_view name{};
    // The network session's answers.
    bool dropped = false;
    bool present = false;
    std::int32_t lag_sent = 0;      // frames behind
    std::int32_t lag_received = 0;
    bool labelled = false;          // the frame label, not the bar
    bool label_alert = false;       // the label in the alert font
    std::int32_t bar = 0;           // the bar's share, in hundredths
    bool waiting = false;           // the match's waiting flag for the player
};

// A team's square: its player (the roster record's player) and its colour
// (the record's colour, an index into the colours below).
struct SidebarTeam {
    std::int8_t player = 0;
    std::uint8_t colour = 0;
};

struct SidebarScene {
    bool session = false;            // a network game
    std::int32_t own_player = 0;     // the settings' local_player: left out in a network game
    std::span<const SidebarPlayer> players{};
    std::span<const SidebarTeam> teams{};  // the settings' team_count of them
    // The slots past the players, ended by a negative one: from 16 on, a
    // labelled square of colour value - 16 (WA.exe reads the UI colour at the
    // value itself).
    std::span<const std::int32_t> extra_slots{};
    // The fonts: plain, alert, dropped, lagging
    std::int32_t plain_font = 0;
    std::int32_t alert_font = 0;
    std::int32_t dropped_font = 0;
    std::int32_t lagging_font = 0;
    std::int32_t blank_rows = 0;       // the cleared rows, less one
    std::int32_t slots_down = 0;       // a column's slots, less one
    std::int32_t column_width = 0;
    std::int32_t line_height = 0;
    bool playback = false;
    std::int32_t playback_speed = 0;
    bool show_waiting = false;         // the settings' peers
    std::uint16_t lag_limit = 0;       // the settings' lag_wait_seconds: frames, less 10, times 50
    std::int32_t backdrop_colour = 0;
    std::int32_t bar_colour = 0;
    // The UI palette indices.
    std::span<const std::int32_t> colours{};
};

enum class SidebarError : std::uint8_t {
    // A font outside the driver's table: WA.exe draws on with the sizes it
    // last had.
    TEXT_NO_FONT,
    // A colour index past the match's tables: WA.exe reads the bytes there.
    COLOUR_OUTSIDE,
    // A column of no slots (a count of -1): WA.exe's division faults.
    SLOT_DIVIDE_FAULT,
};

// The sidebar's drawing. The sidebar's clip is set to each slot as it is drawn
// and left as the whole picture.
[[nodiscard]] std::expected<void, SidebarError> draw_players_sidebar(const SidebarScene& scene,
                                                                     renderer::IndexedSurface& sidebar,
                                                                     SidebarText& text);

}  // namespace wh::renderer::match_view
