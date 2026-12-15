// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/hints_page.hh>

#include <wh/rmlui/hint_glyph.hh>

#include <array>
#include <utility>
#include <variant>

namespace wh::app {

namespace {

std::optional<bool> came_from(const ui::KeyChanged& /*changed*/) { return false; }

std::optional<bool> came_from(const ui::ActionChanged& /*changed*/) { return true; }

std::optional<bool> came_from(const ui::TextTyped& /*typed*/) { return std::nullopt; }

std::optional<bool> came_from(const ui::PointerMoved& /*moved*/) { return std::nullopt; }

std::optional<bool> came_from(const ui::PointerButtonChanged& /*changed*/) { return false; }

std::optional<bool> came_from(const ui::PointerWheel& /*turned*/) { return false; }

std::optional<bool> came_from(const ui::PointerLeft& /*left*/) { return std::nullopt; }

}  // namespace

void show_hints(rmlui::UI& ui, bool pad) { ui.set_page_class(PAD_CLASS, pad); }

void add_menu_hints(rmlui::UI& ui) {
    struct NamedGlyph {
        std::string_view name;
        rmlui::HintGlyph glyph;
    };

    // Single left/right guillemets in UTF-8.
    static constexpr const char* STEP_CAPS = "\xE2\x80\xB9 \xE2\x80\xBA";
    static const std::array<NamedGlyph, 12> GLYPHS{{
        {.name = "accept", .glyph = {.pad = "A", .key = "Enter", .both = {}, .round = true}},
        {.name = "back", .glyph = {.pad = "B", .key = "Esc", .both = {}, .round = true}},
        {.name = "alternate", .glyph = {.pad = "X", .key = "F6", .both = {}, .round = true}},
        {.name = "extra", .glyph = {.pad = "Y", .key = "F5", .both = {}, .round = true}},
        {.name = "menu", .glyph = {.pad = "MENU", .key = "F7", .both = {}, .round = false}},
        {.name = "step", .glyph = {.pad = {}, .key = {}, .both = STEP_CAPS, .round = false}},
        {.name = "rs", .glyph = {.pad = {}, .key = {}, .both = "RS", .round = false}},
        {.name = "esc", .glyph = {.pad = {}, .key = {}, .both = "Esc", .round = false}},
        {.name = "prev-section", .glyph = {.pad = "LT", .key = "Q", .both = {}, .round = false}},
        {.name = "next-section", .glyph = {.pad = "RT", .key = "E", .both = {}, .round = false}},
        {.name = "prev-tab", .glyph = {.pad = "LB", .key = "PgUp", .both = {}, .round = false}},
        {.name = "next-tab", .glyph = {.pad = "RB", .key = "PgDn", .both = {}, .round = false}},
    }};
    for (const NamedGlyph& entry : GLYPHS) {
        ui.add_hint_glyph(entry.name, entry.glyph);
    }
}

std::optional<bool> from_pad(const ui::Event& event) {
    return std::visit([](const auto& happened) { return came_from(happened); }, event);
}

std::optional<bool> from_pad(const sdl::GamepadConnected& connected) {
    if (!connected.connected) {
        return std::nullopt;
    }

    return true;
}

}  // namespace wh::app
