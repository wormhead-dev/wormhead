// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/scheme_weapons_page.hh>

#include <pages/weapon_names.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/game/menu/menu_icon.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/game/schemes/weapon_icons.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_weapons.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/picture.hh>
#include <wh/rmlui/ui.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>

namespace wh::app {

namespace {

using match_setup::WeaponValue;

constexpr std::string_view MORE_ACTION = "weapons:more";
constexpr std::string_view MORE_OF_ACTION = "weapons:more:";
constexpr std::string_view LESS_ACTION = "weapons:less";
constexpr std::string_view LESS_OF_ACTION = "weapons:less:";
constexpr std::string_view TEAM_ACTION = "weapons:team";
constexpr std::string_view SUPER_ACTION = "weapons:super";
constexpr std::string_view SHOW_ACTION = "weapons:show:";
constexpr std::string_view NEXT_VALUE_ACTION = "weapons:next-value";
constexpr std::string_view PREVIOUS_VALUE_ACTION = "weapons:previous-value";
constexpr std::string_view WEAPON_ID = "weapon-";
constexpr std::string_view SUPER_ID = "super-";
constexpr std::string_view TEAM_WEAPONS_ID = "team-weapons";
constexpr std::string_view SUPER_WEAPONS_ID = "super-weapons";
// The control over the tiles that chooses their value.
constexpr std::string_view SHOW_ID = "weapon-show";

constexpr std::string_view PICTURE_SOURCE = "picture:";
constexpr std::string_view ICONS = "icons";
// The tiles that show an icon: every one of both lists.
constexpr std::size_t ICON_COUNT = match_setup::WINDOW_WEAPON_COUNT + assets::SCHEME_SUPER_WEAPON_COUNT;

struct ValueName {
    WeaponValue value;
    std::string_view key;
};

constexpr auto VALUE_NAMES = std::to_array<ValueName>({
    {.value = WeaponValue::AMMO, .key = "ammo"},
    {.value = WeaponValue::POWER, .key = "power"},
    {.value = WeaponValue::DELAY, .key = "delay"},
    {.value = WeaponValue::CRATES, .key = "crates"},
});

const ValueName& name_of(WeaponValue value) { return VALUE_NAMES.at(std::to_underlying(value)); }

// Ammo 10 is infinite; power counts its five strengths from 1; a delay is
// in turns.
std::string value_text(WeaponValue value, std::int32_t shown) {
    switch (value) {
    case WeaponValue::AMMO:
        return shown == match_setup::INFINITE_AMMO ? std::string("Infinite") : std::to_string(shown);
    case WeaponValue::POWER:
        return std::format("{} of {}", shown + 1, match_setup::most_weapon_value(WeaponValue::POWER) + 1);
    case WeaponValue::DELAY:
        return shown == 0 ? std::string("None") : std::format("{} {}", shown, shown == 1 ? "turn" : "turns");
    case WeaponValue::CRATES:
        break;
    }

    return std::format("{} of {}", shown, match_setup::most_weapon_value(WeaponValue::CRATES));
}

// The infinity sign, U+221E, in UTF-8: written out, as a compiler reading
// the source in another code page would take its bytes for other letters.
constexpr std::string_view INFINITY_SIGN = "\xE2\x88\x9E";

// The tile's short text: the number alone, the infinity sign for infinite
// ammo.
std::string tile_text(WeaponValue value, std::int32_t shown) {
    if (value == WeaponValue::AMMO && shown == match_setup::INFINITE_AMMO) {
        return std::string(INFINITY_SIGN);
    }

    return std::to_string(value == WeaponValue::POWER ? shown + 1 : shown);
}

template <typename Read>
rmlui::PageFields tile_row(std::string id, std::string_view name, bool on, const Read& read) {
    rmlui::PageFields row{
        {"name", std::string(name)},
        {"icon", std::format("{}{}", PICTURE_SOURCE, id)},
        {"on", on},
        {"action", on ? std::format("{}{}", MORE_OF_ACTION, id) : std::string()},
        {"less_action", on ? std::format("{}{}", LESS_OF_ACTION, id) : std::string()},
    };
    for (const ValueName& named : VALUE_NAMES) {
        row.emplace(std::string(named.key), value_text(named.value, read(named.value)));
        row.emplace(std::format("{}_tile", named.key), tile_text(named.value, read(named.value)));
    }

    row.emplace("id", std::move(id));
    return row;
}

std::string on_off(bool on) { return on ? "On" : "Off"; }

// The tile an id names: "weapon-" or "super-" and its number.
std::optional<SchemeWeaponTile> tile_named(std::string_view id) {
    const bool super = id.starts_with(SUPER_ID);
    if (!super && !id.starts_with(WEAPON_ID)) {
        return std::nullopt;
    }

    const std::string_view number = id.substr(super ? SUPER_ID.size() : WEAPON_ID.size());
    std::size_t index = 0;
    const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), index);
    if (error != std::errc() || end != number.data() + number.size()) {
        return std::nullopt;
    }

