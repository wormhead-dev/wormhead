// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/input/events.hh>
#include <wh/sdl/input/gamepads.hh>
#include <wh/ui/input.hh>

#include <bitset>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace wh::ui {

// SDL's events as the interface's input. The keyboard's keys the pages react
// to are keys, by the key the layout names, so Ctrl+C is where the layout has
// its C; typed text is text, and the mouse is the pointer. The gamepads are
// actions: the d-pad and the left stick past half way are the directions,
// South accepts, East goes back, the shoulders go through the tabs, the
// triggers past half way through a page's sections, and North, West and
// Menu are the page's own extra actions. An action is down while
// any gamepad holds it, and the direction pressed last repeats while it's
// held.
class UIInput {
public:
    // How long a direction is held before it repeats, and then how often, in
    // milliseconds.
    static constexpr std::uint64_t REPEAT_DELAY = 400;
    static constexpr std::uint64_t REPEAT_INTERVAL = 100;
    // How far the stick is pushed before it's a direction: half way, as the
    // game takes it.
    static constexpr std::int16_t STICK_THRESHOLD = 16384;
    // How far a trigger is pulled before it's held: half way too.
    static constexpr std::int16_t TRIGGER_THRESHOLD = 16384;

    // The interface's events SDL's event is, in order; none for what the
    // pages don't react to.
    [[nodiscard]] static std::vector<Event> apply(const sdl::KeyChanged& changed);
    [[nodiscard]] static std::vector<Event> apply(const sdl::TextTyped& typed);
    [[nodiscard]] static std::vector<Event> apply(const sdl::MouseButtonChanged& changed);
    [[nodiscard]] static std::vector<Event> apply(const sdl::MouseMoved& moved);
    [[nodiscard]] static std::vector<Event> apply(const sdl::MouseWheel& turned);
    [[nodiscard]] static std::vector<Event> apply(const sdl::MouseLeft& left);
    [[nodiscard]] std::vector<Event> apply(const sdl::GamepadButtonChanged& changed);
    [[nodiscard]] std::vector<Event> apply(const sdl::GamepadAxisMoved& moved);
    // A removed gamepad lets go of every action it held.
    [[nodiscard]] std::vector<Event> apply(const sdl::GamepadConnected& connected);

    // The repeat due at `now`, in milliseconds as sdl::ticks counts them, if
    // one is. A direction's repeats start counting at the first call after
    // it's pressed.
    [[nodiscard]] std::optional<ActionChanged> repeat(std::uint64_t now);
    // The direction held stops repeating, until a direction is pressed again.
    void stop_repeat();

private:
    // An action's holders: the button and the stick or trigger of every
    // gamepad.
    static constexpr std::size_t GAMEPADS = sdl::Gamepads::SLOTS;
    static constexpr std::size_t HOLDERS = GAMEPADS * 2;

    std::vector<Event> hold(UIAction action, std::size_t holder, bool down);
    std::vector<Event> stick(std::uint8_t gamepad, UIAction negative, UIAction positive, std::int16_t value);
    std::vector<Event> trigger(std::uint8_t gamepad, UIAction action, std::int16_t value);

    // Each action pressed so far, and what holds it now.
    std::map<UIAction, std::bitset<HOLDERS>> holders_;
    // The direction pressed last, while it's held, and when it repeats next.
    std::optional<UIAction> repeating_;
    std::optional<std::uint64_t> next_repeat_;
};

}  // namespace wh::ui
