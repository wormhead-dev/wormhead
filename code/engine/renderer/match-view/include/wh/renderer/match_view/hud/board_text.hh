// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's board words: a board line's keys
// (wh::sim::LineText) worded in the match's language, as WA.exe formats the
// line before message STATUS_LINE carries it: a list's (draw % its length)th line, a
// string with its argument, "+n" for health, a weapon's status and the weapons
// a crate gave, each string's arguments filled in.
#pragma once

#include <wh/assets/text/language.hh>
#include <wh/sim/messages/status_line.hh>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace wh::renderer::match_view {

// The language the board's words come from.
struct BoardLanguage {
    // The current language's table and English's (the order the game looks a
    // string up in), either missing.
    const assets::LanguageTable* current = nullptr;
    const assets::LanguageTable* english = nullptr;
    // The match's logic version, for the strings' conditionals.
    std::int32_t logic_version = 0;
    // Each weapon kind's name as the weapon table's +0 keeps it.
    std::span<const std::string_view> weapon_names{};
};

// The line's words, in WA's internal charset.
[[nodiscard]] std::string board_text(const sim::LineText& text, const BoardLanguage& language);

}  // namespace wh::renderer::match_view
