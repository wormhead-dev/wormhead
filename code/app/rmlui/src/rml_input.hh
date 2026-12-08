// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/ui/input.hh>

#include <RmlUi/Core/Context.h>

namespace wh::rmlui {

// Each passes an event to RmlUi and says whether the page took it: RmlUi says
// a key, an action or the text was used, or the pointer is over or dragging
// one of the page's elements rather than the empty page.
[[nodiscard]] bool process(Rml::Context& context, const ui::KeyChanged& changed);
[[nodiscard]] bool process(Rml::Context& context, const ui::ActionChanged& changed);
[[nodiscard]] bool process(Rml::Context& context, const ui::TextTyped& typed);
[[nodiscard]] bool process(Rml::Context& context, const ui::PointerMoved& moved);
[[nodiscard]] bool process(Rml::Context& context, const ui::PointerButtonChanged& changed);
[[nodiscard]] bool process(Rml::Context& context, const ui::PointerWheel& turned);
[[nodiscard]] bool process(Rml::Context& context, const ui::PointerLeft& left);

}  // namespace wh::rmlui
