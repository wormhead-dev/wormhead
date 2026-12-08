// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>
#include <map>
#include <string>
#include <variant>
#include <vector>

namespace wh::rmlui {

// One of a row's fields, a switch or a text.
using PageField = std::variant<bool, std::string>;

// A row's fields by name: letters, digits and underscores, a letter first.
using PageFields = std::map<std::string, PageField, std::less<>>;

// A list's rows, each shown by the element that names the list in
// `data-for="row : name"` and reads the row's fields by their names:
// `{{ row.title }}`, `data-if="row.shown"`, `data-attr-action="row.action"`.
// A row past the list's end reads as empty fields, with no warning: RmlUi
// reads one while a list gets shorter, so a page's own index past the end,
// `rows[5].title` with three rows, is silent too.
using PageRows = std::vector<PageFields>;

// A value pages show from a data model, a switch, a text or a list, which
// RmlUi's own bindings read by its name: `{{ name }}` as text,
// `data-if="name"`, `data-class-lit="name"`, `data-for="row : name"`.
using PageValue = std::variant<bool, std::string, PageRows>;

// A data model's values by name.
using PageValues = std::map<std::string, PageValue, std::less<>>;

}  // namespace wh::rmlui
