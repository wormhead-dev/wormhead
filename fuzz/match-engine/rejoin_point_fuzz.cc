// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::match_engine::rejoin_point_of. Bytes that hold a
// point write back to bytes that hold a point reading to the same one.
#include <wh/match_engine/rejoin_point.hh>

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
    const auto point = match_engine::rejoin_point_of(input);

    if (!point) {
        return 0;
    }

    const auto written = match_engine::rejoin_point_bytes(*point);
    const auto again = match_engine::rejoin_point_of(written);
    require(again.has_value());
    const match_engine::RejoinPoint& back = again.value();
    require(match_engine::rejoin_point_bytes(back) == written);
    return 0;
}
