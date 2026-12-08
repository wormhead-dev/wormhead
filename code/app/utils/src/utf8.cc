// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/utils/utf8.hh>

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>

namespace wh::utils {

std::filesystem::path utf8_path(std::string_view text) {
    std::u8string units(text.size(), u8'\0');
    std::ranges::transform(text, units.begin(), [](char unit) { return static_cast<char8_t>(unit); });
    return units;
}

std::string utf8_text(const std::filesystem::path& path) {
    const std::u8string units = path.u8string();
    std::string text;
    std::ranges::transform(units, std::back_inserter(text), [](char8_t unit) { return static_cast<char>(unit); });
    return text;
}

}  // namespace wh::utils
