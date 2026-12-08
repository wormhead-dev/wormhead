// SPDX-License-Identifier: GPL-3.0-or-later
// Who has a device's attention: holders in priority order, the top one acting.
// WA.exe keeps three of these for a match (the pointer's, the turn's and the
// keyboard's), and the parts of a match that take input hold places in them:
// the turn's team at 2 in the keyboard's and the turn's when its turn starts
// and at 2 in the pointer's while it aims with the cursor, the manager at 1 in
// the keyboard's, the weapon panel at 4 in the pointer's, the engine's own keys
// at 3, 5 and 6. A part acts on input only while its place is on top. A new
// holder goes in before every holder of its priority or lower.
#pragma once

#include <wh/controls/focus/focus_handle.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::controls {

// The places WA.exe's own parts take, lowest first: the manager's in the
// pointer's stack, below every other; the manager's in the keyboard's; the
// turn's team's in the keyboard's, the turn's and the pointer's; the chat
// line's pointer; the weapon panel's pointer; the chat line's keyboard; the
// engine's Escape menu, in the pointer's and the keyboard's while it is open,
// over every other.
inline constexpr std::int16_t MANAGER_POINTER_PRIORITY = 0;
inline constexpr std::int16_t MANAGER_PRIORITY = 1;
inline constexpr std::int16_t TEAM_PRIORITY = 2;
inline constexpr std::int16_t CHAT_POINTER_PRIORITY = 3;
inline constexpr std::int16_t PANEL_PRIORITY = 4;
inline constexpr std::int16_t CHAT_KEYBOARD_PRIORITY = 5;
inline constexpr std::int16_t PAUSE_MENU_PRIORITY = 6;

class FocusStack {
public:
    static constexpr std::size_t CAPACITY = 16;

    FocusStack();

    // A place below every holder of a higher priority; none when all sixteen
    // are held.
    [[nodiscard]] FocusHandle acquire(std::int16_t priority);
    // The place is given up and the handle becomes none; a handle the stack
    // does not hold is left as it is.
    void release(FocusHandle& handle);
    // The place's position from the top, -1 when the stack does not hold it.
    [[nodiscard]] std::int32_t position(FocusHandle handle) const;

    [[nodiscard]] bool on_top(FocusHandle handle) const { return position(handle) == 0; }

    [[nodiscard]] std::size_t size() const { return used_count_; }

    // The places held, from the top: what the weapon panel's drawing reads.
    [[nodiscard]] std::span<const std::int16_t> holders() const { return std::span(holders_).first(used_count_); }

    friend bool operator==(const FocusStack&, const FocusStack&) = default;

private:
    std::array<std::int16_t, CAPACITY> free_{};
    std::size_t free_count_ = CAPACITY;
    std::array<std::int16_t, CAPACITY> priorities_{};
    std::array<std::int16_t, CAPACITY> holders_{};
    std::size_t used_count_ = 0;
};

}  // namespace wh::controls
