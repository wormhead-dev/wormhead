// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/scheme_window_page.hh>

#include <pages/field_text.hh>
#include <pages/match_setup_page.hh>
#include <pages/scheme_window.hh>

#include <wh/filesystem/game_folder.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/game/schemes/user_schemes.hh>
#include <wh/rmlui/page_values.hh>

#include <spdlog/spdlog.h>

#include <array>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace wh::app {

namespace {

constexpr std::string_view NAME_ACTION = "scheme:name:";
constexpr std::string_view SAVE_ACTION = "scheme:save";
constexpr std::string_view SAVE_TYPED_ACTION = "scheme:save:";

struct NamedAsk {
    std::string_view action;
    SchemeWindowAsk ask;
};

constexpr std::array<NamedAsk, 4> PLAIN_ASKS{{
    {.action = "scheme:save-as", .ask = SchemeWindowAsk::SAVE_AS},
    {.action = "scheme:delete", .ask = SchemeWindowAsk::DELETE},
    {.action = "scheme:delete-file", .ask = SchemeWindowAsk::DELETE_FILE},
    {.action = "scheme:cancel", .ask = SchemeWindowAsk::CANCEL},
}};

std::string_view window_name(const std::optional<SchemeWindow>& window) {
    if (!window) {
        return "";
    }

    return window->kind == SchemeWindow::Kind::SAVE ? "save" : "delete";
}

// The line under the name.
std::string save_note(const SchemeWindow& window) {
    if (window.refused) {
        return std::string(name_refusal(*window.refused));
    }

    if (window.asks_over) {
        return std::format("{} is saved already. Save over it?", window.name);
    }

    return "It goes in the game's Schemes folder, where Worms Armageddon finds it too.";
}

}  // namespace

std::string_view name_refusal(game::SchemeNameError error) {
    switch (error) {
    case game::SchemeNameError::EMPTY:
        return "Type a name first.";
    case game::SchemeNameError::TOO_LONG:
        return "A name takes 32 characters at most.";
    case game::SchemeNameError::CHARACTER:
        return "A name can't hold \\ / : * ? \" < > |.";
    case game::SchemeNameError::CODE_PAGE:
        return "This name has a letter the game can't use on this computer.";
    case game::SchemeNameError::DEVICE:
        return "Windows keeps that name for a device: choose another.";
    case game::SchemeNameError::BUILTIN:
        break;
    }

    return "Names from {{01}} to {{13}} are the game's own schemes.";
}

rmlui::PageValues scheme_window_values(const std::optional<SchemeWindow>& window) {
    const bool saving = window && window->kind == SchemeWindow::Kind::SAVE;
    const bool over = saving && window->asks_over;
    return {
        {"scheme_window", std::string(window_name(window))},
        {"save_name", saving ? window->name : std::string()},
        {"save_note", saving ? save_note(*window) : std::string()},
        {"save_refused", saving && (window->refused.has_value() || window->asks_over)},
        {"save_button", std::string(over ? "SAVE OVER IT" : "SAVE")},
        {"save_hint", std::string(over ? "Save over it" : "Save")},
    };
}

void show_scheme_window(rmlui::UI& ui, const std::optional<SchemeWindow>& window) {
    for (const auto& [name, value] : scheme_window_values(window)) {
        if (const auto set = ui.set_value(MATCH_SETUP_MODEL, name, value); !set) {
            spdlog::error("Match setup can't show {}: {}", name, set.error());
        }
    }
}

rmlui::PageValues scheme_file_values(const game::MatchScheme& scheme) {
    const std::optional<std::string>& file = scheme.file();
    return {
        {"can_delete", file.has_value()},
        {"delete_name", file ? filesystem::utf8_file_name(*file).value_or(*file) : std::string()},
    };
}

std::optional<SchemeWindowAction> scheme_window_action(std::string_view action) {
    if (auto typed = field_text(action, NAME_ACTION)) {
        return SchemeWindowAction{.ask = SchemeWindowAsk::NAME, .typed = std::move(typed)};
    }

    if (auto typed = field_text(action, SAVE_TYPED_ACTION)) {
        return SchemeWindowAction{.ask = SchemeWindowAsk::SAVE, .typed = std::move(typed)};
    }

    if (action == SAVE_ACTION) {
        return SchemeWindowAction{.ask = SchemeWindowAsk::SAVE, .typed = std::nullopt};
    }

    for (const NamedAsk& named : PLAIN_ASKS) {
        if (action == named.action) {
            return SchemeWindowAction{.ask = named.ask, .typed = std::nullopt};
        }
    }

    return std::nullopt;
}

}  // namespace wh::app
