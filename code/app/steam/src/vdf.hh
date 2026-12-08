// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::steam {

// A node of Valve's VDF text (Steam's .vdf and .acf files): a key and its
// text, or the nodes in braces under it.
struct VDFNode {
    std::string key;
    std::string text;
    std::vector<VDFNode> nodes;
};

// Quoted keys and values with \\, \", \n and \t escapes, nested braces and
// // comments: as much of the format as Steam writes.
[[nodiscard]] std::expected<std::vector<VDFNode>, std::string> parse_vdf(std::string_view text);

// The first of `nodes` whose key is `key`, in any case, as Steam matches them.
[[nodiscard]] const VDFNode* find_node(std::span<const VDFNode> nodes, std::string_view key);

}  // namespace wh::steam
