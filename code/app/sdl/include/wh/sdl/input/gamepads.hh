// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/input/events.hh>

#include <SDL3/SDL_events.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

namespace wh::sdl {

// SDL's gamepad subsystem, held as Video holds video, and the gamepads it opens.
// A gamepad SDL connects gets the lowest free slot, its number in the gamepad events,
// and keeps it until it's removed; a gamepad past the last slot stays closed.
class Gamepads {
public:
    // As many as the game keeps.
    static constexpr std::size_t SLOTS = 8;

    Gamepads();
    Gamepads(Gamepads&& other) noexcept;
    Gamepads& operator=(Gamepads&&) = delete;
    // Closes the gamepads, then lets go of the subsystem.
    ~Gamepads();

private:
    struct Slots;

    friend std::optional<Event> poll_event(Gamepads& gamepads);
    friend std::optional<Event> wait_event(Gamepads& gamepads, std::optional<std::uint64_t> until_ms);

    // The gamepad event SDL's event is, opening a gamepad as SDL connects it and
    // closing it as it's removed; none for another event, for a gamepad with no
    // slot, or for an axis at the value it had. SDL repeats an axis's value,
    // and sends every axis when one moves.
    [[nodiscard]] std::optional<Event> gamepad_event(const SDL_Event& event);

    std::unique_ptr<Slots> slots_;
    bool held_;
};

}  // namespace wh::sdl
