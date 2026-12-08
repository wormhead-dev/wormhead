// SPDX-License-Identifier: GPL-3.0-or-later
#include <overlays/match_mark.hh>

#include <pages/version_line.hh>

#include <wh/app/game_files.hh>
#include <wh/assets/program/program_version.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/match_setup/game_schemes.hh>
#include <wh/rmlui/page_layer.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/utils/utf8.hh>

#include <spdlog/spdlog.h>

#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace wh::app {

namespace {

constexpr std::string_view PAGE_NAME = "match-mark";

// WA.exe's file version as the game names its own, "3.8.1", with the fourth
// number only when it isn't 0, as in "3.7.2.1"; none when the folder has no
// WA.exe or its version doesn't read.
std::optional<std::string> wa_version_of(const std::filesystem::path& game_folder) {
    const auto program = filesystem::GameFolder(game_folder).read(match_setup::GAME_PROGRAM_FILE);
    if (!program) {
        spdlog::info("the match's mark names no WA version: {} has no {}", utils::utf8_text(game_folder),
                     match_setup::GAME_PROGRAM_FILE);
        return std::nullopt;
    }

    const auto version = assets::program_version(*program);
    if (!version) {
        spdlog::info("the match's mark names no WA version: {}'s version doesn't read ({})",
                     match_setup::GAME_PROGRAM_FILE, static_cast<int>(version.error()));
        return std::nullopt;
    }

    std::string text = std::format("{}.{}.{}", version->major, version->minor, version->build);
    if (version->revision != 0) {
        text += std::format(".{}", version->revision);
    }

    return text;
}

}  // namespace

MatchMark::MatchMark(std::filesystem::path page_file) : page_file_(std::move(page_file)) {}

void MatchMark::follow(rmlui::UI& ui, bool shown, const std::filesystem::path& game_folder) {
    if (shown && version_folder_ != game_folder) {
        version_folder_ = game_folder;
        const std::optional<std::string> wa_version = wa_version_of(game_folder);
        const auto known = ui.set_value(VERSION_MODEL, WA_KNOWN_VALUE, wa_version.has_value());
        const auto named = ui.set_value(VERSION_MODEL, WA_VERSION_VALUE, wa_version.value_or(std::string()));
        if (!known || !named) {
            spdlog::error("the match's mark can't name the WA version: {}", known ? named.error() : known.error());
        }
    }

    if (shown == shown_) {
        return;
    }

    if (!shown) {
        ui.hide(PAGE_NAME);
        shown_ = false;
        return;
    }

    if (const auto opened = ui.show(PAGE_NAME, page_file_, rmlui::PageLayer::OVERLAY); !opened) {
        spdlog::error("the match's mark doesn't show: {}", opened.error());
        return;
    }

    shown_ = true;
}

}  // namespace wh::app
