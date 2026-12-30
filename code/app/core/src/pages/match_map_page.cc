// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/match_map_page.hh>

#include <pages/match_setup_page.hh>

#include <wh/assets/maps/map.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/picture.hh>
#include <wh/rmlui/ui.hh>

#include <spdlog/spdlog.h>

#include <cstddef>
#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace wh::app {

namespace {

std::string places_text(std::size_t places) {
    return places == 1 ? std::string("1 worm place") : std::format("{} worm places", places);
}

}  // namespace

rmlui::PageValues match_map_values(const std::expected<game::MatchMap, std::string>* built) {
    const bool shown = built != nullptr && built->has_value();
    return {
        {"map_shown", shown},
        {"map_failed", built != nullptr && !built->has_value()},
        {"map_theme", shown ? (*built)->theme : std::string()},
        {"map_places", shown ? places_text((*built)->worm_places) : std::string()},
    };
}

rmlui::PageValues map_kind_values(const game::MatchMapSource& map) {
    std::string kind = "Random map";
    std::string name;
    if (std::holds_alternative<assets::MapHeader>(map)) {
        kind = "Generated map";
    } else if (const auto* library = std::get_if<game::LibraryMap>(&map)) {
        kind = "Library map";
        name = library->name;
    } else if (const auto* file = std::get_if<game::MapFile>(&map)) {
        kind = file->shopper ? "Shopper map" : "Map file";
    }

    return {{"map_kind", std::move(kind)}, {"map_name", std::move(name)}};
}

void show_map_kind(rmlui::UI& ui, const game::MatchMapSource& map) {
    const rmlui::PageValues values = map_kind_values(map);
    spdlog::debug("Match setup's map is: {}", std::get<std::string>(values.at("map_kind")));
    for (const auto& [name, value] : values) {
        if (const auto set = ui.set_value(MATCH_SETUP_MODEL, name, value); !set) {
            spdlog::error("Match setup can't show what map it has: {}", set.error());
        }
    }
}

void show_match_map(rmlui::UI& ui, std::string_view model, const std::expected<game::MatchMap, std::string>* built) {
    rmlui::PageValues values = match_map_values(built);
    if (built != nullptr && built->has_value()) {
        const game::MapPicture& picture = (*built)->picture;
        auto set = ui.set_picture(
            MATCH_MAP_PICTURE, rmlui::Picture{.width = picture.width, .height = picture.height, .rgba = picture.rgba});
        if (!set) {
            spdlog::error("the {} model can't show the map: {}", model, set.error());
            values["map_shown"] = false;
            values["map_failed"] = true;
        }
    }

    const bool shown = std::get<bool>(values.at("map_shown"));
    spdlog::debug("the {} model {}", model, shown ? "shows the map" : "has no map to show");
    for (const auto& [name, value] : values) {
        if (const auto set = ui.set_value(model, name, value); !set) {
            spdlog::error("the {} model can't show {}: {}", model, name, set.error());
        }
    }
}

}  // namespace wh::app