    if (super) {
        return index < assets::SCHEME_SUPER_WEAPON_COUNT
                   ? std::optional<SchemeWeaponTile>(static_cast<assets::SchemeSuperWeapon>(index))
                   : std::nullopt;
    }

    return index < match_setup::WINDOW_WEAPON_COUNT
               ? std::optional<SchemeWeaponTile>(static_cast<assets::SchemeWeapon>(index))
               : std::nullopt;
}

// Whether the tile `id` names is a team weapon's that is off.
bool tile_off(const game::MatchScheme& scheme, std::string_view id) {
    const auto tile = tile_named(id);
    const auto* weapon = tile ? std::get_if<assets::SchemeWeapon>(&*tile) : nullptr;
    return weapon != nullptr && !match_setup::weapon_bar_on(scheme.bytes(), *weapon);
}

}  // namespace

rmlui::PageValues scheme_weapons_values(const game::MatchScheme& scheme, WeaponValue shown, std::string_view lit,
                                        bool over_lobby) {
    const auto bytes = scheme.bytes();
    rmlui::PageRows weapons;
    for (std::size_t index = 0; index < match_setup::WINDOW_WEAPON_COUNT; ++index) {
        const auto weapon = static_cast<assets::SchemeWeapon>(index);
        weapons.push_back(tile_row(std::format("{}{}", WEAPON_ID, index), scheme_weapon_name(weapon),
                                   match_setup::weapon_bar_on(bytes, weapon), [&bytes, weapon](WeaponValue value) {
                                       return match_setup::weapon_value(bytes, weapon, value);
                                   }));
    }

    rmlui::PageRows supers;
    for (std::size_t index = 0; index < assets::SCHEME_SUPER_WEAPON_COUNT; ++index) {
        const auto weapon = static_cast<assets::SchemeSuperWeapon>(index);
        supers.push_back(tile_row(
            std::format("{}{}", SUPER_ID, index), super_weapon_name(weapon), true,
            [&bytes, weapon](WeaponValue value) { return match_setup::super_weapon_value(bytes, weapon, value); }));
    }

    const bool off = tile_off(scheme, lit);
    return {
        {"shown", std::string(name_of(shown).key)},
        {"about", std::string(lit)},
        {"lit_off", off},
        {"lit_tile", tile_named(lit).has_value() && !off},
        {"scheme_name", scheme.name()},
        {"back_hint", std::string(over_lobby ? "Back to the lobby" : "Back to Match setup")},
        {"team_weapons", on_off(match_setup::team_weapons_allowed(bytes))},
        {"super_weapons", on_off(match_setup::super_weapons_allowed(bytes))},
        {"weapons", std::move(weapons)},
        {"super_weapons_tiles", std::move(supers)},
    };
}

std::expected<void, std::string> add_scheme_weapons_model(rmlui::UI& ui) {
    rmlui::PageValues values = scheme_weapons_values(game::MatchScheme(), WeaponValue::AMMO, "");
    values.emplace(std::string(ICONS), false);
    return ui.add_model(SCHEME_WEAPONS_MODEL, values);
}

void show_scheme_weapons(rmlui::UI& ui, const game::MatchScheme& scheme, WeaponValue shown, std::string_view lit,
                         bool over_lobby) {
    for (const auto& [name, value] : scheme_weapons_values(scheme, shown, lit, over_lobby)) {
        if (const auto set = ui.set_value(SCHEME_WEAPONS_MODEL, name, value); !set) {
            spdlog::error("the scheme's weapons can't show {}: {}", name, set.error());
        }
    }
}

void show_lit_weapon(rmlui::UI& ui, const game::MatchScheme& scheme, std::string_view lit) {
    const bool off = tile_off(scheme, lit);
    const rmlui::PageValues values{
        {"about", std::string(lit)}, {"lit_off", off}, {"lit_tile", tile_named(lit).has_value() && !off}};
    for (const auto& [name, value] : values) {
        if (const auto set = ui.set_value(SCHEME_WEAPONS_MODEL, name, value); !set) {
            spdlog::error("the scheme's weapons can't light {}: {}", name, set.error());
        }
    }
}

