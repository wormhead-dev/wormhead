// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/map_editor_page.hh>

#include <pages/map_files_page.hh>
#include <pages/map_files_window.hh>
#include <pages/match_map_page.hh>

#include <wh/game/maps/map_edit.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>
#include <wh/shopper_map_generator/shopper_map.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

namespace {

constexpr std::string_view MAP_ACTION = "mapedit:";
constexpr std::string_view ROLL = "roll";
constexpr std::string_view RESEED = "reseed";
constexpr std::string_view USE = "use";

struct StepperName {
    MapChange change;
    std::string_view name;
};

constexpr auto STEPPERS = std::to_array<StepperName>({
    {.change = MapChange::SHAPE, .name = "shape:"},
    {.change = MapChange::THEME, .name = "theme:"},
    {.change = MapChange::BRIDGES, .name = "bridges:"},
    {.change = MapChange::OBJECTS, .name = "objects:"},
    {.change = MapChange::BORDER, .name = "border:"},
});

struct StyleName {
    shopper_map_generator::ShopperStyle style;
    std::string_view name;
};

constexpr auto STYLE_NAMES = std::to_array<StyleName>({
    {.style = shopper_map_generator::ShopperStyle::CITY, .name = "City"},
    {.style = shopper_map_generator::ShopperStyle::ROOMS, .name = "Rooms"},
    {.style = shopper_map_generator::ShopperStyle::PLATFORMS, .name = "Platforms"},
    {.style = shopper_map_generator::ShopperStyle::FLY, .name = "Fly"},
});
static_assert(STYLE_NAMES.size() == shopper_map_generator::SHOPPER_STYLE_COUNT, "every Shopper style has a name");

std::string shape_text(const game::MapEdit& edit) {
    if (edit.colour()) {
        return "Picture";
    }

    if (edit.shapeless()) {
        return "Drawn";
    }

    const std::int32_t shape = edit.shape();
    if (shape >= game::FIRST_SHOPPER_SHAPE) {
        const auto style = static_cast<shopper_map_generator::ShopperStyle>(shape - game::FIRST_SHOPPER_SHAPE);
        return std::format("Shopper {}", std::ranges::find(STYLE_NAMES, style, &StyleName::style)->name);
    }

    const bool cavern = shape >= game::MAP_OUTLINES;
    return std::format("{} {}", cavern ? "Cavern" : "Island", (shape % game::MAP_OUTLINES) + 1);
}

// The map's own percent: the one it came with, until its frame is stepped.
std::string percent_text(std::int32_t percent) { return std::format("{} %", percent); }

std::optional<match_setup::StepWay> way_named(std::string_view name) {
    if (name == "up") {
        return match_setup::StepWay::UP;
    }

    if (name == "down") {
        return match_setup::StepWay::DOWN;
    }

    return std::nullopt;
}

}  // namespace

rmlui::PageValues map_editor_values(const game::MapEdit& edit) {
    return {
        {"shape", shape_text(edit)},
        {"colour", edit.colour()},
        {"drawn", edit.shapeless()},
        {"too_many_colours", edit.too_many_colours()},
        {"unplayable_size", edit.unplayable_size()},
        {"theme", game::theme_name(edit.map().terrain().index)},
        {"bridges", percent_text(edit.bridges_percent())},
        {"objects", percent_text(edit.objects_percent())},
        {"border", std::string(edit.indestructible_border() ? "On" : "Off")},
    };
}

std::expected<void, std::string> add_map_editor_model(rmlui::UI& ui) {
    rmlui::PageValues values = map_editor_values(game::MapEdit(game::seeded_map(0)));
    values.merge(match_map_values(nullptr));
    values.merge(map_files_values(MapFilesWindow()));
    values.emplace("about", std::string());
    return ui.add_model(MAP_EDITOR_MODEL, values);
}

void show_map_editor(rmlui::UI& ui, const game::MapEdit& edit) {
    for (const auto& [name, value] : map_editor_values(edit)) {
        if (const auto set = ui.set_value(MAP_EDITOR_MODEL, name, value); !set) {
            spdlog::error("the Map editor can't show {}: {}", name, set.error());
        }
    }
}

std::optional<MapStep> map_step(std::string_view action) {
    if (!action.starts_with(MAP_ACTION)) {
        return std::nullopt;
    }

    const std::string_view asked = action.substr(MAP_ACTION.size());
    if (asked == ROLL) {
        return MapStep{.change = MapChange::ROLL, .way = match_setup::StepWay::UP};
    }

    if (asked == RESEED) {
        return MapStep{.change = MapChange::RESEED, .way = match_setup::StepWay::UP};
    }

    if (asked == USE) {
        return MapStep{};
    }

    for (const StepperName& stepper : STEPPERS) {
        if (asked.starts_with(stepper.name)) {
            const auto way = way_named(asked.substr(stepper.name.size()));
            if (!way) {
                return std::nullopt;
            }

            return MapStep{.change = stepper.change, .way = *way};
        }
    }

    return std::nullopt;
}

bool refused_map_change(const game::MapEdit& edit, const MapStep& step) {
    switch (step.change) {
    case MapChange::ROLL:
        return edit.colour() || edit.shapeless();
    case MapChange::SHAPE:
    case MapChange::BRIDGES:
    case MapChange::OBJECTS:
        return edit.colour();
    case MapChange::USE:
        return edit.unplayable_size();
    case MapChange::RESEED:
    case MapChange::THEME:
    case MapChange::BORDER:
        break;
    }

    return false;
}

std::int32_t shape_rolled(const game::MapEdit& edit, const MapStep& step) {
    const std::int32_t shape = edit.shape();
    if (step.change != MapChange::SHAPE) {
        return shape;
    }

    const bool up = step.way == match_setup::StepWay::UP;
    if (edit.shapeless()) {
        return up ? 0 : game::MAP_SHAPES - 1;
    }

    return (shape + (up ? 1 : game::MAP_SHAPES - 1)) % game::MAP_SHAPES;
}

bool change_map(game::MapEdit& edit, const MapStep& step) {
    switch (step.change) {
    case MapChange::RESEED:
        edit.reseed();
        return true;
    case MapChange::THEME:
        edit.step_theme(step.way);
        return true;
    case MapChange::BRIDGES:
        edit.step_bridges(step.way);
        return true;
    case MapChange::OBJECTS:
        edit.step_objects(step.way);
        return true;
    case MapChange::BORDER:
        edit.step_border();
        return true;
    case MapChange::SHAPE:
    case MapChange::ROLL:
    case MapChange::USE:
        break;
    }

    return false;
}

}  // namespace wh::app
