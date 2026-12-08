// SPDX-License-Identifier: GPL-3.0-or-later
// A set of the pointing device's three buttons, held as WA.exe's bits.
#pragma once

#include <wh/controls/devices/pointer_button.hh>

#include <cstdint>

namespace wh::controls {

class PointerButtons {
public:
    constexpr PointerButtons() = default;

    [[nodiscard]] static constexpr PointerButtons from_bits(std::uint32_t bits) {
        PointerButtons buttons;
        buttons.bits_ = bits & ALL_BITS;
        return buttons;
    }

    [[nodiscard]] static constexpr PointerButtons all() { return from_bits(ALL_BITS); }

    [[nodiscard]] constexpr bool has(PointerButton button) const {
        return (bits_ & static_cast<std::uint32_t>(button)) != 0;
    }

    [[nodiscard]] constexpr std::uint32_t bits() const { return bits_; }

    friend constexpr bool operator==(const PointerButtons&, const PointerButtons&) = default;

private:
    static constexpr std::uint32_t ALL_BITS = 7;
    std::uint32_t bits_ = 0;
};

}  // namespace wh::controls
