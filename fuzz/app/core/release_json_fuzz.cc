// SPDX-License-Identifier: GPL-3.0-or-later
// GitHub's latest-release answer is bytes from outside: the parser must
// survive any of them and return either a top-level tag_name or nothing,
// keeping the value within the input and inside a complete object.
#include <update/release_json.hh>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <string_view>

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    const std::optional<std::string> tag = wh::app::json_top_level_string(text, "tag_name");
    if (!tag) {
        return 0;
    }
    require(tag->size() <= size);
    const std::size_t begin = text.find_first_not_of(" \t\r\n");
    const std::size_t end = text.find_last_not_of(" \t\r\n");
    require(begin != std::string_view::npos && end != std::string_view::npos);
    require(text[begin] == '{' && text[end] == '}');
    require(text.find("\"tag_name\"") != std::string_view::npos || text.find("\\u") != std::string_view::npos);
    return 0;
}
