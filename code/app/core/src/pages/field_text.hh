// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

// What a field for text holds, from the action it asks for as the player
// types in it or sends it: "host:name:Ola" for the `field` "host:name:" is
// "Ola". None for any other action.
[[nodiscard]] std::optional<std::string> field_text(std::string_view action, std::string_view field);

}  // namespace wh::app
