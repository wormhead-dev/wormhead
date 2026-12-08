// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/scheme_texts.hh>

#include <wh/match_setup/quick_options.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace wh::app {

namespace {

using match_setup::QuickOption;

// A quick option by its name in the model.
struct QuickValue {
    QuickOption option;
    std::string_view value;
};

constexpr std::array<QuickValue, 6> QUICK_VALUES{{
    {.option = QuickOption::TURN_TIME, .value = "turn_time"},
    {.option = QuickOption::ROUND_TIME, .value = "round_time"},
    {.option = QuickOption::WINS, .value = "wins"},
    {.option = QuickOption::WORM_SELECT, .value = "worm_select"},
    {.option = QuickOption::WORM_ENERGY, .value = "worm_energy"},
    {.option = QuickOption::PLACING_WORMS, .value = "placing_worms"},
}};

constexpr std::array<std::string_view, 3> WORM_SELECT_NAMES{"Off", "On", "Random"};
constexpr std::array<std::string_view, 2> PLACING_NAMES{"Automatic", "Manual"};
constexpr std::array<std::int32_t, 7> WINS_SHOWN{0, 1, 2, 3, 5, 7, 9};

// The text the option's stepper shows for its byte.
std::string quick_text(QuickOption option, std::uint8_t byte) {
    const std::int32_t shown = match_setup::shown_quick_option(option, byte);
    // The options shown as pictures count from 0.
    const auto picture = [shown] { return static_cast<std::size_t>(shown); };
    switch (option) {
    case QuickOption::TURN_TIME:
        return shown < 0 ? std::string("Infinite") : std::format("{} s", shown);
    case QuickOption::ROUND_TIME:
        return shown < 0 ? std::format("{} s", -shown) : std::format("{} min", shown);
    case QuickOption::WINS:
        return std::to_string(WINS_SHOWN.at(picture()));
    case QuickOption::WORM_SELECT:
        return std::string(WORM_SELECT_NAMES.at(picture()));
    case QuickOption::WORM_ENERGY:
        return std::to_string(shown);
    case QuickOption::PLACING_WORMS:
        return std::string(PLACING_NAMES.at(picture()));
    }

    return std::to_string(shown);
}

}  // namespace

rmlui::PageValues scheme_values(const game::MatchScheme& scheme) {
    rmlui::PageValues values{{"scheme_name", scheme.name()},
                             {"scheme_builtin", scheme.builtin() != game::MatchScheme::CUSTOM}};
    for (const QuickValue& quick : QUICK_VALUES) {
        values.emplace(quick.value, quick_text(quick.option, scheme.quick_option(quick.option)));
    }

    return values;
}

rmlui::PageValues no_scheme_values() {
    rmlui::PageValues values{{"scheme_name", std::string()}, {"scheme_builtin", false}};
    for (const QuickValue& quick : QUICK_VALUES) {
        values.emplace(quick.value, std::string());
    }

    return values;
}

}  // namespace wh::app
