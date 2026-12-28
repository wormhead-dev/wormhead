// SPDX-License-Identifier: GPL-3.0-or-later
// GitHub's latest-release answer: the one string member the release check
// reads from its JSON, through a complete JSON parser, so malformed or
// nested bytes never pass, and the release that string names.
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace wh::update {

// The string `key` of the top-level JSON object `json`, when the whole
// document is valid JSON and that top-level member is a string; none when
// it isn't. Nested members named `key` are not looked at. A byte order mark
// before the document is passed over, as RFC 8259 lets a reader do.
[[nodiscard]] std::optional<std::string> json_top_level_string(std::string_view json, std::string_view key);

// The `tag_name` of GitHub's latest-release answer `json` as a release
// version, without its leading v; none when the answer has none, or when
// its tag isn't a release version ("v1.2.3").
[[nodiscard]] std::optional<std::string> latest_release_tag(std::string_view json);

}  // namespace wh::update
