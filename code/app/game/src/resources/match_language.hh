// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/text/language.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/renderer/match_view/hud/pause_menu.hh>
#include <wh/renderer/match_view/match_view.hh>
#include <wh/sim/messages/status_line.hh>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

// The words a match shows in a language, as WA works them for the match's
// logic version: the weapons' names by kind, the ready prompt's label, the
// weapon panel's utilities row's label, and the board's lines. They come
// from the game's file for the language, a word it lacks from English's, as
// in WA; a word English lacks too, and every word without the files, is its
// key.
class MatchLanguage final : public renderer::match_view::BoardTexts {
public:
    // `language` names its file, "English" or another one.
    MatchLanguage(const filesystem::GameFolder& folder, std::string_view language, std::int32_t logic_version);

    // The names point into this object.
    MatchLanguage(const MatchLanguage&) = delete;
    MatchLanguage& operator=(const MatchLanguage&) = delete;
    MatchLanguage(MatchLanguage&&) = delete;
    MatchLanguage& operator=(MatchLanguage&&) = delete;
    ~MatchLanguage() override = default;

    // The short names, which the weapon panel and the teams' strip show.
    [[nodiscard]] std::span<const std::string_view> weapon_names() const { return short_views_; }

    [[nodiscard]] std::string_view ready_label() const { return ready_label_; }

    [[nodiscard]] std::string_view util_label() const { return util_label_; }

    [[nodiscard]] std::string text(const sim::LineText& keys) override;

    // The Escape menu's words, its title with the rounds a team needs.
    [[nodiscard]] renderer::match_view::PauseMenuWords pause_menu_words(std::int32_t rounds_to_win) const;

private:
    [[nodiscard]] const assets::LanguageTable* current_table() const { return chosen_ ? &*chosen_ : nullptr; }

    [[nodiscard]] const assets::LanguageTable* english_table() const { return english_ ? &*english_ : nullptr; }

    std::optional<assets::LanguageTable> english_;
    // None when English is the language.
    std::optional<assets::LanguageTable> chosen_;
    std::int32_t logic_version_;
    std::vector<std::string> short_names_;
    std::vector<std::string_view> short_views_;
    // The long names, which the board's lines show.
    std::vector<std::string> long_names_;
    std::vector<std::string_view> long_views_;
    std::string ready_label_;
    std::string util_label_;
};

}  // namespace wh::game
