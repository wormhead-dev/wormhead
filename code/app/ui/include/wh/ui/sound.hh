// SPDX-License-Identifier: GPL-3.0-or-later
// The sounds the interface asks to be heard, the ones Worms Armageddon's
// front end has for its buttons. The pages' library says when; the app plays
// them.
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace wh::ui {

enum class Sound : std::uint8_t {
    HOVER,    // the focus came onto a control
    CLICK,    // a control pressed
    REFUSED,  // a press on a control that is off
    YES,      // a dialog's OK or Yes pressed
    NO,       // a dialog's No or Cancel pressed
};

// The sound a page's `sound` attribute names for a press: "click",
// "refused", "yes" or "no". None for any other name.
[[nodiscard]] std::optional<Sound> sound_named(std::string_view name);

}  // namespace wh::ui