WeaponIcons weapon_icons(std::span<const std::uint8_t> program) {
    WeaponIcons icons;
    const auto add = [&icons](std::string&& id, std::optional<game::MenuIcon>&& icon) {
        if (!icon) {
            return;
        }

        game::MenuIcon read = *std::move(icon);
        icons.pictures.emplace_back(
            std::move(id), rmlui::Picture{.width = read.width, .height = read.height, .rgba = std::move(read.rgba)});
    };

    for (std::size_t index = 0; index < match_setup::WINDOW_WEAPON_COUNT; ++index) {
        add(std::format("{}{}", WEAPON_ID, index),
            game::weapon_icon(program, static_cast<assets::SchemeWeapon>(index)));
    }

    for (std::size_t index = 0; index < assets::SCHEME_SUPER_WEAPON_COUNT; ++index) {
        add(std::format("{}{}", SUPER_ID, index),
            game::weapon_icon(program, static_cast<assets::SchemeSuperWeapon>(index)));
    }

    icons.read = icons.pictures.size();
    if (icons.read != ICON_COUNT) {
        icons.pictures.clear();
    }

    return icons;
}

void show_weapon_icons(rmlui::UI& ui, std::span<const std::uint8_t> program) {
    WeaponIcons icons = weapon_icons(program);
    if (icons.pictures.empty()) {
        spdlog::warn("the scheme's weapons show no icons: {} of {} read from WA.exe", icons.read, ICON_COUNT);
    }

    bool shown = !icons.pictures.empty();
    for (auto& [id, picture] : icons.pictures) {
        if (const auto set = ui.set_picture(id, std::move(picture)); !set) {
            spdlog::error("the scheme's weapons can't show the icon of {}: {}", id, set.error());
            shown = false;
        }
    }

    if (const auto set = ui.set_value(SCHEME_WEAPONS_MODEL, ICONS, shown); !set) {
        spdlog::error("the scheme's weapons can't show their icons: {}", set.error());
    }
}

std::string lit_weapon(std::string_view focused, std::string_view before) {
    if (focused.empty()) {
        return std::string(before);
    }

    const bool own =
        tile_named(focused) || focused == TEAM_WEAPONS_ID || focused == SUPER_WEAPONS_ID || focused == SHOW_ID;
    return own ? std::string(focused) : std::string();
}

std::optional<WeaponChange> weapon_change(std::string_view action, std::string_view lit) {
    if (action == TEAM_ACTION) {
        return WeaponSwitch::TEAM_WEAPONS;
    }

    if (action == SUPER_ACTION) {
        return WeaponSwitch::SUPER_WEAPONS;
    }

    const bool more_of = action.starts_with(MORE_OF_ACTION);
    const bool less_of = action.starts_with(LESS_OF_ACTION);
    const bool more = more_of || action == MORE_ACTION;
    if (!more && !less_of && action != LESS_ACTION) {
        return std::nullopt;
    }

    std::string_view named = lit;
    if (more_of) {
        named = action.substr(MORE_OF_ACTION.size());
    } else if (less_of) {
        named = action.substr(LESS_OF_ACTION.size());
    }

    const auto tile = tile_named(named);
    if (!tile) {
        return std::nullopt;
    }

    return WeaponStep{.tile = *tile, .way = more ? match_setup::StepWay::UP : match_setup::StepWay::DOWN};
}

bool change_weapons(game::MatchScheme& scheme, const WeaponChange& change, WeaponValue shown) {
    if (const auto* turned = std::get_if<WeaponSwitch>(&change)) {
        if (*turned == WeaponSwitch::TEAM_WEAPONS) {
            scheme.switch_team_weapons();
        } else {
            scheme.switch_super_weapons();
        }

        return true;
    }

    const auto& step = std::get<WeaponStep>(change);
    if (const auto* super = std::get_if<assets::SchemeSuperWeapon>(&step.tile)) {
        scheme.step_super_weapon(*super, shown, step.way, match_setup::StepEnds::WRAP);
        return true;
    }

    const auto weapon = std::get<assets::SchemeWeapon>(step.tile);
    if (!match_setup::weapon_bar_on(scheme.bytes(), weapon)) {
        return false;
    }

    scheme.step_weapon(weapon, shown, step.way, match_setup::StepEnds::WRAP);
    return true;
}

std::optional<WeaponValue> weapon_value_chosen(std::string_view action, WeaponValue shown) {
    const auto at = static_cast<std::size_t>(std::to_underlying(shown));
    if (action == NEXT_VALUE_ACTION) {
        return VALUE_NAMES.at((at + 1) % VALUE_NAMES.size()).value;
    }

    if (action == PREVIOUS_VALUE_ACTION) {
        return VALUE_NAMES.at((at + VALUE_NAMES.size() - 1) % VALUE_NAMES.size()).value;
    }

    if (!action.starts_with(SHOW_ACTION)) {
        return std::nullopt;
    }

    const auto value = std::ranges::find(VALUE_NAMES, action.substr(SHOW_ACTION.size()), &ValueName::key);
    if (value == VALUE_NAMES.end()) {
        return std::nullopt;
    }

    return value->value;
}

}  // namespace wh::app
