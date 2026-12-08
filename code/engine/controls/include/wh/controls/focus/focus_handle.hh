// SPDX-License-Identifier: GPL-3.0-or-later
// A place in a focus stack (focus_stack.hh): one of its sixteen handles, or
// none. WA.exe keeps them as plain numbers in the objects that hold them.
#pragma once

#include <cstdint>

namespace wh::controls {

class FocusHandle {
public:
    constexpr FocusHandle() = default;

    [[nodiscard]] static constexpr FocusHandle of(std::int16_t value) {
        FocusHandle handle;
        handle.value_ = value;
        return handle;
    }

    [[nodiscard]] constexpr bool held() const { return value_ >= 0; }

    // WA.exe's number for it: 0..15, -1 for none.
    [[nodiscard]] constexpr std::int32_t value() const { return value_; }

    friend constexpr bool operator==(const FocusHandle&, const FocusHandle&) = default;

private:
    std::int32_t value_ = -1;
};

}  // namespace wh::controls
