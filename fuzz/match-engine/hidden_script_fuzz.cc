// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::match_engine::script_of. Bytes that hold a script
// write back to bytes that hold a script reading to the same one.
#include <wh/match_engine/hidden_script.hh>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>

namespace match_engine = wh::match_engine;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const auto script = match_engine::script_of(input);

    if (!script) {
        return 0;
    }

    const auto written = match_engine::script_bytes(*script);
    const auto again = match_engine::script_of(written);
    require(again.has_value());
    const match_engine::HiddenScript& back = again.value();
    require(back == *script);
    require(match_engine::script_bytes(back) == written);
    return 0;
}
