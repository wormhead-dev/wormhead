// SPDX-License-Identifier: GPL-3.0-or-later
// Why a bindings file was refused, and where: the line and the column of the
// first character at fault, both from 1.
#pragma once

#include <cstddef>
#include <cstdint>

namespace wh::controls {

enum class BindingsErrorKind : std::uint8_t {
    UNCLOSED_SECTION,         // "[match" without its "]"
    UNKNOWN_SECTION,          // a section that names no context
    ACTION_BEFORE_SECTION,    // an action before the first section
    MISSING_EQUALS,           // a line that is neither a section nor "action = triggers"
    UNKNOWN_ACTION,
    ACTION_IN_OTHER_SECTION,  // the action belongs to another context
    DUPLICATE_ACTION,         // the action was bound earlier in the file
    EMPTY_TRIGGER,            // nothing between two commas
    UNKNOWN_CONTROL,
    DUPLICATE_MODIFIER,       // "Shift+NoShift+Space"
};

struct BindingsError {
    BindingsErrorKind kind = BindingsErrorKind::UNKNOWN_SECTION;
    std::size_t line = 0;
    std::size_t column = 0;

    friend bool operator==(const BindingsError&, const BindingsError&) = default;
};

}  // namespace wh::controls
