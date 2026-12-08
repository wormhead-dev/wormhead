// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/devices/pointer.hh>

#include <algorithm>
#include <bit>
#include <utility>

namespace wh::controls {

std::size_t Pointer::index(PointerButton button) {
    return static_cast<std::size_t>(std::countr_zero(std::to_underlying(button)));
}

void Pointer::set_controls(PointerButton button, std::vector<Control> controls) {
    controls_[index(button)] = std::move(controls);
}

std::span<const Control> Pointer::controls(PointerButton button) const { return controls_[index(button)]; }

bool Pointer::held(const Devices& devices, PointerButton button) const {
    return std::ranges::any_of(controls_[index(button)], [&devices](Control control) { return devices.down(control); });
}

std::uint32_t Pointer::down(const Devices& devices) const {
    std::uint32_t bits = 0;

    for (const PointerButton button : {PointerButton::PRIMARY, PointerButton::SECONDARY, PointerButton::TERTIARY}) {
        if (held(devices, button)) {
            bits |= std::to_underlying(button);
        }
    }

    return bits;
}

PointerReading Pointer::read(const Devices& devices) {
    const std::uint32_t held = down(devices);
    const PointerReading reading{.motion = devices.motion(), .buttons = PointerButtons::from_bits(held & armed_)};
    armed_ |= ~held;
    return reading;
}

void Pointer::consume(const Devices& devices, PointerButtons buttons) { armed_ &= ~(buttons.bits() & down(devices)); }

void Pointer::commit(Devices& devices) { static_cast<void>(devices.take_motion()); }

}  // namespace wh::controls
