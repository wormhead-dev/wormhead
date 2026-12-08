// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/map_library_page.hh>

#include <pages/match_map_page.hh>

#include <wh/assets/landgen/land_builder.hh>
#include <wh/rmlui/page_values.hh>

#include <spdlog/spdlog.h>

#include <charconv>
#include <cstddef>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace wh::app {

namespace {

constexpr std::string_view LIBRARY_ACTION = "library:";
constexpr std::string_view ROW_KEY = "m";
constexpr std::string_view ROW_ID = "library-";

// The number after `prefix` in `text`, which holds nothing else.
std::optional<std::size_t> number_after(std::string_view text, std::string_view prefix) {
    if (!text.starts_with(prefix)) {
        return std::nullopt;
    }

    const std::string_view number = text.substr(prefix.size());
    std::size_t place = 0;
    const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), place);
    if (number.empty() || error != std::errc() || end != number.data() + number.size()) {
        return std::nullopt;
    }

    return place;
}

}  // namespace

rmlui::PageValues map_library_values(std::span<const std::string_view> maps, std::optional<std::string_view> chosen,
                                     bool over_lobby) {
    rmlui::PageRows rows;
    for (std::size_t place = 0; place < maps.size(); ++place) {
        const std::string_view name = maps[place];
        rows.push_back({
            {"key", std::format("{}{}", ROW_KEY, place)},
            {"name", std::string(name)},
            {"action", std::format("{}{}", LIBRARY_ACTION, place)},
            {"cavern", assets::named_map_cavern(name)},
            {"chosen", chosen == name},
        });
    }

    return {
        {"rows", std::move(rows)},
        {"count_note", maps.size() == 1 ? std::string("1 map") : std::format("{} maps", maps.size())},
        {"chosen_line", std::string(over_lobby ? "The game's map" : "The match's map")},
        {"back_hint", std::string(over_lobby ? "Back to the lobby" : "Back to Match setup")},
    };
}

std::expected<void, std::string> add_map_library_model(rmlui::UI& ui) {
    rmlui::PageValues values = map_library_values({}, std::nullopt, false);
    values.merge(match_map_values(nullptr));
    values.emplace("lit", std::string());
    return ui.add_model(MAP_LIBRARY_MODEL, values);
}

void show_map_library(rmlui::UI& ui, std::span<const std::string_view> maps, std::optional<std::string_view> chosen,
                      bool over_lobby) {
    for (const auto& [name, value] : map_library_values(maps, chosen, over_lobby)) {
        if (const auto set = ui.set_value(MAP_LIBRARY_MODEL, name, value); !set) {
            spdlog::error("the Map library can't show {}: {}", name, set.error());
        }
    }
}

std::string library_row_id(std::size_t place) { return std::format("{}{}", ROW_ID, place); }

std::optional<std::size_t> library_map_chosen(std::string_view action) { return number_after(action, LIBRARY_ACTION); }

std::optional<std::size_t> library_map_lit(std::string_view key) { return number_after(key, ROW_KEY); }

}  // namespace wh::app
