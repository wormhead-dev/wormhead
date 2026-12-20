// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets::read_wormhead_rules. A block that reads
// writes back to a block that reads to the same rules.
#include <wh/assets/game_files/wormhead_rules.hh>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>

namespace assets = wh::assets;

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
    const auto rules = assets::read_wormhead_rules(input);

    if (!rules) {
        return 0;
    }

    const auto written = assets::write_wormhead_rules(*rules);
    if (!written) {
        std::terminate();
    }

    const auto again = assets::read_wormhead_rules(*written);
    require(again.has_value());
    require(*again == *rules);
    require(assets::write_wormhead_rules(*again) == written);
    return 0;
}
