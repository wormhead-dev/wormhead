// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>

namespace wh::app {

// How large a match shows on its screen, in notches of a quarter of a
// doubling: from WA.exe's own size, a screen pixel a pixel, to eight times
// as large. The scale shown eases toward the notch stepped to, so the match
// grows and shrinks smoothly through every scale between; zoomed in, it is
// drawn on a smaller picture, which holds less of the map, and its HUD
// keeps its size (MatchScreen, gpu::zoom_view).
class MatchZoom {
public:
    static constexpr std::int32_t NOTCHES_A_DOUBLING = 4;
    static constexpr std::int32_t MOST_NOTCH = 3 * NOTCHES_A_DOUBLING;
    // The scale at the last notch.
    static constexpr double MOST_SCALE = 1 << (MOST_NOTCH / NOTCHES_A_DOUBLING);
    static_assert(MOST_NOTCH % NOTCHES_A_DOUBLING == 0, "the last notch is a whole doubling");
    // The ease's time constant: the scale shown closes all but a third of
    // the way to its notch in this many milliseconds.
    static constexpr double EASE_MS = 60.0;
    // A way held zooms a notch at once, and after this long on at
    // HELD_NOTCHES_A_SECOND.
    static constexpr std::uint64_t HOLD_DELAY_MS = 250;
    static constexpr double HELD_NOTCHES_A_SECOND = 8.0;

    enum class Way : std::uint8_t {
        CLOSER,
        FARTHER
    };

    // `notches` further in (above 0) or back out (below), from the nearest
    // notch to where the zoom is going, as far as its notches go.
    void step(std::int32_t notches);

    // `way` pressed, a notch at once and on while held, or let go: the zoom
    // goes on to the next notch that way. Letting go of a way not held does
    // nothing.
    void hold(Way way, bool down);

    // The scale shown eased toward its notch, and a way held moved on, by
    // the time since the call before: `now_ms` the app's milliseconds.
    void advance(std::uint64_t now_ms);

    // How many of the screen's pixels a side each of the match's shows as
    // now: 1 unzoomed.
    [[nodiscard]] double scale() const;

    [[nodiscard]] bool zoomed() const { return shown_ > 0.0; }

private:
    // The notch the zoom goes to, between whole ones while a way is held,
    // and the notches shown now on the way to it.
    double aim_ = 0.0;
    double shown_ = 0.0;
    std::optional<Way> held_;
    // How long the way has been held.
    std::uint64_t held_ms_ = 0;
    std::optional<std::uint64_t> last_ms_;
};

}  // namespace wh::app
