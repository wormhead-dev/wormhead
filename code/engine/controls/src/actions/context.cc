// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/actions/context.hh>

#include <array>
#include <utility>

namespace wh::controls {

namespace {

constexpr std::array<std::string_view, CONTEXT_COUNT> NAMES{"game", "match",  "cursor", "panel", "camera",
                                                            "hud",  "replay", "chat",   "menu",  "pointer"};

}  // namespace

std::string_view context_name(Context context) { return NAMES[std::to_underlying(context)]; }

std::optional<Context> context_named(std::string_view name) {
    for (std::size_t context = 0; context < NAMES.size(); ++context) {
        if (NAMES[context] == name) {
            return static_cast<Context>(context);
        }
    }

    return std::nullopt;
}

}  // namespace wh::controls
