// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/field_text.hh>

#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

std::optional<std::string> field_text(std::string_view action, std::string_view field) {
    if (!action.starts_with(field)) {
        return std::nullopt;
    }

    return std::string(action.substr(field.size()));
}

}  // namespace wh::app
