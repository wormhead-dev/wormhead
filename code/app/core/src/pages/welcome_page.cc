// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/welcome_page.hh>

#include <screens/menu_screen.hh>

#include <wh/app/game_files.hh>
#include <wh/utils/utf8.hh>

#include <spdlog/spdlog.h>

#include <filesystem>
#include <format>
#include <string>

namespace wh::app {

namespace {

std::string card_title(const WelcomeShown& shown) {
    if (!shown.folder) {
        return "Not found on this PC";
    }

    if (shown.source == FolderSource::CHOSEN) {
        if (!shown.check.graphics) {
            return "The folder you chose has no game files";
        }

        return shown.check.usable() ? "The folder you chose" : "WORMHEAD can't use the folder you chose";
    }

    return "Found on this PC";
}

// Why a folder with the game's graphics isn't usable: its built-in schemes
// don't read. Empty for a usable folder, and one without the graphics.
std::string unread_schemes(const FolderCheck& check) {
    return check.graphics && !check.schemes ? unread_schemes_text(check.schemes.error()) : std::string();
}

std::string missed_text(const std::filesystem::path& missed, const FolderCheck& check) {
    const std::string folder = utils::utf8_text(missed);
    if (!check.graphics) {
        return std::format("{} has no game files.", folder);
    }

    return std::format("{} can't be used. {}", folder, unread_schemes(check));
}

}  // namespace

WelcomeAnswer welcome_answer(const WelcomeShown& shown, const std::filesystem::path& chosen) {
    const FolderCheck check = check_folder(chosen);
    if (check.usable()) {
        return {.leave = true, .shown = shown};
    }

    if (shown.folder && shown.check.usable()) {
        WelcomeShown kept = shown;
        kept.missed = chosen;
        kept.missed_check = check;
        return {.leave = false, .shown = kept};
    }

    return {.leave = false, .shown = {.folder = chosen, .source = FolderSource::CHOSEN, .check = check}};
}

rmlui::PageValues welcome_values(const WelcomeShown& shown) {
    const bool usable = shown.folder && shown.check.usable();
    const std::size_t recordings = shown.check.recordings;
    return {
        {"has_folder", shown.folder.has_value()},
        {"folder", shown.folder ? utils::utf8_text(*shown.folder) : std::string()},
        {"source", std::string(shown.source == FolderSource::STEAM ? "STEAM" : "CHOSEN")},
        {"card_title", card_title(shown)},
        {"has_program", shown.check.program},
        {"has_graphics", shown.check.graphics},
        {"has_schemes", shown.check.schemes.has_value()},
        {"unread_schemes", shown.folder ? unread_schemes(shown.check) : std::string()},
        {"recordings", std::format("{} recording{}", recordings, recordings == 1 ? "" : "s")},
        {"usable", usable},
        {"choose_label", std::string(shown.folder ? "CHOOSE ANOTHER FOLDER" : "CHOOSE THE FOLDER")},
        {"choose_hint", std::string(shown.folder ? "Choose another folder" : "Choose the folder")},
        {"missed", shown.missed ? missed_text(*shown.missed, shown.missed_check) : std::string()},
    };
}

std::expected<void, std::string> add_welcome_model(rmlui::UI& ui) {
    rmlui::PageValues values = welcome_values({});
    values.emplace("typing", false);
    return ui.add_model(WELCOME_MODEL, values);
}

void show_welcome(rmlui::UI& ui, const WelcomeShown& shown) {
    const rmlui::PageValues values = welcome_values(shown);
    for (const auto& [name, value] : values) {
        if (const auto set = ui.set_value(WELCOME_MODEL, name, value); !set) {
            spdlog::error("the Welcome page can't show {}: {}", name, set.error());
        }
    }

    // The buttons are there from the update after their values are set.
    ui.refresh();
    const bool usable = std::get<bool>(values.at("usable"));
    if (!MenuScreen::focus(ui, usable ? "use-folder" : "choose-folder")) {
        spdlog::warn("the Welcome page's button takes no focus");
    }
}

void show_welcome_typing(rmlui::UI& ui, bool typing) {
    if (const auto set = ui.set_value(WELCOME_MODEL, "typing", typing); !set) {
        spdlog::error("the Welcome page can't show typing: {}", set.error());
    }
}

}  // namespace wh::app
