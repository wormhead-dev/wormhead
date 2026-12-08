// SPDX-License-Identifier: GPL-3.0-or-later
// The match's pointing device: motion and three buttons, read the way WA.exe's
// pointer reads them. A button is reported while it is down until a reader
// consumes it; then it is not reported again until a read sees it up. Each
// button is a list of controls, down while any of them is: the mouse's own by
// default, and a gamepad's buttons may stand in besides (MatchInput adds the
// POINTER_* actions' controls).
#pragma once

#include <wh/controls/devices/devices.hh>
#include <wh/controls/devices/pointer_button.hh>
#include <wh/controls/devices/pointer_buttons.hh>
#include <wh/controls/devices/pointer_reading.hh>
#include <wh/controls/events/control.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace wh::controls {

class Pointer {
public:
    // The controls that are the button, any of them down holding it.
    void set_controls(PointerButton button, std::vector<Control> controls);

    [[nodiscard]] std::span<const Control> controls(PointerButton button) const;

    // One of the button's controls is down.
    [[nodiscard]] bool held(const Devices& devices, PointerButton button) const;

    // The motion since the last commit and the buttons down and not consumed; a
    // button the read sees up may be reported again.
    [[nodiscard]] PointerReading read(const Devices& devices);
    // Of `buttons`, those down are not reported again until a read sees them
    // up.
    void consume(const Devices& devices, PointerButtons buttons);
    // The motion is used up.
    static void commit(Devices& devices);

    // The buttons a read may report.
    [[nodiscard]] PointerButtons armed() const { return PointerButtons::from_bits(armed_); }

    friend bool operator==(const Pointer&, const Pointer&) = default;

private:
    [[nodiscard]] std::uint32_t down(const Devices& devices) const;

    [[nodiscard]] static std::size_t index(PointerButton button);

    std::array<std::vector<Control>, POINTER_BUTTON_COUNT> controls_{std::vector{Control(MouseButton::LEFT)},
                                                                     std::vector{Control(MouseButton::RIGHT)},
                                                                     std::vector{Control(MouseButton::MIDDLE)}};
    // Built as all ones, as the game builds it.
    std::uint32_t armed_ = 0xFFFFFFFF;
};

}  // namespace wh::controls
