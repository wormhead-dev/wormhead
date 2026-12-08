// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for the bindings file. The input is the text. Invariants:
// a set the text gives prints as text that reads back as the same set, and
// that text prints the same again.
#include <wh/controls/actions/bindings_text.hh>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <string_view>

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the bytes are the text's characters.
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    const auto parsed = wh::controls::parse_bindings(text);
    if (!parsed) {
        require(parsed.error().line >= 1);
        require(parsed.error().column >= 1);
        return 0;
    }

    const std::string printed = wh::controls::print_bindings(*parsed);
    const auto again = wh::controls::parse_bindings(printed);
    require(again.has_value());
    require(*again == *parsed);
    require(wh::controls::print_bindings(*again) == printed);
    return 0;
}
