// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <overlays/toast.hh>
#include <screens/simultaneous_round_loop.hh>

#include <wh/protocol/session/round_messages.hh>
#include <wh/rmlui/ui.hh>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace wh::app {

// What the simultaneous round overlay shows: that the player's turn is being
// recorded, with a countdown from what is left in milliseconds while a clock
// runs, or "Waiting for the others" while waiting on peers.
struct SimultaneousHudState {
    std::optional<std::uint64_t> remaining_ms;
    bool waiting = false;
    bool recording = false;

    bool operator==(const SimultaneousHudState&) const = default;
};

// A peer fault paired with that peer's display name (empty falls back to the
// 1-based player slot label).
struct RoundFaultNotice {
    std::uint8_t peer = 0;
    std::string name;
    protocol::session::RoundPeerFault fault = protocol::session::RoundPeerFault::INVALID_REVEAL;
};

// How a notice names the player of slot `peer`: `name`, or the slot's number for
// a player without one.
[[nodiscard]] std::string player_label(std::uint8_t peer, const std::string& name);

// Formats one or more simultaneous-round peer faults into a player-facing toast.
[[nodiscard]] Toast::Words round_fault_toast(std::span<const RoundFaultNotice> faults);

// Tells the player that the matches of the players `names` have parted from this
// machine's.
[[nodiscard]] Toast::Words parted_toast(std::span<const std::string> names);

// Tells the player that the others don't see their turn, or not all of it, or
// that it ended before its time.
[[nodiscard]] Toast::Words lost_turn_toast(const LostTurn& lost);

// Non-interactive top-centre overlay shown during simultaneous online rounds
// (pages/simultaneous-hud.rml, on the overlay layer): shows the recording
// countdown in whole seconds (ceiling) or "Waiting for the others".
class SimultaneousHud {
public:
    static constexpr std::string_view MODEL = "simultaneous_hud";
    static constexpr std::string_view WAITING_TEXT = "Waiting for the others";
    static constexpr std::string_view RECORDING_TEXT = "Recording";

    // Adds the overlay's data model once, before the page is first shown.
    [[nodiscard]] static std::expected<void, std::string> add_model(rmlui::UI& ui);

    explicit SimultaneousHud(std::filesystem::path page_file);

    // Shows, updates or hides the overlay according to `state`. Safe to call
    // every frame: writes to RmlUi only when the visible text or state changes.
    void follow(rmlui::UI& ui, const SimultaneousHudState& state);

    [[nodiscard]] bool shown() const { return shown_; }

private:
    std::filesystem::path page_file_;
    std::string text_;
    bool waiting_ = false;
    bool shown_ = false;
};

}  // namespace wh::app
