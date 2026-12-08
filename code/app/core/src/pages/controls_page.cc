// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/controls_page.hh>

#include <controls/control_rows.hh>
#include <pages/settings_page.hh>

#include <spdlog/spdlog.h>

#include <charconv>
#include <cstddef>
#include <format>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

namespace wh::app {

namespace {

// A row's action, before its number, a colon and its column:
// "settings:controls:6:pad".
constexpr std::string_view ROW_ACTION = "settings:controls:";
constexpr std::string_view KEYS_COLUMN = "keys";
constexpr std::string_view PAD_COLUMN = "pad";

constexpr std::string_view RESET_ACTION = "settings:controls:reset";

constexpr std::string_view PRESS_A_KEY = "Press a key";
constexpr std::string_view PRESS_A_BUTTON = "Press a button";
constexpr std::string_view PUSH_A_STICK = "Push a stick";

std::string_view column_name(ControlDevice device) {
    return device == ControlDevice::KEYBOARD ? KEYS_COLUMN : PAD_COLUMN;
}

// The column's action, or none for one that can't be changed.
std::string column_action(std::size_t index, ControlDevice device) {
    const ControlRow& row = control_rows()[index];
    const auto actions = device == ControlDevice::KEYBOARD ? row.keys : row.pad;
    return actions.empty() ? std::string() : std::format("{}{}:{}", ROW_ACTION, index, column_name(device));
}

}  // namespace

rmlui::PageValues controls_values(const controls::BindingSet& bindings, std::optional<ControlAsked> asked) {
    rmlui::PageRows match;
    rmlui::PageRows panel;
    rmlui::PageRows screen;
    rmlui::PageRows replay;
    rmlui::PageRows chat;
    const auto rows = control_rows();
    for (std::size_t index = 0; index < rows.size(); ++index) {
        const auto is_asked = [&asked, index](ControlDevice device) {
            return asked == ControlAsked{.row = index, .device = device};
        };
        const bool keys_asked = is_asked(ControlDevice::KEYBOARD);
        const bool pad_asked = is_asked(ControlDevice::GAMEPAD);
        rmlui::PageFields fields{
            {"name", std::string(rows[index].name)},
            {"keys", keys_asked ? std::string(PRESS_A_KEY) : row_text(bindings, index, ControlDevice::KEYBOARD)},
            {"pad", pad_asked ? std::string(rows[index].stick ? PUSH_A_STICK : PRESS_A_BUTTON)
                              : row_text(bindings, index, ControlDevice::GAMEPAD)},
            {"keys_action", column_action(index, ControlDevice::KEYBOARD)},
            {"pad_action", column_action(index, ControlDevice::GAMEPAD)},
            {"keys_asked", keys_asked},
            {"pad_asked", pad_asked},
        };
        (rows[index].part == ControlPart::PANEL ? panel
         : rows[index].screen                   ? screen
         : rows[index].replay                   ? replay
         : rows[index].chat                     ? chat
                                                : match)
            .push_back(std::move(fields));
    }

    return {
        {"match_controls", std::move(match)},
        {"panel_controls", std::move(panel)},
        {"screen_controls", std::move(screen)},
        {"replay_controls", std::move(replay)},
        {"chat_controls", std::move(chat)},
        {"controls_asked", asked.has_value()},
        {"asked_pad", asked.has_value() && asked->device == ControlDevice::GAMEPAD},
        {"asked_stick", asked && asked->row < rows.size() && rows[asked->row].stick},
        {"asked_held", asked && asked->row < rows.size() && keeps_modifiers(rows[asked->row])},
        {"asked_name", asked && asked->row < rows.size() ? std::string(rows[asked->row].name) : std::string()},
    };
}

void show_controls(rmlui::UI& ui, const controls::BindingSet& bindings, std::optional<ControlAsked> asked) {
    for (const auto& [name, value] : controls_values(bindings, asked)) {
        if (const auto set = ui.set_value(SETTINGS_MODEL, name, value); !set) {
            spdlog::error("the Controls section can't show {}: {}", name, set.error());
        }
    }
}

std::optional<ControlAsked> control_asked(std::string_view action) {
    if (!action.starts_with(ROW_ACTION)) {
        return std::nullopt;
    }

    const std::string_view named = action.substr(ROW_ACTION.size());
    std::size_t row = 0;
    const char* const end = std::to_address(named.end());
    const auto [parsed, error] = std::from_chars(std::to_address(named.begin()), end, row);
    if (error != std::errc() || parsed == end || *parsed != ':' || row >= control_rows().size()) {
        return std::nullopt;
    }

    const std::string_view column = named.substr(static_cast<std::size_t>(parsed - named.data()) + 1);
    for (const ControlDevice device : {ControlDevice::KEYBOARD, ControlDevice::GAMEPAD}) {
        if (column == column_name(device) && !column_action(row, device).empty()) {
            return ControlAsked{.row = row, .device = device};
        }
    }

    return std::nullopt;
}

bool controls_reset_pressed(std::string_view action) { return action == RESET_ACTION; }

}  // namespace wh::app
