// SPDX-License-Identifier: GPL-3.0-or-later
// GitHub's latest-release answer is bytes from outside: the parser must
// survive any of them and return either a top-level tag_name or nothing.
#include <update/release_json.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    const std::optional<std::string> tag = wh::app::json_top_level_string(text, "tag_name");
    if (tag) {
        // A found string must have come from a complete object with that
        // member; checking it isn't empty catches nothing, so just use it.
        static_cast<void>(tag->size());
    }
    return 0;
}
