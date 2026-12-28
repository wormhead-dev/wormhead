// SPDX-License-Identifier: GPL-3.0-or-later
// The one string member the release check reads from GitHub's JSON answer,
// through a complete JSON parser, so malformed or nested bytes never pass.
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

// The string `key` of the top-level JSON object `json`, when the whole
// document is valid JSON and that top-level member is a string; none when
// it isn't. Nested members named `key` are not looked at. A byte order mark
// before the document is passed over, as RFC 8259 lets a reader do.
[[nodiscard]] std::optional<std::string> json_top_level_string(std::string_view json, std::string_view key);

}  // namespace wh::app
